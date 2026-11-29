#ifndef KOLO_OPERACJE_H
#define KOLO_OPERACJE_H

#include <cstdint>
#include <vector>
#include "BleSerwis.h"
#include "Debounce.h"
#include "Dziennik.h"
#include "Historia.h"
#include "OknoObrotow.h"
#include "Zasilanie.h"

extern OknoObrotow okno;
extern Debounce debounce;
extern Historia historia;
extern Dziennik dziennik;
extern Zasilanie zasilanie;
extern uint32_t idUrzadzenia;
extern uint32_t aktualnySeqCache;
extern uint32_t poczatekAktywnosciMs;
extern bool historiaGotowa;

extern uint32_t rtc_biezaceOknoEpoch;
extern uint32_t rtc_biezaceObroty;
extern uint32_t rtc_obrotyBezCzasu;
extern uint32_t rtc_calkowityLicznik;
extern bool rtc_czasZsynchronizowany;
extern uint32_t rtc_znacznikStanu;
extern uint32_t rtc_znacznikStanuOdwrotny;

bool czyStanRTCZaufany();
void inicjalizujLicznikNVS(bool stanRTCZaufany);
bool ustawCzasBezpiecznie(uint32_t epoch);
void aktualizujDaneBle();
bool zapiszZamknieteRekordy(std::vector<Rekord>& zamkniete);
void flushZamknieteOkna(bool aktualizujBle = true);
void zapiszStanDoRTC();

#endif
