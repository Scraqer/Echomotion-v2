#include "Zasilanie.h"
#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_rtc_time.h>
#include <sys/time.h>
#include <limits>
#include "Czas.h"
#include "config.h"

namespace {
RTC_DATA_ATTR uint64_t docelowyCzasWybudzeniaUs = 0;

uint64_t pobierzTerazUs() {
    return esp_rtc_get_time_us();
}

void skonfigurujGPIO(bool stanKontaktronu) {
    esp_deep_sleep_enable_gpio_wakeup(
        (1ULL << GPIO_KONTAKTRON),
        stanKontaktronu ? ESP_GPIO_WAKEUP_GPIO_LOW : ESP_GPIO_WAKEUP_GPIO_HIGH);
}
}

Zasilanie::Zasilanie(uint8_t adcPin) : pinADC(adcPin) {}

uint8_t Zasilanie::odczytajBaterieProcent() {
    uint32_t sumaMiliVolt = 0;
    constexpr uint8_t LICZBA_PROBEK = 16;
    
    for (int i = 0; i < LICZBA_PROBEK; i++) {
        sumaMiliVolt += analogReadMilliVolts(pinADC);
        delayMicroseconds(100);
    }
    
    const uint32_t avgMiliVolt = (sumaMiliVolt + LICZBA_PROBEK / 2) / LICZBA_PROBEK;
    const uint32_t napiecieBateriiMv = avgMiliVolt * 2;
    const uint32_t minMv = 3300;
    const uint32_t zakresMv = 900;
    if (napiecieBateriiMv <= minMv) return 0;
    if (napiecieBateriiMv >= minMv + zakresMv) return 100;
    return static_cast<uint8_t>(((napiecieBateriiMv - minMv) * 100) / zakresMv);
}

bool Zasilanie::czySzybkaSciezka() {
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_GPIO) return false;
    return pobierzTerazUs() < docelowyCzasWybudzeniaUs;
}

void Zasilanie::uspijDoDeadline(bool stanKontaktronu) {
    const uint64_t terazUs = pobierzTerazUs();
    const uint64_t pozostaloUs =
        docelowyCzasWybudzeniaUs > terazUs ? docelowyCzasWybudzeniaUs - terazUs : 1;
    esp_sleep_enable_timer_wakeup(pozostaloUs);
    skonfigurujGPIO(stanKontaktronu);
    esp_deep_sleep_start();
}

void Zasilanie::uspijPoInterwale(bool stanKontaktronu, bool czasZsynchronizowany) {
    const uint64_t terazUs = pobierzTerazUs();
    uint64_t interwalUs = CZAS_REKLAMY_S * 1000000ULL;
    if (czasZsynchronizowany) {
        struct timeval tv;
        if (gettimeofday(&tv, nullptr) == 0 && tv.tv_sec >= 0 &&
            static_cast<uint64_t>(tv.tv_sec) <=
                std::numeric_limits<uint32_t>::max() &&
            Czas::czasWazny(static_cast<uint32_t>(tv.tv_sec))) {
            const uint64_t terazEpoch = static_cast<uint64_t>(tv.tv_sec);
            const uint64_t nastepnaGranica =
                ((terazEpoch / OKNO_SEKUNDY) + 1) * OKNO_SEKUNDY * 1000000ULL;
            const uint64_t terazScisleUs =
                terazEpoch * 1000000ULL + static_cast<uint64_t>(tv.tv_usec);
            if (nastepnaGranica > terazScisleUs &&
                nastepnaGranica - terazScisleUs < interwalUs) {
                interwalUs = nastepnaGranica - terazScisleUs;
            }
        }
    }

    docelowyCzasWybudzeniaUs = terazUs + interwalUs;
    esp_sleep_enable_timer_wakeup(interwalUs);
    skonfigurujGPIO(stanKontaktronu);
    esp_deep_sleep_start();
}