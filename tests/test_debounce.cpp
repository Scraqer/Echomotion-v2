#include <cassert>
#include <cstdint>
#include <limits>

#include "../firmware/kolo/Debounce.h"

int main() {
    Debounce debounce(30);
    debounce.reset(false, 0);

    assert(!debounce.przetworz(5, true));
    assert(!debounce.przetworz(20, false));
    assert(!debounce.przetworz(30, true));
    assert(!debounce.przetworz(59, true));
    assert(debounce.przetworz(60, true));

    assert(!debounce.przetworz(100, false));
    assert(!debounce.przetworz(130, false));
    assert(!debounce.przetworz(140, true));
    assert(!debounce.przetworz(169, true));
    assert(debounce.przetworz(170, true));

    const uint32_t poczatek = std::numeric_limits<uint32_t>::max() - 5;
    debounce.reset(false, poczatek - 10);
    assert(!debounce.przetworz(poczatek, true));
    assert(!debounce.przetworz(23, true));
    assert(debounce.przetworz(24, true));
}
