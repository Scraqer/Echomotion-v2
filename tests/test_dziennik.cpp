#include <cassert>
#include <cstdint>
#include <vector>

#include "../firmware/kolo/Dziennik.h"

static std::vector<Rekord> utworzHistorie(uint32_t pierwszy, uint32_t liczba) {
    std::vector<Rekord> historia;
    for (uint32_t i = 0; i < liczba; ++i) {
        historia.push_back({pierwszy + i, 1700000000 + i * 900, 1});
    }
    return historia;
}

int main() {
    Dziennik dziennik;
    assert(dziennik.przydzielNastepnySeq() == 1);
    assert(dziennik.przydzielNastepnySeq() == 2);
    assert(dziennik.przydzielNastepnySeq() == 3);
    assert(dziennik.pobierzOstatniSeq() == 3);

    const std::vector<Rekord> historia = utworzHistorie(10, 5);
    std::vector<Rekord> wybrane = Dziennik::wybierzOdSeq(historia, 12);
    assert(wybrane.size() == 3 && wybrane.front().seq == 12);
    wybrane = Dziennik::wybierzOdSeq(historia, 14);
    assert(wybrane.size() == 1 && wybrane.front().seq == 14);
    assert(Dziennik::wybierzOdSeq(historia, 15).empty());
    wybrane = Dziennik::wybierzOdSeq(historia, 1);
    assert(wybrane.size() == 5 && wybrane.front().seq == 10);
    wybrane = Dziennik::wybierzOdSeq(historia, 0);
    assert(wybrane.size() == 5 && wybrane.front().seq == 10);

    uint32_t ostatniSeq = 15;
    const std::vector<Rekord> poKompakcji =
        Dziennik::wykonajKompakcje(historia, ostatniSeq);
    assert(poKompakcji.size() == 3);
    assert(poKompakcji[0].seq == 12);
    assert(poKompakcji[1].seq == 13);
    assert(poKompakcji[2].seq == 14);
    assert(ostatniSeq == 15);

    const std::vector<Rekord> pusta;
    const std::vector<Rekord> poPustejKompakcji =
        Dziennik::wykonajKompakcje(pusta, ostatniSeq);
    assert(poPustejKompakcji.empty());
    assert(ostatniSeq == 15);
    Dziennik poPonownymStarcie(ostatniSeq);
    assert(poPonownymStarcie.przydzielNastepnySeq() == 16);

    Dziennik przyKresie(Dziennik::OSTATNI_SEQ - 1);
    assert(przyKresie.przydzielNastepnySeq() == Dziennik::OSTATNI_SEQ);
    assert(przyKresie.przydzielNastepnySeq() == Dziennik::BRAK_SEQ);
    assert(przyKresie.pobierzOstatniSeq() == Dziennik::OSTATNI_SEQ);
}
