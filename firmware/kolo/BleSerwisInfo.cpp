#include "BleSerwis.h"
#include "config.h"
#include <string>

bool BleSerwis::aktualizujInfo(const InfoData& info) {
    if (!pCharInfo) return false;
    pCharInfo->setValue(reinterpret_cast<const uint8_t*>(&info), sizeof(info));
    return true;
}

bool BleSerwis::aktualizujReklame(const AdvPayload& payload) {
    if (reklamaZainicjalizowana &&
        millis() - ostatniaAktualizacjaReklamyMs < 1000) {
        return true;
    }

    NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
    if (!advertising) return false;
    const bool uruchomReklame = !czyPolaczony;

    NimBLEAdvertisementData primary;
    if (!primary.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP)) return false;
    std::string manufacturerData;
    const uint8_t companyIdLE[] = {
        static_cast<uint8_t>(COMPANY_ID & 0xFF),
        static_cast<uint8_t>(COMPANY_ID >> 8)
    };
    manufacturerData.append(reinterpret_cast<const char*>(companyIdLE), sizeof(companyIdLE));
    manufacturerData.append(reinterpret_cast<const char*>(&payload), sizeof(payload));
    if (!primary.setManufacturerData(manufacturerData)) return false;

    NimBLEAdvertisementData scanResponse;
    if (!scanResponse.setName(NAZWA_URZADZENIA)) return false;
    if (uruchomReklame && !czyPolaczony) advertising->stop();
    if (!advertising->setAdvertisementData(primary) ||
        !advertising->setScanResponseData(scanResponse)) {
        return false;
    }
    if (uruchomReklame && !czyPolaczony && !advertising->start()) return false;
    ostatniaAktualizacjaReklamyMs = millis();
    reklamaZainicjalizowana = true;
    return true;
}
