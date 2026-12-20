#include "ble_service.h"

#include <algorithm>
#include <cstring>
#include <ctime>

#include "app_events.h"
#include "config.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_hs_id.h"
#include "host/ble_hs_mbuf.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

namespace {
constexpr char TAG[] = "ble";
constexpr size_t COMMAND_V3_SIZE = 12;
constexpr size_t COMMAND_OLD_SIZE = 4;
constexpr char DEVICE_NAME[] = "Kolo-Chomika";
constexpr uint16_t ADV_INTERVAL_MIN = 1600;
constexpr uint16_t ADV_INTERVAL_MAX = 2056;

const ble_uuid128_t serviceUuid = BLE_UUID128_INIT(
    0x4b, 0x91, 0x31, 0xc3, 0xc9, 0xc5, 0xcc, 0x8f,
    0x9e, 0x45, 0xb5, 0x1f, 0x01, 0xc2, 0xaf, 0x4f);
const ble_uuid128_t timeUuid = BLE_UUID128_INIT(
    0xa9, 0x26, 0x1b, 0x36, 0x07, 0xea, 0xf5, 0xb7,
    0x88, 0x46, 0xe1, 0x36, 0x3e, 0x48, 0xb5, 0xbe);
const ble_uuid128_t historyUuid = BLE_UUID128_INIT(
    0xaa, 0x26, 0x1b, 0x36, 0x07, 0xea, 0xf5, 0xb7,
    0x88, 0x46, 0xe1, 0x36, 0x3e, 0x48, 0xb5, 0xbe);
const ble_uuid128_t commandUuid = BLE_UUID128_INIT(
    0xab, 0x26, 0x1b, 0x36, 0x07, 0xea, 0xf5, 0xb7,
    0x88, 0x46, 0xe1, 0x36, 0x3e, 0x48, 0xb5, 0xbe);
const ble_uuid128_t infoUuid = BLE_UUID128_INIT(
    0xac, 0x26, 0x1b, 0x36, 0x07, 0xea, 0xf5, 0xb7,
    0x88, 0x46, 0xe1, 0x36, 0x3e, 0x48, 0xb5, 0xbe);

portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
InfoData infoData{PROTOKOL_WERSJA, 0, 0, 0, 0, 0};
uint32_t deviceId = 0;
uint32_t pendingEpoch = 0;
bool timePending = false;
SyncCommand pendingCommand{};
bool commandPending = false;
uint16_t connectionHandle = BLE_HS_CONN_HANDLE_NONE;
uint16_t historyValueHandle = 0;
uint16_t infoValueHandle = 0;
bool historySubscribed = false;
uint64_t lastActivityUs = 0;
uint64_t lastAdvUpdateUs = 0;
uint8_t ownAddressType = 0;
bool advertising = false;

void noteActivity() {
    portENTER_CRITICAL(&stateMux);
    lastActivityUs = static_cast<uint64_t>(esp_timer_get_time());
    portEXIT_CRITICAL(&stateMux);
}

uint32_t readU32LE(const uint8_t* bytes) {
    return static_cast<uint32_t>(bytes[0]) |
           (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) |
           (static_cast<uint32_t>(bytes[3]) << 24);
}

bool writeAdvFields() {
    uint8_t manufacturer[sizeof(AdvPayload) + 2] = {
        static_cast<uint8_t>(COMPANY_ID & 0xFF),
        static_cast<uint8_t>(COMPANY_ID >> 8)
    };
    AdvPayload payload{};
    portENTER_CRITICAL(&stateMux);
    payload = {infoData.wersja, infoData.id, infoData.ostatniSeq,
               infoData.licznikObrotow, infoData.bateriaProc};
    portEXIT_CRITICAL(&stateMux);
    std::memcpy(manufacturer + 2, &payload, sizeof(payload));

    ble_hs_adv_fields fields{};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.mfg_data = manufacturer;
    fields.mfg_data_len = sizeof(manufacturer);
    ble_hs_adv_fields response{};
    response.name = reinterpret_cast<const uint8_t*>(DEVICE_NAME);
    response.name_len = sizeof(DEVICE_NAME) - 1;
    response.name_is_complete = 1;
    const int advErr = ble_gap_adv_set_fields(&fields);
    const int rspErr = ble_gap_adv_rsp_set_fields(&response);
    if (advErr != 0 || rspErr != 0) {
        ESP_LOGE(TAG, "Advertising data update failed (%d, %d)", advErr, rspErr);
        return false;
    }
    return true;
}

int gapEvent(struct ble_gap_event* event, void* arg);

int startAdvertising() {
    portENTER_CRITICAL(&stateMux);
    const bool connected = connectionHandle != BLE_HS_CONN_HANDLE_NONE;
    portEXIT_CRITICAL(&stateMux);
    if (connected) return 0;
    ble_gap_adv_params params{};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = ADV_INTERVAL_MIN;
    params.itvl_max = ADV_INTERVAL_MAX;
    const int err = ble_gap_adv_start(ownAddressType, nullptr, BLE_HS_FOREVER,
                                      &params, gapEvent, nullptr);
    portENTER_CRITICAL(&stateMux);
    advertising = err == 0;
    if (err == 0) lastAdvUpdateUs = static_cast<uint64_t>(esp_timer_get_time());
    portEXIT_CRITICAL(&stateMux);
    if (err != 0) ESP_LOGE(TAG, "Advertising start failed: %d", err);
    else ESP_LOGI(TAG, "Advertising active at 1000-1285 ms interval");
    return err;
}

void onSync() {
    const int err = ble_hs_id_infer_auto(0, &ownAddressType);
    if (err != 0) {
        ESP_LOGE(TAG, "Address setup failed: %d", err);
        return;
    }
    if (writeAdvFields()) startAdvertising();
}

int gapEvent(struct ble_gap_event* event, void*) {
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                portENTER_CRITICAL(&stateMux);
                connectionHandle = event->connect.conn_handle;
                historySubscribed = false;
                lastActivityUs = static_cast<uint64_t>(esp_timer_get_time());
                advertising = false;
                portEXIT_CRITICAL(&stateMux);
                if (appTaskHandle) xTaskNotify(appTaskHandle, APP_EVENT_BLE, eSetBits);
            } else {
                startAdvertising();
            }
            return 0;
        case BLE_GAP_EVENT_DISCONNECT:
            portENTER_CRITICAL(&stateMux);
            connectionHandle = BLE_HS_CONN_HANDLE_NONE;
            historySubscribed = false;
            advertising = false;
            portEXIT_CRITICAL(&stateMux);
            if (appTaskHandle) xTaskNotify(appTaskHandle, APP_EVENT_BLE, eSetBits);
            startAdvertising();
            return 0;
        case BLE_GAP_EVENT_SUBSCRIBE:
            portENTER_CRITICAL(&stateMux);
            if (event->subscribe.attr_handle == historyValueHandle) {
                historySubscribed = event->subscribe.cur_notify;
            }
            lastActivityUs = static_cast<uint64_t>(esp_timer_get_time());
            portEXIT_CRITICAL(&stateMux);
            if (appTaskHandle) xTaskNotify(appTaskHandle, APP_EVENT_BLE, eSetBits);
            return 0;
        case BLE_GAP_EVENT_MTU:
            noteActivity();
            return 0;
        default:
            return 0;
    }
}

int infoAccess(uint16_t, uint16_t, ble_gatt_access_ctxt* ctxt, void*) {
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) return BLE_ATT_ERR_UNLIKELY;
    noteActivity();
    InfoData copy{};
    portENTER_CRITICAL(&stateMux);
    copy = infoData;
    portEXIT_CRITICAL(&stateMux);
    if (copy.epochTeraz != 0) {
        const time_t epoch = time(nullptr);
        if (epoch >= static_cast<time_t>(MIN_PRAWIDLOWY_EPOCH) &&
            epoch <= static_cast<time_t>(UINT32_MAX)) {
            copy.epochTeraz = static_cast<uint32_t>(epoch);
        }
    }
    if (ctxt->offset > sizeof(copy)) return BLE_ATT_ERR_INVALID_OFFSET;
    const auto* bytes = reinterpret_cast<const uint8_t*>(&copy);
    const size_t remaining = sizeof(copy) - ctxt->offset;
    return os_mbuf_append(ctxt->om, bytes + ctxt->offset, remaining) == 0
               ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

int historyAccess(uint16_t, uint16_t, ble_gatt_access_ctxt*, void*) {
    return BLE_ATT_ERR_UNLIKELY;
}

int timeAccess(uint16_t, uint16_t, ble_gatt_access_ctxt* ctxt, void*) {
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    uint8_t bytes[sizeof(uint32_t)]{};
    uint16_t length = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, bytes, sizeof(bytes), &length) != 0 ||
        length != sizeof(bytes)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    const uint32_t epoch = readU32LE(bytes);
    noteActivity();
    if (epoch >= MIN_PRAWIDLOWY_EPOCH) {
        portENTER_CRITICAL(&stateMux);
        pendingEpoch = epoch;
        timePending = true;
        portEXIT_CRITICAL(&stateMux);
        if (appTaskHandle) xTaskNotify(appTaskHandle, APP_EVENT_BLE, eSetBits);
    }
    return 0;
}

int commandAccess(uint16_t connHandle, uint16_t, ble_gatt_access_ctxt* ctxt,
                  void*) {
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    const uint16_t length = OS_MBUF_PKTLEN(ctxt->om);
    uint8_t bytes[COMMAND_V3_SIZE]{};
    uint16_t copied = 0;
    if ((length != COMMAND_OLD_SIZE && length != COMMAND_V3_SIZE) ||
        ble_hs_mbuf_to_flat(ctxt->om, bytes, sizeof(bytes), &copied) != 0 ||
        copied != length) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    const bool paged = length == COMMAND_V3_SIZE;
    if (paged && readU32LE(bytes) != BLE_KOMENDA_STRONY_MAGIC) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    const uint32_t fromSeq = readU32LE(bytes + (paged ? 4 : 0));
    const uint32_t toSeq = paged ? readU32LE(bytes + 8) : UINT32_MAX - 1;
    if (fromSeq > UINT32_MAX - 1 ||
        (paged && (toSeq == UINT32_MAX || fromSeq > toSeq))) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    noteActivity();
    portENTER_CRITICAL(&stateMux);
    pendingCommand.fromSeq = fromSeq;
    pendingCommand.toSeq = toSeq;
    pendingCommand.connHandle = connHandle;
    pendingCommand.paged = paged;
    commandPending = true;
    portEXIT_CRITICAL(&stateMux);
    if (appTaskHandle) xTaskNotify(appTaskHandle, APP_EVENT_BLE, eSetBits);
    return 0;
}

ble_gatt_chr_def characteristics[] = {
    {.uuid = &timeUuid.u, .access_cb = timeAccess, .arg = nullptr,
     .descriptors = nullptr, .flags = BLE_GATT_CHR_F_WRITE, .min_key_size = 0,
     .val_handle = nullptr, .cpfd = nullptr},
    {.uuid = &historyUuid.u, .access_cb = historyAccess, .arg = nullptr,
     .descriptors = nullptr, .flags = BLE_GATT_CHR_F_NOTIFY, .min_key_size = 0,
     .val_handle = &historyValueHandle, .cpfd = nullptr},
    {.uuid = &commandUuid.u, .access_cb = commandAccess, .arg = nullptr,
     .descriptors = nullptr, .flags = BLE_GATT_CHR_F_WRITE, .min_key_size = 0,
     .val_handle = nullptr, .cpfd = nullptr},
    {.uuid = &infoUuid.u, .access_cb = infoAccess, .arg = nullptr,
     .descriptors = nullptr, .flags = BLE_GATT_CHR_F_READ, .min_key_size = 0,
     .val_handle = &infoValueHandle, .cpfd = nullptr},
    {}
};

const ble_gatt_svc_def services[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &serviceUuid.u,
     .includes = nullptr, .characteristics = characteristics},
    {}
};

void hostTask(void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}
}

esp_err_t bleServiceInit(uint32_t id) {
    deviceId = id;
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "NimBLE init failed");
    if (ble_att_set_preferred_mtu(247) != 0) {
        ESP_LOGE(TAG, "Preferred MTU setup failed");
        return ESP_FAIL;
    }
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ESP_RETURN_ON_ERROR(ble_svc_gap_device_name_set(DEVICE_NAME), TAG,
                        "Set device name failed");
    ESP_RETURN_ON_ERROR(ble_gatts_count_cfg(services), TAG,
                        "Count GATT services failed");
    ESP_RETURN_ON_ERROR(ble_gatts_add_svcs(services), TAG,
                        "Add GATT services failed");
    ble_hs_cfg.sync_cb = onSync;
    nimble_port_freertos_init(hostTask);
    return ESP_OK;
}

void bleServiceUpdate(uint32_t lastSeq, uint32_t total, uint8_t battery,
                      uint32_t epoch) {
    portENTER_CRITICAL(&stateMux);
    infoData = {PROTOKOL_WERSJA, deviceId, lastSeq, total, battery, epoch};
    const bool disconnected = connectionHandle == BLE_HS_CONN_HANDLE_NONE;
    const bool advActive = advertising;
    const uint64_t lastAdvUpdate = lastAdvUpdateUs;
    portEXIT_CRITICAL(&stateMux);
    if (!disconnected) return;
    const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
    if (advActive && lastAdvUpdate != 0 &&
        nowUs - lastAdvUpdate < 1000000ULL) return;
    if (advActive) {
        const int stopErr = ble_gap_adv_stop();
        if (stopErr != 0) {
            ESP_LOGE(TAG, "Advertising stop failed: %d", stopErr);
            return;
        }
    }
    if (!writeAdvFields()) return;
    startAdvertising();
}

bool bleServicePopTime(uint32_t& epoch) {
    portENTER_CRITICAL(&stateMux);
    const bool pending = timePending;
    if (pending) {
        epoch = pendingEpoch;
        timePending = false;
    }
    portEXIT_CRITICAL(&stateMux);
    return pending;
}

bool bleServicePopCommand(SyncCommand& command) {
    portENTER_CRITICAL(&stateMux);
    const bool pending = commandPending;
    if (pending) {
        command = pendingCommand;
        commandPending = false;
    }
    portEXIT_CRITICAL(&stateMux);
    return pending;
}

bool bleServiceConnected() {
    portENTER_CRITICAL(&stateMux);
    const bool connected = connectionHandle != BLE_HS_CONN_HANDLE_NONE;
    portEXIT_CRITICAL(&stateMux);
    return connected;
}

bool bleServiceHistorySubscribed(uint16_t connHandle) {
    portENTER_CRITICAL(&stateMux);
    const bool subscribed = historySubscribed && connectionHandle == connHandle;
    portEXIT_CRITICAL(&stateMux);
    return subscribed;
}

uint16_t bleServiceConnectionHandle() {
    portENTER_CRITICAL(&stateMux);
    const uint16_t handle = connectionHandle;
    portEXIT_CRITICAL(&stateMux);
    return handle;
}

uint64_t bleServiceLastActivityUs() {
    portENTER_CRITICAL(&stateMux);
    const uint64_t activity = lastActivityUs;
    portEXIT_CRITICAL(&stateMux);
    return activity;
}

bool bleServiceSendRecords(const Rekord* records, size_t count,
                           uint16_t connHandle) {
    if ((!records && count != 0) || !bleServiceHistorySubscribed(connHandle)) {
        return false;
    }
    const uint16_t mtu = ble_att_mtu(connHandle);
    if (mtu <= 3) return false;
    const size_t perPacket = (mtu - 3) / sizeof(Rekord);
    if (perPacket == 0) return false;

    for (size_t offset = 0; offset < count; offset += perPacket) {
        if (!bleServiceHistorySubscribed(connHandle)) return false;
        const size_t batch = std::min(perPacket, count - offset);
        const size_t bytes = batch * sizeof(Rekord);
        struct os_mbuf* om = ble_hs_mbuf_from_flat(records + offset, bytes);
        if (!om) return false;
        if (ble_gatts_notify_custom(connHandle, historyValueHandle, om) != 0) {
            return false;
        }
        noteActivity();
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    return true;
}

bool bleServiceSendRecord(const Rekord& record, uint16_t connHandle) {
    return bleServiceSendRecords(&record, 1, connHandle);
}

void bleServiceDisconnect(uint16_t connHandle) {
    const int err = ble_gap_terminate(connHandle, BLE_ERR_REM_USER_CONN_TERM);
    if (err != 0 && err != BLE_HS_ENOTCONN) {
        ESP_LOGE(TAG, "Disconnect failed: %d", err);
    }
}
