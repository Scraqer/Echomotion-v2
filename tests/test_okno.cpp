#include <cassert>
#include <cstdint>
#include <limits>
#include <vector>

#include "../firmware/kolo/OknoObrotow.h"
#include "../firmware/kolo/config.h"

int main() {
    const uint32_t czas = MIN_PRAWIDLOWY_EPOCH + 100;
    const uint32_t poczatekOkna = (czas / OKNO_SEKUNDY) * OKNO_SEKUNDY;
    std::vector<Rekord> zamkniete;

    OknoObrotow bezCzasu;
    bezCzasu.ustawCalkowityLicznik(7);
    assert(bezCzasu.pobierzCalkowityLicznik() == 7);
    bezCzasu.dodajObrot();
    bezCzasu.dodajObrot();
    bezCzasu.dodajObrot();
    assert(bezCzasu.pobierzCalkowityLicznik() == 10);
    assert(bezCzasu.pobierzObrotyBezCzasu() == 3);
    bezCzasu.ustawCzas(czas, zamkniete);
    assert(bezCzasu.czyCzasZsynchronizowany());
    assert(bezCzasu.pobierzBiezaceObroty() == 3);
    assert(bezCzasu.pobierzObrotyBezCzasu() == 0);
    assert(zamkniete.empty());

    OknoObrotow bezObrotow;
    bezObrotow.ustawCzas(czas, zamkniete);
    zamkniete = bezObrotow.sprawdzIZamknijOkno(poczatekOkna + OKNO_SEKUNDY);
    assert(zamkniete.empty());
    assert(bezObrotow.pobierzBiezaceOknoEpoch() == poczatekOkna + OKNO_SEKUNDY);

    OknoObrotow granica;
    granica.ustawCzas(czas, zamkniete);
    granica.dodajObrot();
    granica.dodajObrot();
    zamkniete = granica.sprawdzIZamknijOkno(poczatekOkna + OKNO_SEKUNDY);
    assert(zamkniete.size() == 1);
    assert(zamkniete[0].epoch == poczatekOkna);
    assert(zamkniete[0].liczba == 2);
    granica.dodajObrot();
    zamkniete = granica.sprawdzIZamknijOkno(poczatekOkna + OKNO_SEKUNDY);
    assert(zamkniete.empty());
    assert(granica.pobierzBiezaceObroty() == 1);

    OknoObrotow duzeOkno;
    duzeOkno.ustawCzas(czas, zamkniete);
    for (uint32_t i = 0; i <= std::numeric_limits<uint16_t>::max(); ++i) {
        duzeOkno.dodajObrot();
    }
    zamkniete = duzeOkno.sprawdzIZamknijOkno(poczatekOkna + OKNO_SEKUNDY);
    assert(zamkniete.size() == 2);
    assert(zamkniete[0].liczba == std::numeric_limits<uint16_t>::max());
    assert(zamkniete[1].liczba == 1);
    assert(zamkniete[0].epoch == zamkniete[1].epoch);

    OknoObrotow retry;
    retry.ustawCzas(czas, zamkniete);
    retry.dodajObrot();
    retry.dodajObrot();
    retry.dodajObrot();
    OknoObrotow kandydatRetry = retry;
    const uint32_t nastepneOkno = poczatekOkna + OKNO_SEKUNDY;
    zamkniete = kandydatRetry.sprawdzIZamknijOkno(nastepneOkno);
    assert(zamkniete.size() == 1);
    assert(zamkniete[0].liczba == 3);
    assert(retry.zatwierdzZamknieteObroty(poczatekOkna, 2));
    assert(retry.pobierzBiezaceObroty() == 1);

    kandydatRetry = retry;
    zamkniete = kandydatRetry.sprawdzIZamknijOkno(nastepneOkno);
    assert(zamkniete.size() == 1);
    assert(zamkniete[0].liczba == 1);
    assert(zamkniete[0].epoch == poczatekOkna);
    assert(retry.zatwierdzZamknieteObroty(poczatekOkna, 1));
    assert(retry.pobierzBiezaceObroty() == 0);
}
