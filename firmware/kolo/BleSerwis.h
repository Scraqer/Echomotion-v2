#ifndef BLE_SERWIS_H
#define BLE_SERWIS_H

#include <NimBLEDevice.h>
#include <array>
#include <cstdint>
#include "rekord.h"
#include "Historia.h"

class BleSerwis {
private:
    NimBLEServer* pServer;
    NimBLECharacteristic* pCharInfo;
    NimBLECharacteristic* pCharCzas;
    NimBLECharacteristic* pCharKomenda;
    NimBLECharacteristic* pCharHist;

    uint16_t polaczonyHandle;
    std::array<uint16_t, CONFIG_BT_NIMBLE_MAX_CONNECTIONS> subskrybowaneUchwyty;
    uint32_t ostatniaAktualizacjaReklamyMs;
    bool reklamaZainicjalizowana;

public:
    volatile bool flagNowyCzas;
    volatile uint32_t nowyCzasEpoch;
    volatile bool flagNowaKomenda;
    volatile uint32_t komendaOdSeq;
    volatile uint32_t komendaDoSeq;
    volatile uint16_t komendaUchwyt;
    volatile bool komendaStronicowana;
    volatile bool czyPolaczony;
    volatile bool czyHistSubskrybowana;
    volatile uint32_t ostatniaAktywnoscMs;

    BleSerwis();
    bool inicjalizuj();
    bool rozlaczBezczynnegoKlienta();
    void zglosPolaczenie(uint16_t uchwyt);
    void zglosRozlaczenie(uint16_t uchwyt, uint8_t pozostalePolaczenia);
    void zglosSubskrypcje(uint16_t uchwyt, bool aktywna);
    bool pobierzNowyCzas(uint32_t& epoch);
    bool aktualizujReklame(const AdvPayload& payload);
    bool aktualizujInfo(const InfoData& info);
    bool obsluzWysylkeHistorii(Historia& historia);
    bool pobierzKomende(uint32_t& odSeq, uint32_t& doSeq,
                        uint16_t& uchwyt, bool& stronicowana);
    bool skonsumujKomende(uint32_t odSeq, uint32_t doSeq,
                          uint16_t uchwyt, bool stronicowana);
    bool subskrybujeHistorie(uint16_t uchwyt);

private:
    bool wyslijPaczkeHistorii(const uint8_t* dane, size_t rozmiar, uint16_t uchwyt);
    bool wyslijRekordy(const Rekord* rekordy, size_t liczba,
                       uint16_t mtu, uint16_t uchwyt);
    uint16_t pobierzMTU(uint16_t uchwyt);
};

extern BleSerwis bleSerwis;

#endif // BLE_SERWIS_H