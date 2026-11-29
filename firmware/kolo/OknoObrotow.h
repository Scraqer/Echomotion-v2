#ifndef OKNO_OBROTOW_H
#define OKNO_OBROTOW_H

#include <cstdint>
#include <vector>
#include "rekord.h"

class OknoObrotow {
private:
    uint32_t biezaceOknoEpoch;
    uint32_t biezaceObroty;
    uint32_t obrotyBezCzasu;
    uint32_t calkowityLicznik;
    bool czasZsynchronizowany;

    void dodajZamknieteOkno(std::vector<Rekord>& wyjscie);

public:
    OknoObrotow();
    void odtworzStan(uint32_t epoch, uint32_t biezace, uint32_t bezCzasu, uint32_t calk, bool sync);

    void dodajObrot();
    void ustawCzas(uint32_t terazEpoch, std::vector<Rekord>& wyjscieZamknieteOkna);
    std::vector<Rekord> sprawdzIZamknijOkno(uint32_t terazEpoch);
    bool zatwierdzZamknieteObroty(uint32_t epoch, uint32_t liczba);

    uint32_t pobierzCalkowityLicznik() const { return calkowityLicznik; }
    void ustawCalkowityLicznik(uint32_t licznik) { calkowityLicznik = licznik; }
    uint32_t pobierzBiezaceObroty() const { return biezaceObroty; }
    uint32_t pobierzObrotyBezCzasu() const { return obrotyBezCzasu; }
    bool czyCzasZsynchronizowany() const { return czasZsynchronizowany; }
    uint32_t pobierzBiezaceOknoEpoch() const { return biezaceOknoEpoch; }
};


#endif