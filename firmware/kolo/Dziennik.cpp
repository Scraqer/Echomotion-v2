#include "Dziennik.h"

Dziennik::Dziennik(uint32_t poczatkowySeq) : ostatniSeq(poczatkowySeq) {}

uint32_t Dziennik::przydzielNastepnySeq() {
    if (ostatniSeq >= OSTATNI_SEQ) {
        return BRAK_SEQ;
    }
    return ++ostatniSeq;
}

std::vector<Rekord> Dziennik::wybierzOdSeq(
    const std::vector<Rekord>& historia, 
    uint32_t odSeq
) {
    std::vector<Rekord> wynik;
    if (historia.empty()) return wynik;

    uint32_t najstarszySeq = historia.front().seq;
    uint32_t startSeq = (odSeq == 0 || odSeq < najstarszySeq) ? najstarszySeq : odSeq;

    for (const auto& rec : historia) {
        if (rec.seq >= startSeq) {
            wynik.push_back(rec);
        }
    }
    return wynik;
}

std::vector<Rekord> Dziennik::wykonajKompakcje(
    const std::vector<Rekord>& historia, 
    uint32_t& outOstatniSeq
) {
    std::vector<Rekord> poKompakcji;
    if (historia.empty()) {
        return poKompakcji;
    }

    size_t doUsuniecia = historia.size() / 2;
    poKompakcji.assign(historia.begin() + doUsuniecia, historia.end());

    if (historia.back().seq > outOstatniSeq) {
        outOstatniSeq = historia.back().seq;
    }
    return poKompakcji;
}