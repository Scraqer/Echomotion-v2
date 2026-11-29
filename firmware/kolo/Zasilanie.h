#ifndef ZASILANIE_H
#define ZASILANIE_H

#include <cstdint>
#include "config.h"

class Zasilanie {
private:
    uint8_t pinADC;

public:
    explicit Zasilanie(uint8_t adcPin = GPIO_BATERII);

    uint8_t odczytajBaterieProcent();
    bool czySzybkaSciezka();
    void uspijDoDeadline(bool stanKontaktronu);
    void uspijPoInterwale(bool stanKontaktronu, bool czasZsynchronizowany);
};

#endif // ZASILANIE_H