#ifndef CZAS_H
#define CZAS_H

#include <cstdint>
#include <sys/time.h>

class Czas {
public:
    static bool czasWazny();
    static bool czasWazny(uint32_t epoch);
    static uint32_t pobierzTeraz();
    static bool ustawCzas(uint32_t epoch);
    static bool zapiszKopieRTC();
    static bool odtworzZKopiiRTC();
};

#endif // CZAS_H