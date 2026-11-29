#include "KoloOperacje.h"
#include <Arduino.h>
#include <Preferences.h>
#include <nvs.h>
#include "Czas.h"
#include "config.h"

namespace {
constexpr uint32_t ZNACZNIK_STANU_RTC = 0x4B4F4C4FUL;
}

RTC_DATA_ATTR uint32_t rtc_biezaceOknoEpoch = 0;
RTC_DATA_ATTR uint32_t rtc_biezaceObroty = 0;
RTC_DATA_ATTR uint32_t rtc_obrotyBezCzasu = 0;
RTC_DATA_ATTR uint32_t rtc_calkowityLicznik = 0;
RTC_DATA_ATTR bool rtc_czasZsynchronizowany = false;
RTC_DATA_ATTR uint32_t rtc_znacznikStanu = 0;
RTC_DATA_ATTR uint32_t rtc_znacznikStanuOdwrotny = 0;
RTC_DATA_ATTR uint32_t rtc_ostatniCheckpointObrotow = 0;
RTC_DATA_ATTR bool rtc_checkpointObrotowZnany = false;

OknoObrotow okno;
Debounce debounce(DEBOUNCE_MS);
Historia historia;
Dziennik dziennik;
Zasilanie zasilanie;
uint32_t idUrzadzenia = 0;
uint32_t aktualnySeqCache = 0;
uint32_t poczatekAktywnosciMs = 0;
bool historiaGotowa = false;

bool czyStanRTCZaufany() {
    return rtc_znacznikStanu == ZNACZNIK_STANU_RTC &&
           rtc_znacznikStanuOdwrotny == ~ZNACZNIK_STANU_RTC;
}

void inicjalizujLicznikNVS(bool stanRTCZaufany) {
    if (stanRTCZaufany) return;

    nvs_handle_t uchwyt;
    const esp_err_t bladOtwarcia = nvs_open("kolo", NVS_READONLY, &uchwyt);
    uint32_t licznikNVS = 0;
    bool odczytano = false;

    if (bladOtwarcia == ESP_ERR_NVS_NOT_FOUND) {
        odczytano = true;
    } else if (bladOtwarcia != ESP_OK) {
        Serial.printf("Blad: nie mozna otworzyc NVS do odczytu obrotow: %s\n",
                      esp_err_to_name(bladOtwarcia));
    } else {
        const esp_err_t bladOdczytu = nvs_get_u32(uchwyt, "obroty", &licznikNVS);
        nvs_close(uchwyt);
        if (bladOdczytu == ESP_OK || bladOdczytu == ESP_ERR_NVS_NOT_FOUND) {
            odczytano = true;
        } else {
            Serial.printf("Blad: nie mozna odczytac licznika obrotow z NVS: %s\n",
                          esp_err_to_name(bladOdczytu));
        }
    }

    if (odczytano) {
        okno.ustawCalkowityLicznik(licznikNVS);
        rtc_ostatniCheckpointObrotow = licznikNVS;
        rtc_checkpointObrotowZnany = true;
    } else {
        rtc_checkpointObrotowZnany = false;
    }
}

void aktualizujDaneBle() {
    InfoData info = {PROTOKOL_WERSJA, idUrzadzenia, aktualnySeqCache,
                     okno.pobierzCalkowityLicznik(),
                     zasilanie.odczytajBaterieProcent(),
                     okno.czyCzasZsynchronizowany() ? Czas::pobierzTeraz() : 0};
    bleSerwis.aktualizujInfo(info);

    AdvPayload adv = {PROTOKOL_WERSJA, idUrzadzenia, aktualnySeqCache,
                      info.licznikObrotow, info.bateriaProc};
    bleSerwis.aktualizujReklame(adv);
}

bool zapiszZamknieteRekordy(std::vector<Rekord>& zamkniete) {
    if (!historiaGotowa) return false;

    bool zapisanoRekord = false;
    for (auto& rekord : zamkniete) {
        rekord.seq = dziennik.przydzielNastepnySeq();
        if (rekord.seq == Dziennik::BRAK_SEQ) {
            Serial.println("Blad: wyczerpano zakres numerow seq.");
            dziennik.ustawOstatniSeq(aktualnySeqCache);
            return false;
        }
        if (!historia.dopiszRekord(rekord)) {
            Serial.println("Blad: nie mozna dopisac rekordu do historii.");
            dziennik.ustawOstatniSeq(aktualnySeqCache);
            return false;
        }
        if (!okno.zatwierdzZamknieteObroty(rekord.epoch, rekord.liczba)) {
            Serial.println("Blad: zapisany rekord nie pasuje do biezacego stanu okna.");
            aktualnySeqCache = rekord.seq;
            dziennik.ustawOstatniSeq(aktualnySeqCache);
            return false;
        }
        aktualnySeqCache = rekord.seq;
        zapisanoRekord = true;
    }

    if (!zapisanoRekord) return false;

    size_t rozmiarHistorii;
    if (!historia.pobierzRozmiarPliku(rozmiarHistorii)) {
        Serial.println("Blad: nie mozna odczytac rozmiaru historii.");
        return false;
    }
    if (rozmiarHistorii >= MAX_ROZMIAR_HISTORII) {
        uint32_t outSeq = 0;
        if (!historia.pobierzInicjalnySeq(outSeq)) {
            Serial.println("Blad: nie mozna odczytac seq przed kompakcja.");
            return false;
        }
        if (!historia.wykonajKompakcje(outSeq)) {
            Serial.println("Blad: kompakcja historii nie powiodla sie.");
            return false;
        }
        dziennik.ustawOstatniSeq(outSeq);
        aktualnySeqCache = outSeq;
    }
    return true;
}

bool ustawCzasBezpiecznie(uint32_t epoch) {
    OknoObrotow kandydat = okno;
    std::vector<Rekord> zamkniete;
    kandydat.ustawCzas(epoch, zamkniete);
    if (!zamkniete.empty() && !zapiszZamknieteRekordy(zamkniete)) return false;
    okno = kandydat;
    return true;
}

void flushZamknieteOkna(bool aktualizujBle) {
    OknoObrotow kandydat = okno;
    std::vector<Rekord> zamkniete = kandydat.sprawdzIZamknijOkno(Czas::pobierzTeraz());
    const bool bylyRekordy = !zamkniete.empty();
    if (!zamkniete.empty() && !zapiszZamknieteRekordy(zamkniete)) return;
    okno = kandydat;
    if (bylyRekordy && aktualizujBle) {
        aktualizujDaneBle();
    }
}

void zapiszStanDoRTC() {
    rtc_biezaceOknoEpoch = okno.pobierzBiezaceOknoEpoch();
    rtc_biezaceObroty = okno.pobierzBiezaceObroty();
    rtc_obrotyBezCzasu = okno.pobierzObrotyBezCzasu();
    rtc_calkowityLicznik = okno.pobierzCalkowityLicznik();
    rtc_czasZsynchronizowany = okno.czyCzasZsynchronizowany();

    if (!rtc_checkpointObrotowZnany ||
        rtc_calkowityLicznik != rtc_ostatniCheckpointObrotow) {
        Preferences pref;
        if (!pref.begin("kolo", false)) {
            Serial.println("Blad: nie mozna otworzyc NVS do zapisu licznika obrotow.");
        } else {
            const size_t zapisano = pref.putUInt("obroty", rtc_calkowityLicznik);
            pref.end();
            if (zapisano == sizeof(rtc_calkowityLicznik)) {
                rtc_ostatniCheckpointObrotow = rtc_calkowityLicznik;
                rtc_checkpointObrotowZnany = true;
            } else {
                Serial.println("Blad: nie mozna zapisac licznika obrotow do NVS.");
            }
        }
    }

    Czas::zapiszKopieRTC();
    rtc_znacznikStanu = ZNACZNIK_STANU_RTC;
    rtc_znacznikStanuOdwrotny = ~ZNACZNIK_STANU_RTC;
}
