#ifndef DZIENNIK_H
#define DZIENNIK_H

#include <cstdint>
#include <vector>
#include "rekord.h"

class Dziennik {
private:
    uint32_t ostatniSeq;

public:
    static constexpr uint32_t BRAK_SEQ = 0;
    static constexpr uint32_t OSTATNI_SEQ = 0xFFFFFFFE;

    explicit Dziennik(uint32_t poczatkowySeq = 0);

    // Zwraca BRAK_SEQ, gdy wyczerpał się zakres przed znacznikiem końca transferu.
    uint32_t przydzielNastepnySeq();
    uint32_t pobierzOstatniSeq() const { return ostatniSeq; }
    void ustawOstatniSeq(uint32_t seq) { ostatniSeq = seq; }

    static std::vector<Rekord> wybierzOdSeq(
        const std::vector<Rekord>& historia, 
        uint32_t odSeq
    );

    static std::vector<Rekord> wykonajKompakcje(
        const std::vector<Rekord>& historia, 
        uint32_t& outOstatniSeq
    );
};

#endif // DZIENNIK_H