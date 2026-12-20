#include "BleSerwis.h"
#include "config.h"
#include <cstring>
#include <string>
#include <freertos/FreeRTOS.h>

namespace {
portMUX_TYPE bleStanMux = portMUX_INITIALIZER_UNLOCKED;

uint32_t odczytajUint32LE(const std::string& dane, size_t offset = 0) {
    return static_cast<uint32_t>(static_cast<uint8_t>(dane[offset])) |
           (static_cast<uint32_t>(static_cast<uint8_t>(dane[offset + 1])) << 8) |
           (static_cast<uint32_t>(static_cast<uint8_t>(dane[offset + 2])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(dane[offset + 3])) << 24);
}
}

BleSerwis bleSerwis;

class SerwerCallbacki : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo& connInfo) override {
        bleSerwis.zglosPolaczenie(connInfo.getConnHandle());
    }

    void onDisconnect(NimBLEServer* server, NimBLEConnInfo& connInfo, int) override {
        const uint8_t pozostalePolaczenia = server->getConnectedCount();
        bleSerwis.zglosRozlaczenie(connInfo.getConnHandle(), pozostalePolaczenia);
        if (pozostalePolaczenia == 0) {
            NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
            if (!advertising || !advertising->start()) {
                Serial.println("Blad: nie mozna wznowic reklamy BLE po rozlaczeniu.");
            }
        }
    }
};

class InfoCallbacki : public NimBLECharacteristicCallbacks {
    void onRead(NimBLECharacteristic*, NimBLEConnInfo&) override {
        bleSerwis.ostatniaAktywnoscMs = millis();
    }
};

class CzasCallbacki : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo&) override {
        const std::string dane = characteristic->getValue();
        bleSerwis.ostatniaAktywnoscMs = millis();
        if (dane.size() != sizeof(uint32_t)) return;

        const uint32_t epoch = odczytajUint32LE(dane);
        if (epoch >= MIN_PRAWIDLOWY_EPOCH) {
            portENTER_CRITICAL(&bleStanMux);
            bleSerwis.nowyCzasEpoch = epoch;
            bleSerwis.flagNowyCzas = true;
            portEXIT_CRITICAL(&bleStanMux);
        }
    }
};

class KomendaCallbacki : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& connInfo) override {
        const std::string dane = characteristic->getValue();
        bleSerwis.ostatniaAktywnoscMs = millis();
        const bool stronicowana = dane.size() == 12;
        if (dane.size() != sizeof(uint32_t) && !stronicowana) return;
        if (stronicowana &&
            odczytajUint32LE(dane) != BLE_KOMENDA_STRONY_MAGIC) return;

        portENTER_CRITICAL(&bleStanMux);
        bleSerwis.komendaOdSeq = odczytajUint32LE(dane, stronicowana ? 4 : 0);
        bleSerwis.komendaDoSeq =
            stronicowana ? odczytajUint32LE(dane, 8) : UINT32_MAX - 1;
        bleSerwis.komendaUchwyt = connInfo.getConnHandle();
        bleSerwis.komendaStronicowana = stronicowana;
        bleSerwis.flagNowaKomenda = true;
        portEXIT_CRITICAL(&bleStanMux);
    }
};

class HistCallbacki : public NimBLECharacteristicCallbacks {
    void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& connInfo,
                     uint16_t subValue) override {
        bleSerwis.ostatniaAktywnoscMs = millis();
        bleSerwis.zglosSubskrypcje(connInfo.getConnHandle(), (subValue & 0x0001) != 0);
    }
};

BleSerwis::BleSerwis()
    : pServer(nullptr), pCharInfo(nullptr), pCharCzas(nullptr),
      pCharKomenda(nullptr), pCharHist(nullptr), polaczonyHandle(0),
      subskrybowaneUchwyty{}, ostatniaAktualizacjaReklamyMs(0),
      reklamaZainicjalizowana(false), flagNowyCzas(false), nowyCzasEpoch(0),
      flagNowaKomenda(false), komendaOdSeq(0), komendaDoSeq(0),
      komendaUchwyt(0), komendaStronicowana(false),
      czyPolaczony(false), czyHistSubskrybowana(false), ostatniaAktywnoscMs(0) {
    subskrybowaneUchwyty.fill(BLE_HS_CONN_HANDLE_NONE);
}

bool BleSerwis::inicjalizuj() {
    NimBLEDevice::init(NAZWA_URZADZENIA);
    NimBLEDevice::setMTU(247);
    pServer = NimBLEDevice::createServer();
    if (!pServer) return false;
    pServer->setCallbacks(new SerwerCallbacki());

    NimBLEService* service = pServer->createService(SERVICE_UUID);
    if (!service) return false;
    pCharInfo = service->createCharacteristic(CHAR_INFO_UUID, NIMBLE_PROPERTY::READ);
    pCharCzas = service->createCharacteristic(CHAR_CZAS_UUID, NIMBLE_PROPERTY::WRITE);
    pCharKomenda = service->createCharacteristic(CHAR_KOMENDA_UUID, NIMBLE_PROPERTY::WRITE);
    pCharHist = service->createCharacteristic(CHAR_HIST_UUID, NIMBLE_PROPERTY::NOTIFY);
    if (!pCharInfo || !pCharCzas || !pCharKomenda || !pCharHist) return false;

    pCharInfo->setCallbacks(new InfoCallbacki());
    pCharCzas->setCallbacks(new CzasCallbacki());
    pCharKomenda->setCallbacks(new KomendaCallbacki());
    pCharHist->setCallbacks(new HistCallbacki());
    NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
    if (!advertising) return false;
    advertising->setAdvertisingInterval(BLE_INTERWAL_REKLAMY);
    return service->start();
}

bool BleSerwis::rozlaczBezczynnegoKlienta() {
    if (!pServer) return false;
    uint16_t uchwyt;
    portENTER_CRITICAL(&bleStanMux);
    const bool polaczony = czyPolaczony;
    uchwyt = polaczonyHandle;
    portEXIT_CRITICAL(&bleStanMux);
    return polaczony && pServer->disconnect(uchwyt);
}

void BleSerwis::zglosPolaczenie(uint16_t uchwyt) {
    portENTER_CRITICAL(&bleStanMux);
    polaczonyHandle = uchwyt;
    czyPolaczony = true;
    ostatniaAktywnoscMs = millis();
    portEXIT_CRITICAL(&bleStanMux);
}

void BleSerwis::zglosRozlaczenie(uint16_t uchwyt, uint8_t pozostalePolaczenia) {
    portENTER_CRITICAL(&bleStanMux);
    for (size_t i = 0; i < subskrybowaneUchwyty.size(); ++i) {
        if (subskrybowaneUchwyty[i] == uchwyt) {
            subskrybowaneUchwyty[i] = BLE_HS_CONN_HANDLE_NONE;
        }
    }
    if (flagNowaKomenda && komendaUchwyt == uchwyt) {
        flagNowaKomenda = false;
        komendaStronicowana = false;
    }
    czyHistSubskrybowana = false;
    for (uint16_t subskrybowany : subskrybowaneUchwyty) {
        czyHistSubskrybowana |= subskrybowany != BLE_HS_CONN_HANDLE_NONE;
    }
    czyPolaczony = pozostalePolaczenia > 0;
    if (!czyPolaczony) polaczonyHandle = 0;
    portEXIT_CRITICAL(&bleStanMux);
}

void BleSerwis::zglosSubskrypcje(uint16_t uchwyt, bool aktywna) {
    portENTER_CRITICAL(&bleStanMux);
    size_t wolnySlot = subskrybowaneUchwyty.size();
    for (size_t i = 0; i < subskrybowaneUchwyty.size(); ++i) {
        if (subskrybowaneUchwyty[i] == uchwyt) {
            if (!aktywna) subskrybowaneUchwyty[i] = BLE_HS_CONN_HANDLE_NONE;
            wolnySlot = i;
            break;
        }
        if (subskrybowaneUchwyty[i] == BLE_HS_CONN_HANDLE_NONE &&
            wolnySlot == subskrybowaneUchwyty.size()) {
            wolnySlot = i;
        }
    }
    if (aktywna && wolnySlot < subskrybowaneUchwyty.size()) {
        subskrybowaneUchwyty[wolnySlot] = uchwyt;
    }
    czyHistSubskrybowana = false;
    for (uint16_t subskrybowany : subskrybowaneUchwyty) {
        czyHistSubskrybowana |= subskrybowany != BLE_HS_CONN_HANDLE_NONE;
    }
    portEXIT_CRITICAL(&bleStanMux);
}

bool BleSerwis::pobierzNowyCzas(uint32_t& epoch) {
    portENTER_CRITICAL(&bleStanMux);
    const bool nowy = flagNowyCzas;
    if (nowy) {
        epoch = nowyCzasEpoch;
        flagNowyCzas = false;
    }
    portEXIT_CRITICAL(&bleStanMux);
    return nowy;
}

bool BleSerwis::pobierzKomende(uint32_t& odSeq, uint32_t& doSeq,
                               uint16_t& uchwyt, bool& stronicowana) {
    portENTER_CRITICAL(&bleStanMux);
    const bool nowa = flagNowaKomenda;
    if (nowa) {
        odSeq = komendaOdSeq;
        doSeq = komendaDoSeq;
        uchwyt = komendaUchwyt;
        stronicowana = komendaStronicowana;
    }
    portEXIT_CRITICAL(&bleStanMux);
    return nowa;
}

bool BleSerwis::skonsumujKomende(uint32_t odSeq, uint32_t doSeq,
                                 uint16_t uchwyt, bool stronicowana) {
    portENTER_CRITICAL(&bleStanMux);
    const bool aktualna = flagNowaKomenda &&
                          komendaOdSeq == odSeq && komendaDoSeq == doSeq &&
                          komendaUchwyt == uchwyt &&
                          komendaStronicowana == stronicowana;
    if (aktualna) flagNowaKomenda = false;
    portEXIT_CRITICAL(&bleStanMux);
    return aktualna;
}

bool BleSerwis::subskrybujeHistorie(uint16_t uchwyt) {
    portENTER_CRITICAL(&bleStanMux);
    bool aktywna = false;
    for (uint16_t subskrybowany : subskrybowaneUchwyty) {
        aktywna |= subskrybowany == uchwyt;
    }
    portEXIT_CRITICAL(&bleStanMux);
    return aktywna;
}
