#pragma once

#include <cstdint>

#pragma pack(push, 1)
struct Rekord {
    uint32_t seq;
    uint32_t epoch;
    uint16_t liczba;
};

struct InfoData {
    uint8_t wersja;
    uint32_t id;
    uint32_t ostatniSeq;
    uint32_t licznikObrotow;
    uint8_t bateriaProc;
    uint32_t epochTeraz;
};

struct AdvPayload {
    uint8_t wersja;
    uint32_t id;
    uint32_t ostatniSeq;
    uint32_t licznikObrotow;
    uint8_t bateriaProc;
};
#pragma pack(pop)

static_assert(sizeof(Rekord) == 10, "Rekord BLE must be exactly 10 bytes");
static_assert(sizeof(InfoData) == 18, "INFO must be exactly 18 bytes");
static_assert(sizeof(AdvPayload) == 14, "Manufacturer payload must be 14 bytes");
