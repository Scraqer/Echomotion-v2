#include "OknoObrotow.h"
#include "config.h"
#include <limits>

OknoObrotow::OknoObrotow()
    : biezaceOknoEpoch(0),
      biezaceObroty(0),
      obrotyBezCzasu(0),
      calkowityLicznik(0),
      czasZsynchronizowany(false) {}

void OknoObrotow::dodajObrot() {
    if (calkowityLicznik < std::numeric_limits<uint32_t>::max()) {
        ++calkowityLicznik;
    }
    if (!czasZsynchronizowany) {
        if (obrotyBezCzasu < std::numeric_limits<uint32_t>::max()) {
            ++obrotyBezCzasu;
        }
    } else if (biezaceObroty < std::numeric_limits<uint32_t>::max()) {
        ++biezaceObroty;
    }
}

void OknoObrotow::dodajZamknieteOkno(std::vector<Rekord>& wyjscie) {
    while (biezaceObroty > 0) {
        const uint16_t liczba = static_cast<uint16_t>(
            biezaceObroty > std::numeric_limits<uint16_t>::max()
                ? std::numeric_limits<uint16_t>::max()
                : biezaceObroty);
        wyjscie.push_back({0, biezaceOknoEpoch, liczba});
        biezaceObroty -= liczba;
    }
}

void OknoObrotow::ustawCzas(uint32_t terazEpoch, std::vector<Rekord>& wyjscieZamknieteOkna) {
    if (terazEpoch < MIN_PRAWIDLOWY_EPOCH) return;

    uint32_t wyznaczoneOkno = (terazEpoch / OKNO_SEKUNDY) * OKNO_SEKUNDY;

    if (!czasZsynchronizowany) {
        czasZsynchronizowany = true;
        biezaceOknoEpoch = wyznaczoneOkno;
        biezaceObroty = obrotyBezCzasu;
        obrotyBezCzasu = 0;
    } else if (wyznaczoneOkno > biezaceOknoEpoch) {
        dodajZamknieteOkno(wyjscieZamknieteOkna);
        biezaceOknoEpoch = wyznaczoneOkno;
    }
}

std::vector<Rekord> OknoObrotow::sprawdzIZamknijOkno(uint32_t terazEpoch) {
    std::vector<Rekord> zamkniete;
    if (!czasZsynchronizowany || terazEpoch < MIN_PRAWIDLOWY_EPOCH) {
        return zamkniete;
    }

    uint32_t doceloweOkno = (terazEpoch / OKNO_SEKUNDY) * OKNO_SEKUNDY;
    while (doceloweOkno > biezaceOknoEpoch) {
        dodajZamknieteOkno(zamkniete);
        biezaceOknoEpoch += OKNO_SEKUNDY;
    }
    return zamkniete;
}

bool OknoObrotow::zatwierdzZamknieteObroty(uint32_t epoch, uint32_t liczba) {
    if (!czasZsynchronizowany || epoch != biezaceOknoEpoch ||
        liczba > biezaceObroty) {
        return false;
    }
    biezaceObroty -= liczba;
    return true;
}

void OknoObrotow::odtworzStan(uint32_t epoch, uint32_t biezace, uint32_t bezCzasu,
                              uint32_t calk, bool sync) {
    biezaceOknoEpoch = epoch;
    biezaceObroty = biezace;
    obrotyBezCzasu = bezCzasu;
    calkowityLicznik = calk;
    czasZsynchronizowany = sync;
}