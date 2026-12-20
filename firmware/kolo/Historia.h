#ifndef HISTORIA_H
#define HISTORIA_H

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include "rekord.h"

class Historia {
private:
    static constexpr const char* sciezkaPliku = "/historia.bin";
    static constexpr const char* sciezkaTmp = "/historia.tmp";
    static constexpr const char* sciezkaBackup = "/historia.bak";
    Preferences pref;
    uint32_t ostatniSeqNVS;

    bool odzyskajPlik();
    bool naprawUcietyPlik();
    bool sprawdzSekwencje();
    bool kwarantannujUszkodzonaHistorie();
    bool zamienZPlikuTymczasowego();

public:
    Historia();
    bool begin();
    bool dopiszRekord(const Rekord& rec);
    bool czytajStroneOdSeq(uint32_t odSeq, uint32_t doSeq,
                           Rekord* rekordy, size_t pojemnosc,
                           size_t& liczba, uint32_t& najstarszySeq);
    bool wykonajKompakcje(uint32_t& outOstatniSeq);
    bool pobierzInicjalnySeq(uint32_t& seq);
    bool usunWszystko();
    size_t pobierzRozmiarPliku();
    bool pobierzRozmiarPliku(size_t& rozmiar);
};

#endif // HISTORIA_H