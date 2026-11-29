#include "Historia.h"
#include "Dziennik.h"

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
    std::vector<Rekord> calosc;
    if (!wczytajWszystkie(calosc)) return false;
    if (calosc.empty()) {
        outOstatniSeq = ostatniSeqNVS;
        return pref.putUInt("ostSeq", outOstatniSeq) == sizeof(outOstatniSeq);
    }

    const std::vector<Rekord> zachowane =
        Dziennik::wykonajKompakcje(calosc, outOstatniSeq);
    File tmp = LittleFS.open(sciezkaTmp, "w");
    if (!tmp) return false;
    bool zapisPoprawny = true;
    for (size_t i = 0; i < zachowane.size(); ++i) {
        if (tmp.write(reinterpret_cast<const uint8_t*>(&zachowane[i]),
                      sizeof(Rekord)) != sizeof(Rekord)) {
            zapisPoprawny = false;
            break;
        }
        if (i % 50 == 0) yield();
    }
    const size_t rozmiarTmp = tmp.size();
    tmp.close();
    if (!zapisPoprawny ||
        rozmiarTmp != zachowane.size() * sizeof(Rekord) ||
        !zamienZPlikuTymczasowego()) {
        LittleFS.remove(sciezkaTmp);
        return false;
    }
    if (pref.putUInt("ostSeq", outOstatniSeq) != sizeof(outOstatniSeq)) {
        return false;
    }
    ostatniSeqNVS = outOstatniSeq;
    return true;
}
