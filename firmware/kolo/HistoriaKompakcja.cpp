#include "Historia.h"
#include "config.h"
#include <esp_heap_caps.h>

bool Historia::sprawdzSekwencje() {
    if (!LittleFS.exists(sciezkaPliku)) return true;
    File f = LittleFS.open(sciezkaPliku, "r");
    if (!f) return false;

    const size_t rozmiar = f.size();
    const size_t liczbaRekordow = rozmiar / sizeof(Rekord);
    uint32_t poprzedniSeq = 0;
    Rekord rec;
    for (size_t i = 0; i < liczbaRekordow; ++i) {
        if (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) != sizeof(rec) ||
            rec.seq == 0 || rec.seq == 0xFFFFFFFF ||
            (i > 0 && rec.seq != poprzedniSeq + 1)) {
            f.close();
            return false;
        }
        poprzedniSeq = rec.seq;
    }
    f.close();
    return static_cast<uint64_t>(poprzedniSeq) <=
           static_cast<uint64_t>(ostatniSeqNVS) + liczbaRekordow;
}

bool Historia::zamienZPlikuTymczasowego() {
    if (LittleFS.exists(sciezkaBackup) && !LittleFS.remove(sciezkaBackup)) {
        return false;
    }
    if (LittleFS.exists(sciezkaPliku) &&
        !LittleFS.rename(sciezkaPliku, sciezkaBackup)) {
        return false;
    }
    if (!LittleFS.rename(sciezkaTmp, sciezkaPliku)) {
        if (LittleFS.exists(sciezkaBackup)) {
            LittleFS.rename(sciezkaBackup, sciezkaPliku);
        }
        return false;
    }
    if (LittleFS.exists(sciezkaBackup) && !LittleFS.remove(sciezkaBackup)) {
        return false;
    }
    return true;
}

bool Historia::naprawUcietyPlik() {
    if (!LittleFS.exists(sciezkaPliku)) return true;
    File f = LittleFS.open(sciezkaPliku, "r");
    if (!f) return false;

    const size_t rozmiar = f.size();
    const size_t poprawneBajty = rozmiar - (rozmiar % sizeof(Rekord));
    if (poprawneBajty == rozmiar) {
        f.close();
        return true;
    }
    File tmp = LittleFS.open(sciezkaTmp, "w");
    if (!tmp) {
        f.close();
        return false;
    }

    uint8_t bufor[64];
    size_t pozostalo = poprawneBajty;
    bool zapisPoprawny = true;
    while (pozostalo > 0) {
        const size_t chunk = pozostalo < sizeof(bufor) ? pozostalo : sizeof(bufor);
        const size_t przeczytano = f.read(bufor, chunk);
        if (przeczytano != chunk || tmp.write(bufor, chunk) != chunk) {
            zapisPoprawny = false;
            break;
        }
        pozostalo -= chunk;
        yield();
    }
    f.close();
    const size_t rozmiarTmp = tmp.size();
    tmp.close();
    if (!zapisPoprawny || rozmiarTmp != poprawneBajty) {
        LittleFS.remove(sciezkaTmp);
        return false;
    }
    return zamienZPlikuTymczasowego();
}

bool Historia::wykonajKompakcje(uint32_t& outOstatniSeq) {
    const uint32_t wolnyHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    const uint32_t najwiekszyBlok =
        heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    if (wolnyHeap < MIN_WOLNY_HEAP_HISTORII ||
        najwiekszyBlok < MIN_WOLNY_HEAP_HISTORII) {
        Serial.printf("Blad: za malo wolnego heap do kompakcji (%lu B, blok %lu B).\n",
                      static_cast<unsigned long>(wolnyHeap),
                      static_cast<unsigned long>(najwiekszyBlok));
        return false;
    }

    size_t rozmiar;
    if (!pobierzRozmiarPliku(rozmiar) ||
        rozmiar % sizeof(Rekord) != 0) return false;
    const size_t liczbaRekordow = rozmiar / sizeof(Rekord);
    if (liczbaRekordow == 0) {
        outOstatniSeq = ostatniSeqNVS;
        return pref.putUInt("ostSeq", outOstatniSeq) == sizeof(outOstatniSeq);
    }

    File zrodlo = LittleFS.open(sciezkaPliku, "r");
    if (!zrodlo) return false;
    const size_t pominRekordow = liczbaRekordow / 2;
    if (!zrodlo.seek(pominRekordow * sizeof(Rekord))) {
        zrodlo.close();
        return false;
    }

    File tmp = LittleFS.open(sciezkaTmp, "w");
    if (!tmp) {
        zrodlo.close();
        return false;
    }

    Rekord bufor[32];
    size_t pozostalo = liczbaRekordow - pominRekordow;
    uint32_t poprzedniSeq = 0;
    bool zapisPoprawny = true;
    outOstatniSeq = 0;
    while (pozostalo > 0) {
        const size_t wBuforze =
            pozostalo < 32 ? pozostalo : 32;
        const size_t bajty = wBuforze * sizeof(Rekord);
        if (zrodlo.read(reinterpret_cast<uint8_t*>(bufor), bajty) != bajty) {
            zapisPoprawny = false;
            break;
        }
        for (size_t i = 0; i < wBuforze; ++i) {
            if (bufor[i].seq == 0 || bufor[i].seq == 0xFFFFFFFF ||
                (poprzedniSeq != 0 && bufor[i].seq != poprzedniSeq + 1)) {
                zapisPoprawny = false;
                break;
            }
            poprzedniSeq = bufor[i].seq;
        }
        if (!zapisPoprawny ||
            tmp.write(reinterpret_cast<const uint8_t*>(bufor), bajty) != bajty) {
            zapisPoprawny = false;
            break;
        }
        outOstatniSeq = bufor[wBuforze - 1].seq;
        pozostalo -= wBuforze;
        yield();
    }
    zrodlo.close();
    const size_t rozmiarTmp = tmp.size();
    tmp.close();
    if (!zapisPoprawny ||
        rozmiarTmp != (liczbaRekordow - pominRekordow) * sizeof(Rekord)) {
        LittleFS.remove(sciezkaTmp);
        return false;
    }
    if (pref.putUInt("ostSeq", outOstatniSeq) != sizeof(outOstatniSeq)) {
        LittleFS.remove(sciezkaTmp);
        return false;
    }
    if (!zamienZPlikuTymczasowego()) return false;
    ostatniSeqNVS = outOstatniSeq;
    return true;
}
