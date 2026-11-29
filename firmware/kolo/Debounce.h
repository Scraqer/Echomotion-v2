#ifndef DEBOUNCE_H
#define DEBOUNCE_H

#include <cstdint>

class Debounce {
private:
    uint32_t czasZmianyMs;
    bool obserwowanyStanPin;
    bool ostatniStanPin;
    uint32_t czasDebounceMs;

public:
    explicit Debounce(uint32_t debounceMs = 30);
    
    // Zwraca true wyłącznie na zaakceptowane zbocze LOW -> HIGH
    bool przetworz(uint32_t terazMs, bool stanPin);
    void reset(bool stanPoczatkowy = true, uint32_t czasMs = 0);
};

#endif // DEBOUNCE_H