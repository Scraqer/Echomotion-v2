#include "Historia.h"
#include "Dziennik.h"
#include "config.h"
#include <cstdio>

Historia::Historia() : ostatniSeqNVS(0) {}

bool Historia::begin() {
    if (!LittleFS.begin(false)) {
        return false;
    }

    if (!odzyskajPlik() || !pref.begin("kolo", false)) {
        return false;
    }
    ostatniSeqNVS = pref.getUInt("ostSeq", 0);

    if (!naprawUcietyPlik()) return false;
    if (!sprawdzSekwencje() && !kwarantannujUszkodzonaHistorie()) {
        return false;
    }
    if (LittleFS.exists(sciezkaTmp) && !LittleFS.remove(sciezkaTmp)) {
        return false;
    }
    return true;
}

bool Historia::kwarantannujUszkodzonaHistorie() {
    char sciezkaKwarantanny[24];
    bool znalezionoSciezke = false;
    for (unsigned int numer = 0; numer < 100; ++numer) {
        if (numer == 0) {
            std::snprintf(sciezkaKwarantanny, sizeof(sciezkaKwarantanny),
                          "/historia.bad");
        } else {
            std::snprintf(sciezkaKwarantanny, sizeof(sciezkaKwarantanny),
                          "/historia.bad.%u", numer);
        }
        if (!LittleFS.exists(sciezkaKwarantanny)) {
            znalezionoSciezke = true;
            break;
        }
    }
    if (!znalezionoSciezke || !LittleFS.exists(sciezkaPliku)) return false;

    File f = LittleFS.open(sciezkaPliku, "r");
    if (!f) return false;
    const size_t liczbaRekordow = f.size() / sizeof(Rekord);
    uint32_t najwyzszySeq = ostatniSeqNVS;
    Rekord rekord;
    for (size_t i = 0; i < liczbaRekordow; ++i) {
        if (f.read(reinterpret_cast<uint8_t*>(&rekord), sizeof(rekord)) !=
            sizeof(rekord)) {
            f.close();
            return false;
        }
        if (rekord.seq == 0xFFFFFFFF) {
            najwyzszySeq = Dziennik::OSTATNI_SEQ;
        } else if (rekord.seq > najwyzszySeq) {
            najwyzszySeq = rekord.seq;
        }
    }
    f.close();

    if (pref.putUInt("ostSeq", najwyzszySeq) != sizeof(najwyzszySeq)) {
        return false;
    }
    ostatniSeqNVS = najwyzszySeq;
    if (!LittleFS.rename(sciezkaPliku, sciezkaKwarantanny)) return false;

    Serial.printf("Ostrzezenie: uszkodzona historia przeniesiona do %s; "
                  "kontynuacja od seq %lu.\n",
                  sciezkaKwarantanny,
                  static_cast<unsigned long>(ostatniSeqNVS));
    return true;
}

bool Historia::odzyskajPlik() {
    if (!LittleFS.exists(sciezkaPliku) && LittleFS.exists(sciezkaBackup)) {
        return LittleFS.rename(sciezkaBackup, sciezkaPliku);
    }
    if (LittleFS.exists(sciezkaPliku) && LittleFS.exists(sciezkaBackup)) {
        return LittleFS.remove(sciezkaBackup);
    }
    return true;
}

bool Historia::dopiszRekord(const Rekord& rec) {
    if (!naprawUcietyPlik()) return false;

    uint32_t ostatniSeq;
    if (!pobierzInicjalnySeq(ostatniSeq)) return false;
    if (ostatniSeq >= Dziennik::OSTATNI_SEQ || rec.seq != ostatniSeq + 1) {
        return false;
    }
    size_t rozmiar;
    if (!pobierzRozmiarPliku(rozmiar)) return false;
    if (rozmiar + sizeof(Rekord) >= MAX_ROZMIAR_HISTORII) {
        if (!wykonajKompakcje(ostatniSeq)) return false;
    }

    File f = LittleFS.open(sciezkaPliku, "a");
    if (!f) return false;
    const size_t zapisano = f.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
    f.close();
    if (zapisano != sizeof(rec)) {
        naprawUcietyPlik();
        return false;
    }
    return true;
}

bool Historia::wczytajWszystkie(std::vector<Rekord>& lista) {
    lista.clear();
    if (!LittleFS.exists(sciezkaPliku)) return true;
    File f = LittleFS.open(sciezkaPliku, "r");
    if (!f) return false;

    Rekord rec;
    while (f.available()) {
        if (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) != sizeof(rec)) {
            f.close();
            return false;
        }
        lista.push_back(rec);
        if (lista.size() % 50 == 0) yield();
    }
    f.close();
    return true;
}

bool Historia::czytajOdSeq(uint32_t odSeq, std::vector<Rekord>& lista) {
    std::vector<Rekord> calosc;
    if (!wczytajWszystkie(calosc)) return false;
    lista = Dziennik::wybierzOdSeq(calosc, odSeq);
    return true;
}

bool Historia::pobierzInicjalnySeq(uint32_t& seq) {
    if (!LittleFS.exists(sciezkaPliku)) {
        seq = ostatniSeqNVS;
        return true;
    }
    File f = LittleFS.open(sciezkaPliku, "r");
    if (!f) return false;
    if (f.size() < sizeof(Rekord)) {
        f.close();
        seq = ostatniSeqNVS;
        return true;
    }
    
    const size_t iloscRekordow = f.size() / sizeof(Rekord);
    if (!f.seek((iloscRekordow - 1) * sizeof(Rekord))) {
        f.close();
        return false;
    }
    Rekord rec;
    if (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) != sizeof(rec)) {
        f.close();
        return false;
    }
    f.close();
    seq = rec.seq;
    return true;
}

bool Historia::usunWszystko() {
    uint32_t ostatniSeq;
    if (!pobierzInicjalnySeq(ostatniSeq)) return false;
    if (pref.putUInt("ostSeq", ostatniSeq) != sizeof(ostatniSeq)) {
        return false;
    }
    if (LittleFS.exists(sciezkaPliku) && !LittleFS.remove(sciezkaPliku)) {
        return false;
    }
    ostatniSeqNVS = ostatniSeq;
    return true;
}

size_t Historia::pobierzRozmiarPliku() {
    size_t rozmiar;
    return pobierzRozmiarPliku(rozmiar) ? rozmiar : 0;
}

bool Historia::pobierzRozmiarPliku(size_t& rozmiar) {
    if (!LittleFS.exists(sciezkaPliku)) {
        rozmiar = 0;
        return true;
    }
    File f = LittleFS.open(sciezkaPliku, "r");
    if (!f) return false;
    rozmiar = f.size();
    f.close();
    return true;
}