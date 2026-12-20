#include "BleSerwis.h"
#include "config.h"
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <algorithm>

namespace {
bool heapWystarcza() {
    const uint32_t wolnyHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (wolnyHeap >= MIN_WOLNY_HEAP_HISTORII &&
        heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >=
            MIN_WOLNY_HEAP_HISTORII) return true;

    Serial.printf("Blad: za malo wolnego heap BLE (wolny=%lu B, najwiekszy blok=%lu B).\n",
                  static_cast<unsigned long>(wolnyHeap),
                  static_cast<unsigned long>(
                      heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
    return false;
}

void wypiszStanHeap(const char* etap) {
    Serial.printf("BLE HIST heap %s: wolny=%lu B, minimum=%lu B.\n", etap,
                  static_cast<unsigned long>(
                      heap_caps_get_free_size(MALLOC_CAP_8BIT)),
                  static_cast<unsigned long>(
                      heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT)));
}
}

bool BleSerwis::wyslijRekordy(const Rekord* rekordy, size_t liczba,
                              uint16_t mtu, uint16_t uchwyt) {
    const size_t rekordowWPaczce = (mtu - 3) / sizeof(Rekord);
    if (rekordowWPaczce == 0) return false;

    for (size_t i = 0; i < liczba; i += rekordowWPaczce) {
        const size_t wPaczce = std::min(rekordowWPaczce, liczba - i);
        esp_task_wdt_reset();
        if (!heapWystarcza() ||
            !wyslijPaczkeHistorii(
                reinterpret_cast<const uint8_t*>(rekordy + i),
                wPaczce * sizeof(Rekord), uchwyt)) {
            return false;
        }
        delay(15);
    }
    return true;
}

bool BleSerwis::obsluzWysylkeHistorii(Historia& historia) {
    uint32_t odSeq = 0;
    uint32_t doSeq = 0;
    uint16_t uchwyt = 0;
    bool stronicowana = false;
    if (!pobierzKomende(odSeq, doSeq, uchwyt, stronicowana)) return false;

    bool sukces = false;
    wypiszStanHeap("start");
    if (!pCharHist || !czyPolaczony || !subskrybujeHistorie(uchwyt)) {
        Serial.println("Blad: brak aktywnej subskrypcji HIST.");
    } else if (stronicowana && doSeq == 0xFFFFFFFF) {
        Serial.println("Blad: nieprawidlowy koniec zakresu synchronizacji.");
    } else if (heapWystarcza()) {
        const uint16_t mtu = pobierzMTU(uchwyt);
        std::array<Rekord, BLE_REKORDOW_NA_STRONE> rekordy{};
        uint32_t kursor = odSeq;
        size_t liczba = 0;
        uint32_t najstarszySeq = 0;

        if (mtu > 3 && historia.czytajStroneOdSeq(
                           kursor, stronicowana ? doSeq : 0xFFFFFFFE,
                           rekordy.data(), rekordy.size(), liczba,
                           najstarszySeq)) {
            sukces = true;
            if (!wyslijRekordy(rekordy.data(), liczba, mtu, uchwyt)) {
                sukces = false;
            } else if (stronicowana) {
                const Rekord koniec = {
                    0xFFFFFFFF, najstarszySeq, static_cast<uint16_t>(liczba)};
                sukces = wyslijPaczkeHistorii(
                    reinterpret_cast<const uint8_t*>(&koniec), sizeof(koniec),
                    uchwyt);
            } else {
                while (liczba == rekordy.size() &&
                       rekordy[liczba - 1].seq < 0xFFFFFFFE) {
                    kursor = rekordy[liczba - 1].seq + 1;
                    if (!heapWystarcza() ||
                        !historia.czytajStroneOdSeq(
                            kursor, 0xFFFFFFFE, rekordy.data(), rekordy.size(),
                            liczba, najstarszySeq) ||
                        !wyslijRekordy(rekordy.data(), liczba, mtu, uchwyt)) {
                        sukces = false;
                        break;
                    }
                }
                if (sukces) {
                    const Rekord koniec = {0xFFFFFFFF, 0, 0};
                    sukces = wyslijPaczkeHistorii(
                        reinterpret_cast<const uint8_t*>(&koniec),
                        sizeof(koniec), uchwyt);
                }
            }
        }
    }

    if (!sukces) {
        Serial.println("Blad: transfer HIST przerwany; dane pozostaja w pamieci.");
    }
    wypiszStanHeap("koniec");
    skonsumujKomende(odSeq, doSeq, uchwyt, stronicowana);
    return sukces;
}

bool BleSerwis::wyslijPaczkeHistorii(const uint8_t* dane, size_t rozmiar,
                                     uint16_t uchwyt) {
    const uint16_t mtu = pobierzMTU(uchwyt);
    if (!pCharHist || !czyPolaczony || !subskrybujeHistorie(uchwyt) ||
        !dane || mtu <= 3 || rozmiar > static_cast<size_t>(mtu - 3)) {
        return false;
    }

    for (uint8_t proba = 0; proba < 3; ++proba) {
        esp_task_wdt_reset();
        if (!heapWystarcza()) return false;
        if (pCharHist->notify(dane, rozmiar, uchwyt)) {
            ostatniaAktywnoscMs = millis();
            return true;
        }
        delay(50);
    }
    return false;
}

uint16_t BleSerwis::pobierzMTU(uint16_t uchwyt) {
    if (!pServer || !czyPolaczony) return 23;
    const uint16_t mtu = pServer->getPeerMTU(uchwyt);
    return mtu == 0 ? 23 : mtu;
}
