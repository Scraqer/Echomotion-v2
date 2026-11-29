#include "BleSerwis.h"
#include <esp_task_wdt.h>

bool BleSerwis::obsluzWysylkeHistorii(Historia& historia) {
    uint32_t odSeq;
    uint16_t uchwyt;
    if (!pobierzKomende(odSeq, uchwyt)) return false;

    const bool sukces = [&]() {
        if (!pCharHist || !czyPolaczony || !subskrybujeHistorie(uchwyt)) {
            return false;
        }

        std::vector<Rekord> rekordy;
        if (!historia.czytajOdSeq(odSeq, rekordy)) return false;

        const uint16_t mtu = pobierzMTU(uchwyt);
        if (mtu <= 3) return false;
        const size_t rekordowWPaczce = (mtu - 3) / sizeof(Rekord);
        if (rekordowWPaczce == 0) return false;

        std::vector<Rekord> paczka;
        paczka.reserve(rekordowWPaczce);
        for (const Rekord& rekord : rekordy) {
            esp_task_wdt_reset();
            paczka.push_back(rekord);
            if (paczka.size() == rekordowWPaczce) {
                if (!wyslijPaczkeHistorii(
                        reinterpret_cast<const uint8_t*>(paczka.data()),
                        paczka.size() * sizeof(Rekord), uchwyt)) {
                    return false;
                }
                paczka.clear();
                delay(15);
            }
        }

        if (!paczka.empty() &&
            !wyslijPaczkeHistorii(reinterpret_cast<const uint8_t*>(paczka.data()),
                                  paczka.size() * sizeof(Rekord), uchwyt)) {
            return false;
        }

        const Rekord koniec = {0xFFFFFFFF, 0, 0};
        return wyslijPaczkeHistorii(
            reinterpret_cast<const uint8_t*>(&koniec), sizeof(koniec), uchwyt);
    }();

    skonsumujKomende(odSeq, uchwyt);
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
