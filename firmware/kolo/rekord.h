#ifndef REKORD_H
#define REKORD_H

#include <cstdint>

#pragma pack(push, 1)

// Rekord historii (dokładnie 10 bajtów)
struct Rekord {
    uint32_t seq;
    uint32_t epoch;
    uint16_t liczba;
};

// Struktura charakterystyki INFO (18 bajtów)
struct InfoData {
    uint8_t wersja;
    uint32_t id;
    uint32_t ostatniSeq;
    uint32_t licznikObrotow;
    uint8_t bateriaProc;
    uint32_t epochTeraz;
};

// Dane producenta w reklamie BLE (14 bajtów bez Company ID)
struct AdvPayload {
    uint8_t wersja;
    uint32_t id;
    uint32_t ostatniSeq;
    uint32_t licznikObrotow;
    uint8_t bateriaProc;
};

#pragma pack(pop)

static_assert(sizeof(Rekord) == 10, "Rozmiar struktury Rekord musi wynosic 10 bajtow");
static_assert(sizeof(InfoData) == 18, "Rozmiar struktury InfoData musi wynosic 18 bajtow");
static_assert(sizeof(AdvPayload) == 14, "Rozmiar struktury AdvPayload musi wynosic 14 bajtow");

#endif // REKORD_H