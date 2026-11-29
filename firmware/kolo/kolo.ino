#include <Arduino.h>
#include <esp_task_wdt.h>
#include <esp_random.h>
#include <esp_system.h>
#include <Preferences.h>

#include "config.h"
#include "Czas.h"
#include "KoloOperacje.h"
#include "BleSerwis.h"

RTC_DATA_ATTR bool rtc_stanPrzedSnem = true;

void setup() {
    setCpuFrequencyMhz(80);
    Serial.begin(115200);
    pinMode(GPIO_KONTAKTRON, INPUT_PULLUP);

    bool obecnyStan = digitalRead(GPIO_KONTAKTRON);
    const bool rtcZaufany = esp_reset_reason() == ESP_RST_DEEPSLEEP &&
                            czyStanRTCZaufany();
    if (!rtcZaufany) {
        rtc_biezaceOknoEpoch = 0;
        rtc_biezaceObroty = 0;
        rtc_obrotyBezCzasu = 0;
        rtc_calkowityLicznik = 0;
        rtc_czasZsynchronizowany = false;
        rtc_znacznikStanu = 0;
        rtc_znacznikStanuOdwrotny = 0;
        rtc_stanPrzedSnem = obecnyStan;
    }

    // --- ULTRA-SZYBKA ŚCIEŻKA (Włącza się tylko, gdy obudzono GPIO, a czas reklamy nie nadszedł) ---
    const bool szybkaSciezka = rtcZaufany && zasilanie.czySzybkaSciezka();
    if (rtcZaufany && !szybkaSciezka && rtc_czasZsynchronizowany &&
        !Czas::odtworzZKopiiRTC()) {
        Serial.println("Blad: nie mozna odtworzyc czasu z kopii RTC.");
    }
    if (szybkaSciezka) {
        delay(30); // Hardwarowy Debounce dla uśpienia
        obecnyStan = digitalRead(GPIO_KONTAKTRON);
        if (obecnyStan == HIGH && rtc_stanPrzedSnem == LOW) {
            if (rtc_calkowityLicznik < UINT32_MAX) ++rtc_calkowityLicznik;
            if (rtc_czasZsynchronizowany) {
                if (rtc_biezaceObroty < UINT32_MAX) ++rtc_biezaceObroty;
            } else if (rtc_obrotyBezCzasu < UINT32_MAX) {
                ++rtc_obrotyBezCzasu;
            }
        }
        rtc_stanPrzedSnem = obecnyStan;
        zasilanie.uspijDoDeadline(obecnyStan);
        return; // Zakończ od razu
    }

    // --- PEŁNY START / OKRESOWY REKLAMOWY WAKEUP ---
    esp_task_wdt_config_t wdt_config = { .timeout_ms = 15000, .idle_core_mask = 0, .trigger_panic = true };
    if (esp_task_wdt_reconfigure(&wdt_config) != ESP_OK) esp_task_wdt_init(&wdt_config);
    esp_task_wdt_add(NULL);

    Preferences pref;
    if (!pref.begin("kolo", false)) {
        Serial.println("Blad: nie mozna otworzyc namespace NVS kolo.");
        idUrzadzenia = esp_random();
        if (idUrzadzenia == 0) idUrzadzenia = 1;
    } else {
        idUrzadzenia = pref.getUInt("idUrz", 0);
        if (idUrzadzenia == 0) {
            idUrzadzenia = esp_random();
            if (idUrzadzenia == 0) idUrzadzenia = 1;
            if (pref.putUInt("idUrz", idUrzadzenia) != sizeof(idUrzadzenia)) {
                Serial.println("Blad: nie mozna zapisac ID urzadzenia do NVS.");
            }
        }
        pref.end();
    }

    okno.odtworzStan(rtc_biezaceOknoEpoch, rtc_biezaceObroty, rtc_obrotyBezCzasu, rtc_calkowityLicznik, rtc_czasZsynchronizowany);
    inicjalizujLicznikNVS(rtcZaufany);
    if (!historia.begin()) {
        Serial.println("Blad: inicjalizacja historii LittleFS/NVS nie powiodla sie.");
        zapiszStanDoRTC();
        rtc_stanPrzedSnem = digitalRead(GPIO_KONTAKTRON);
        zasilanie.uspijPoInterwale(rtc_stanPrzedSnem,
                                   okno.czyCzasZsynchronizowany());
        return;
    }
    historiaGotowa = true;
    
    delay(30);
    obecnyStan = digitalRead(GPIO_KONTAKTRON);
    if (obecnyStan == HIGH && rtc_stanPrzedSnem == LOW) okno.dodajObrot();
    
    rtc_stanPrzedSnem = obecnyStan;
    debounce.reset(obecnyStan, millis());
    if (!historia.pobierzInicjalnySeq(aktualnySeqCache)) {
        Serial.println("Blad: nie mozna odczytac ostatniego seq historii.");
        historiaGotowa = false;
        return;
    }
    dziennik.ustawOstatniSeq(aktualnySeqCache);
    
    flushZamknieteOkna(false); // Opróżnij okno bez wywołań NimBLE przed inicjalizacją

    if (!bleSerwis.inicjalizuj()) {
        Serial.println("Blad: inicjalizacja BLE nie powiodla sie.");
        zapiszStanDoRTC();
        rtc_stanPrzedSnem = digitalRead(GPIO_KONTAKTRON);
        zasilanie.uspijPoInterwale(rtc_stanPrzedSnem,
                                   okno.czyCzasZsynchronizowany());
        return;
    }
    aktualizujDaneBle();
    poczatekAktywnosciMs = millis();
}

void loop() {
    if (!historiaGotowa) {
        esp_task_wdt_reset();
        Serial.println("Blad: historia niedostepna, przejscie w sen awaryjny.");
        zapiszStanDoRTC();
        rtc_stanPrzedSnem = digitalRead(GPIO_KONTAKTRON);
        zasilanie.uspijPoInterwale(rtc_stanPrzedSnem,
                                   okno.czyCzasZsynchronizowany());
        return;
    }

    esp_task_wdt_reset();

    // 1. Odbiór nowego czasu po podłączeniu komórki
    uint32_t nowyCzasEpoch;
    if (bleSerwis.pobierzNowyCzas(nowyCzasEpoch)) {
        Czas::ustawCzas(nowyCzasEpoch);
        ustawCzasBezpiecznie(nowyCzasEpoch);
        aktualizujDaneBle();
    }

    // 2. Transfer Historii (Bez kasowania rekordów!)
    if (bleSerwis.flagNowaKomenda) {
        flushZamknieteOkna();
        bleSerwis.obsluzWysylkeHistorii(historia);
    }

    // 3. Aktywne zliczanie obrotów (gdy reklama działa / połączony)
    bool stan = digitalRead(GPIO_KONTAKTRON);
    if (debounce.przetworz(millis(), stan)) {
        okno.dodajObrot();
        aktualizujDaneBle();
    }

    // 4. Okresowe domykanie okien
    flushZamknieteOkna();

    // 5. Zarządzanie uśpieniem
    uint32_t aktywnoscRef = poczatekAktywnosciMs > bleSerwis.ostatniaAktywnoscMs ? poczatekAktywnosciMs : bleSerwis.ostatniaAktywnoscMs;
    uint32_t limitBezczynnosci = bleSerwis.czyPolaczony ? BEZCZYNNOSC_TIMEOUT_MS : CZAS_TRWANIA_REKLAMY_MS;
    
    if (millis() - aktywnoscRef > limitBezczynnosci) {
        flushZamknieteOkna();
        zapiszStanDoRTC();
        rtc_stanPrzedSnem = digitalRead(GPIO_KONTAKTRON);
        zasilanie.uspijPoInterwale(rtc_stanPrzedSnem,
                                   okno.czyCzasZsynchronizowany());
    }
    
    delay(10);
}