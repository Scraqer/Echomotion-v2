#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <sys/time.h>

#include "app_events.h"
#include "ble_service.h"
#include "config.h"
#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "history_store.h"
#include "host/ble_hs.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "pm_lock.h"

TaskHandle_t appTaskHandle = nullptr;
esp_pm_lock_handle_t noLightSleepLock = nullptr;

namespace {
constexpr char TAG[] = "main";
constexpr uint64_t ROTATION_DEAD_TIME_US = 150000;
constexpr uint32_t STARTUP_AWAKE_MS = 30000;
constexpr uint32_t TOTAL_CHECKPOINT_STEP = 32;
constexpr uint32_t LAST_SEQ_MAX = UINT32_MAX - 1;
constexpr size_t CONTACT_EDGE_QUEUE_SIZE = 32;

struct ContactEdge {
    uint64_t timeUs;
    bool low;
};

HistoryStore history;
adc_oneshot_unit_handle_t adcHandle = nullptr;
adc_cali_handle_t adcCalibration = nullptr;
QueueHandle_t contactEdgeQueue = nullptr;
StaticQueue_t contactEdgeQueueStorage;
uint8_t contactEdgeQueueBuffer[CONTACT_EDGE_QUEUE_SIZE * sizeof(ContactEdge)];
bool connectionLockHeld = false;
bool startupLockReleased = false;
bool adcCalibrated = false;
bool clockSynced = false;
uint32_t currentWindowEpoch = 0;
uint32_t currentWindowCount = 0;
uint32_t unsyncedCount = 0;
uint32_t totalRotations = 0;
uint32_t lastCheckpointTotal = 0;
uint32_t deviceId = 0;
bool contactIsLow = false;
bool lastRotationTimeKnown = false;
bool contactQueueOverflowReported = false;
portMUX_TYPE contactQueueMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t contactQueueOverflows = 0;
uint64_t lastRotationTimeUs = 0;
uint64_t startupTimeUs = 0;
uint64_t lastBatteryReadUs = 0;
uint8_t batteryPercent = 0;

uint32_t alignedWindow(uint32_t epoch) {
    return (epoch / OKNO_SEKUNDY) * OKNO_SEKUNDY;
}

esp_err_t loadPersistentState() {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("kolo", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;

    uint32_t savedTotal = 0;
    uint32_t savedWindowEpoch = 0;
    uint32_t savedWindowCount = 0;
    err = nvs_get_u32(nvs, "obroty", &savedTotal);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(nvs);
        return err;
    }
    err = nvs_get_u32(nvs, "winEpoch", &savedWindowEpoch);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(nvs);
        return err;
    }
    err = nvs_get_u32(nvs, "winCount", &savedWindowCount);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(nvs);
        return err;
    }
    err = nvs_get_u32(nvs, "idUrz", &deviceId);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        deviceId = esp_random();
        if (deviceId == 0) deviceId = 1;
        err = nvs_set_u32(nvs, "idUrz", deviceId);
        if (err == ESP_OK) err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    if (err != ESP_OK) return err;

    totalRotations = savedTotal;
    lastCheckpointTotal = savedTotal;
    currentWindowEpoch = savedWindowEpoch;
    currentWindowCount = savedWindowCount;
    if (savedWindowEpoch == 0) unsyncedCount = savedWindowCount;
    return ESP_OK;
}

bool savePersistentState() {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("kolo", NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS open failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u32(nvs, "obroty", totalRotations);
    if (err == ESP_OK) err = nvs_set_u32(nvs, "winEpoch", currentWindowEpoch);
    if (err == ESP_OK) err = nvs_set_u32(nvs, "winCount", currentWindowCount);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS checkpoint failed: %s", esp_err_to_name(err));
        return false;
    }
    lastCheckpointTotal = totalRotations;
    return true;
}

bool closeCurrentWindow() {
    while (currentWindowCount > 0) {
        const uint16_t count = static_cast<uint16_t>(
            std::min<uint32_t>(currentWindowCount, UINT16_MAX));
        uint32_t seq = 0;
        if (!history.append(currentWindowEpoch, count, seq)) {
            ESP_LOGE(TAG, "History append failed; keeping %lu rotations",
                     static_cast<unsigned long>(currentWindowCount));
            return false;
        }
        currentWindowCount -= count;
        ESP_LOGI(TAG, "Stored seq=%lu epoch=%lu count=%u",
                 static_cast<unsigned long>(seq),
                 static_cast<unsigned long>(currentWindowEpoch), count);
    }
    return savePersistentState();
}

bool moveToWindow(uint32_t newWindow) {
    if (currentWindowEpoch != 0 && currentWindowEpoch != newWindow &&
        !closeCurrentWindow()) return false;
    if (currentWindowEpoch == 0) {
        currentWindowCount = unsyncedCount;
        unsyncedCount = 0;
    }
    currentWindowEpoch = newWindow;
    return savePersistentState();
}

bool updateWindowFromClock(uint32_t epoch) {
    if (epoch < MIN_PRAWIDLOWY_EPOCH) return false;
    const uint32_t target = alignedWindow(epoch);
    if (target == currentWindowEpoch) return true;
    return moveToWindow(target);
}

bool setClock(uint32_t epoch) {
    if (epoch < MIN_PRAWIDLOWY_EPOCH) return false;
    const uint32_t target = alignedWindow(epoch);
    const time_t previousEpoch = time(nullptr);
    const bool movedBack = clockSynced &&
        previousEpoch >= static_cast<time_t>(MIN_PRAWIDLOWY_EPOCH) &&
        epoch < static_cast<uint32_t>(previousEpoch);
    if (clockSynced && (target != currentWindowEpoch || movedBack) &&
        !closeCurrentWindow()) return false;
    timeval value{};
    value.tv_sec = epoch;
    if (settimeofday(&value, nullptr) != 0) {
        ESP_LOGE(TAG, "settimeofday failed: errno=%d", errno);
        return false;
    }
    if (!clockSynced) {
        if (!moveToWindow(alignedWindow(epoch))) return false;
        clockSynced = true;
    } else if (target != currentWindowEpoch || movedBack) {
        currentWindowEpoch = target;
        if (!savePersistentState()) return false;
    }
    ESP_LOGI(TAG, "Clock synchronized: %lu",
             static_cast<unsigned long>(epoch));
    return true;
}

void checkWindowBoundary() {
    if (!clockSynced) return;
    const time_t now = time(nullptr);
    if (now < static_cast<time_t>(MIN_PRAWIDLOWY_EPOCH) ||
        now > static_cast<time_t>(UINT32_MAX)) return;
    updateWindowFromClock(static_cast<uint32_t>(now));
}

bool initializeBatteryAdc() {
    const adc_oneshot_unit_init_cfg_t unitConfig = {
        .unit_id = ADC_UNIT_1,
        .clk_src = static_cast<adc_oneshot_clk_src_t>(0),
        .ulp_mode = ADC_ULP_MODE_DISABLE
    };
    esp_err_t err = adc_oneshot_new_unit(&unitConfig, &adcHandle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC init failed: %s", esp_err_to_name(err));
        return false;
    }
    const adc_oneshot_chan_cfg_t channelConfig = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT
    };
    err = adc_oneshot_config_channel(adcHandle, ADC_CHANNEL_0, &channelConfig);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Battery ADC setup failed: %s", esp_err_to_name(err));
        return false;
    }
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t calibrationConfig = {
        .unit_id = ADC_UNIT_1,
        .chan = ADC_CHANNEL_0,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT
    };
    err = adc_cali_create_scheme_curve_fitting(&calibrationConfig,
                                                &adcCalibration);
    adcCalibrated = err == ESP_OK;
    if (!adcCalibrated) {
        ESP_LOGW(TAG, "ADC calibration unavailable (%s); using raw estimate",
                 esp_err_to_name(err));
    }
#endif
    return true;
}

uint8_t readBatteryPercent() {
    if (!adcHandle) return 0;
    const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
    if (lastBatteryReadUs != 0 &&
        nowUs - lastBatteryReadUs < 60000000ULL) return batteryPercent;
    uint32_t sumMv = 0;
    for (int i = 0; i < 16; ++i) {
        int raw = 0;
        if (adc_oneshot_read(adcHandle, ADC_CHANNEL_0, &raw) != ESP_OK) {
            ESP_LOGE(TAG, "Battery ADC read failed");
            return batteryPercent;
        }
        int pinMv = 0;
        if (adcCalibrated) {
            if (adc_cali_raw_to_voltage(adcCalibration, raw, &pinMv) != ESP_OK) {
                ESP_LOGE(TAG, "Battery ADC calibration conversion failed");
                return batteryPercent;
            }
        } else {
            pinMv = raw * 3100 / 4095;
        }
        sumMv += static_cast<uint32_t>(pinMv);
        esp_rom_delay_us(100);
    }
    const uint32_t pinMv = (sumMv + 8) / 16;
    const uint32_t batteryMv = pinMv * 2;
    if (batteryMv <= 3300) batteryPercent = 0;
    else if (batteryMv >= 4200) batteryPercent = 100;
    else batteryPercent = static_cast<uint8_t>((batteryMv - 3300) * 100 / 900);
    lastBatteryReadUs = nowUs;
    return batteryPercent;
}

void updateBleInfo() {
    uint32_t epoch = 0;
    if (clockSynced) {
        const time_t now = time(nullptr);
        if (now >= static_cast<time_t>(MIN_PRAWIDLOWY_EPOCH) &&
            now <= static_cast<time_t>(UINT32_MAX)) {
            epoch = static_cast<uint32_t>(now);
        }
    }
    bleServiceUpdate(history.lastSeq(), totalRotations, readBatteryPercent(),
                     epoch);
}

esp_err_t configureContactWake(bool contactLow) {
    const gpio_int_type_t wakeLevel = contactLow
                                         ? GPIO_INTR_HIGH_LEVEL
                                         : GPIO_INTR_LOW_LEVEL;
    const esp_err_t err = gpio_wakeup_enable(
        static_cast<gpio_num_t>(GPIO_KONTAKTRON), wakeLevel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO wake configuration failed: %s", esp_err_to_name(err));
    }
    return err;
}

void IRAM_ATTR contactIsr(void*) {
    BaseType_t higherPriorityTaskWoken = pdFALSE;
    const ContactEdge edge = {
        .timeUs = static_cast<uint64_t>(esp_timer_get_time()),
        .low = gpio_get_level(static_cast<gpio_num_t>(GPIO_KONTAKTRON)) == 0
    };
    gpio_intr_disable(static_cast<gpio_num_t>(GPIO_KONTAKTRON));
    if (xQueueSendFromISR(contactEdgeQueue, &edge,
                          &higherPriorityTaskWoken) != pdPASS) {
        portENTER_CRITICAL_ISR(&contactQueueMux);
        ++contactQueueOverflows;
        portEXIT_CRITICAL_ISR(&contactQueueMux);
    }
    if (appTaskHandle) {
        xTaskNotifyFromISR(appTaskHandle, APP_EVENT_GPIO, eSetBits,
                           &higherPriorityTaskWoken);
    }
    if (higherPriorityTaskWoken) portYIELD_FROM_ISR();
}

void acceptRotation(uint64_t edgeTimeUs) {
    if (lastRotationTimeKnown &&
        edgeTimeUs - lastRotationTimeUs < ROTATION_DEAD_TIME_US) return;
    lastRotationTimeUs = edgeTimeUs;
    lastRotationTimeKnown = true;
    if (totalRotations < UINT32_MAX) ++totalRotations;
    if (currentWindowEpoch == 0) {
        if (unsyncedCount < UINT32_MAX) ++unsyncedCount;
        currentWindowCount = unsyncedCount;
    } else if (currentWindowCount < UINT32_MAX) {
        ++currentWindowCount;
    }
    if (totalRotations - lastCheckpointTotal >= TOTAL_CHECKPOINT_STEP) {
        savePersistentState();
    }
    updateBleInfo();
}

void processContactLevel(bool low, uint64_t timeUs) {
    if (low == contactIsLow) return;
    contactIsLow = low;
    if (low) acceptRotation(timeUs);
}

void processContactEdges() {
    ESP_ERROR_CHECK(gpio_intr_disable(
        static_cast<gpio_num_t>(GPIO_KONTAKTRON)));
    ContactEdge edge{};
    while (xQueueReceive(contactEdgeQueue, &edge, 0) == pdTRUE) {
        processContactLevel(edge.low, edge.timeUs);
    }

    const bool actualLow =
        gpio_get_level(static_cast<gpio_num_t>(GPIO_KONTAKTRON)) == 0;
    processContactLevel(actualLow, static_cast<uint64_t>(esp_timer_get_time()));

    ESP_ERROR_CHECK(configureContactWake(contactIsLow));
    ESP_ERROR_CHECK(gpio_intr_enable(static_cast<gpio_num_t>(GPIO_KONTAKTRON)));

    const bool levelAfterEnable =
        gpio_get_level(static_cast<gpio_num_t>(GPIO_KONTAKTRON)) == 0;
    if (levelAfterEnable != contactIsLow) {
        ESP_ERROR_CHECK(gpio_intr_disable(
            static_cast<gpio_num_t>(GPIO_KONTAKTRON)));
        processContactLevel(levelAfterEnable,
                            static_cast<uint64_t>(esp_timer_get_time()));
        ESP_ERROR_CHECK(configureContactWake(contactIsLow));
        ESP_ERROR_CHECK(gpio_intr_enable(
            static_cast<gpio_num_t>(GPIO_KONTAKTRON)));
    }
    portENTER_CRITICAL(&contactQueueMux);
    const uint32_t overflowCount = contactQueueOverflows;
    portEXIT_CRITICAL(&contactQueueMux);
    if (overflowCount != 0 && !contactQueueOverflowReported) {
        ESP_LOGE(TAG, "GPIO edge queue overflowed %lu times",
                 static_cast<unsigned long>(overflowCount));
        contactQueueOverflowReported = true;
    }
}

void processSyncCommand(const SyncCommand& command) {
    NoLightSleepGuard transferLock;
    if (!transferLock.acquired()) {
        ESP_LOGE(TAG, "Cannot hold awake lock for history transfer");
        return;
    }
    if (!bleServiceHistorySubscribed(command.connHandle) ||
        (command.paged && command.toSeq == UINT32_MAX)) {
        ESP_LOGE(TAG, "History request is invalid or HIST is not subscribed");
        return;
    }

    std::array<Rekord, BLE_REKORDOW_NA_STRONE> records{};
    ESP_LOGI(TAG, "HIST start freeHeap=%lu minFreeHeap=%lu",
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
             static_cast<unsigned long>(
                 heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT)));
    uint32_t cursor = command.fromSeq;
    uint32_t oldestSeq = 0;
    size_t count = 0;
    bool success = true;
    do {
        const uint32_t endSeq = command.paged ? command.toSeq : LAST_SEQ_MAX;
        if (!history.readPage(cursor, endSeq, records.data(), records.size(),
                              count, oldestSeq) ||
            !bleServiceSendRecords(records.data(), count, command.connHandle)) {
            success = false;
            break;
        }
        if (command.paged) {
            const Rekord marker{UINT32_MAX, oldestSeq,
                                static_cast<uint16_t>(count)};
            success = bleServiceSendRecord(marker, command.connHandle);
            processContactEdges();
            break;
        }
        processContactEdges();
        if (count < records.size() || count == 0) break;
        cursor = records[count - 1].seq + 1;
    } while (cursor <= LAST_SEQ_MAX);

    if (success && !command.paged) {
        const Rekord marker{UINT32_MAX, 0, 0};
        success = bleServiceSendRecord(marker, command.connHandle);
    }
    if (!success) {
        ESP_LOGE(TAG, "History transfer interrupted; records remain stored");
    }
    ESP_LOGI(TAG, "HIST end freeHeap=%lu minFreeHeap=%lu",
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
             static_cast<unsigned long>(
                 heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT)));
}

TickType_t nextWaitTicks() {
    uint64_t waitUs = UINT64_MAX;
    const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
    if (startupTimeUs + STARTUP_AWAKE_MS * 1000ULL > nowUs) {
        waitUs = startupTimeUs + STARTUP_AWAKE_MS * 1000ULL - nowUs;
    }
    if (bleServiceConnected()) {
        const uint64_t lastActivity = bleServiceLastActivityUs();
        const uint64_t timeoutUs = 120000000ULL;
        if (lastActivity + timeoutUs > nowUs) {
            waitUs = std::min(waitUs, lastActivity + timeoutUs - nowUs);
        } else {
            waitUs = 1;
        }
    }
    if (clockSynced) {
        const time_t epoch = time(nullptr);
        if (epoch >= static_cast<time_t>(MIN_PRAWIDLOWY_EPOCH) &&
            epoch <= static_cast<time_t>(UINT32_MAX)) {
            const uint32_t nextBoundary =
                (alignedWindow(static_cast<uint32_t>(epoch)) + OKNO_SEKUNDY);
            const uint64_t seconds = nextBoundary > static_cast<uint32_t>(epoch)
                                         ? nextBoundary - static_cast<uint32_t>(epoch)
                                         : 1;
            waitUs = std::min(waitUs, seconds * 1000000ULL);
        }
    }
    TickType_t waitTicks = portMAX_DELAY;
    if (waitUs != UINT64_MAX) {
        const uint64_t waitMs = (waitUs + 999ULL) / 1000ULL;
        const uint64_t ticks = pdMS_TO_TICKS(waitMs);
        waitTicks = static_cast<TickType_t>(std::max<uint64_t>(1, ticks));
    }
    return waitTicks;
}

void setupPowerManagement() {
    const esp_pm_config_t config = {
        .max_freq_mhz = 80,
        .min_freq_mhz = 40,
        .light_sleep_enable = true
    };
    ESP_ERROR_CHECK(esp_pm_configure(&config));
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "startup",
                                       &noLightSleepLock));
    ESP_ERROR_CHECK(esp_pm_lock_acquire(noLightSleepLock));
}

void setupContactInput() {
    contactEdgeQueue = xQueueCreateStatic(
        CONTACT_EDGE_QUEUE_SIZE, sizeof(ContactEdge), contactEdgeQueueBuffer,
        &contactEdgeQueueStorage);
    ESP_ERROR_CHECK(contactEdgeQueue ? ESP_OK : ESP_ERR_NO_MEM);
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << GPIO_KONTAKTRON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE
    };
    ESP_ERROR_CHECK(gpio_config(&config));
    esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(gpio_isr_handler_add(
        static_cast<gpio_num_t>(GPIO_KONTAKTRON), contactIsr, nullptr));
    ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
    contactIsLow = gpio_get_level(static_cast<gpio_num_t>(GPIO_KONTAKTRON)) == 0;
    ESP_ERROR_CHECK(configureContactWake(contactIsLow));
}

void initializeNvs() {
    ESP_ERROR_CHECK(nvs_flash_init());
}
}

extern "C" void app_main() {
    appTaskHandle = xTaskGetCurrentTaskHandle();
    startupTimeUs = static_cast<uint64_t>(esp_timer_get_time());
    ESP_LOGI(TAG, "ESP-IDF %s, reset=%d", esp_get_idf_version(),
             static_cast<int>(esp_reset_reason()));
    ESP_LOGI(TAG, "Protocol v%u; freeHeap=%lu minFreeHeap=%lu",
             PROTOKOL_WERSJA,
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
             static_cast<unsigned long>(heap_caps_get_minimum_free_size(
                 MALLOC_CAP_8BIT)));

    setupPowerManagement();
    initializeNvs();
    ESP_ERROR_CHECK(loadPersistentState());
    ESP_ERROR_CHECK(history.begin());
    setupContactInput();
    initializeBatteryAdc();
    ESP_ERROR_CHECK(bleServiceInit(deviceId));
    updateBleInfo();
    ESP_LOGI(TAG, "Light Sleep configured; 30s startup awake window");
    ESP_LOGI(TAG, "Ready: freeHeap=%lu minFreeHeap=%lu",
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
             static_cast<unsigned long>(
                 heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT)));

    while (true) {
        uint32_t events = 0;
        const TickType_t waitTicks = nextWaitTicks();
        xTaskNotifyWait(0, UINT32_MAX, &events, waitTicks);

        processContactEdges();
        if ((events & APP_EVENT_BLE) != 0) {
            const bool connected = bleServiceConnected();
            if (connected && !connectionLockHeld) {
                ESP_ERROR_CHECK(esp_pm_lock_acquire(noLightSleepLock));
                connectionLockHeld = true;
            } else if (!connected && connectionLockHeld) {
                ESP_ERROR_CHECK(esp_pm_lock_release(noLightSleepLock));
                connectionLockHeld = false;
            }
            uint32_t epoch = 0;
            if (bleServicePopTime(epoch) && !setClock(epoch)) {
                ESP_LOGE(TAG, "Time update could not be applied safely");
            }
            SyncCommand command{};
            if (bleServicePopCommand(command)) processSyncCommand(command);
        }

        if (startupTimeUs + STARTUP_AWAKE_MS * 1000ULL <=
            static_cast<uint64_t>(esp_timer_get_time())) {
            if (!startupLockReleased) {
                ESP_ERROR_CHECK(esp_pm_lock_release(noLightSleepLock));
                startupLockReleased = true;
                ESP_LOGI(TAG, "Startup awake lock released");
            }
        }
        const uint32_t previousSeq = history.lastSeq();
        checkWindowBoundary();
        if (history.lastSeq() != previousSeq) updateBleInfo();

        const uint16_t handle = bleServiceConnectionHandle();
        if (handle != BLE_HS_CONN_HANDLE_NONE) {
            const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
            const uint64_t lastActivity = bleServiceLastActivityUs();
            if (nowUs - lastActivity >= 120000000ULL) {
                ESP_LOGI(TAG, "Disconnecting client after 120s without GATT activity");
                bleServiceDisconnect(handle);
            }
        }
        if ((events & (APP_EVENT_GPIO | APP_EVENT_BLE)) != 0) updateBleInfo();
    }
}
