#include "Debounce.h"

Debounce::Debounce(uint32_t debounceMs)
    : czasZmianyMs(0),
      obserwowanyStanPin(true),
      ostatniStanPin(true),
      czasDebounceMs(debounceMs) {}

bool Debounce::przetworz(uint32_t terazMs, bool stanPin) {
    if (stanPin != obserwowanyStanPin) {
        obserwowanyStanPin = stanPin;
        czasZmianyMs = terazMs;
        return false;
    }

    if (obserwowanyStanPin == ostatniStanPin ||
        terazMs - czasZmianyMs < czasDebounceMs) {
        return false;
    }

    ostatniStanPin = obserwowanyStanPin;
    return ostatniStanPin;
}

void Debounce::reset(bool stanPoczatkowy, uint32_t czasMs) {
    obserwowanyStanPin = stanPoczatkowy;
    ostatniStanPin = stanPoczatkowy;
    czasZmianyMs = czasMs;
}