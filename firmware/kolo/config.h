#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>

// Wersja protokołu BLE i struktury danych
constexpr uint8_t PROTOKOL_WERSJA = 2;

// Konfiguracja sprzętowa GPIO
constexpr uint8_t GPIO_KONTAKTRON = 4;
constexpr uint8_t GPIO_BATERII = 0;
constexpr uint32_t DEBOUNCE_MS = 30;
constexpr uint32_t MAX_ROZMIAR_HISTORII = 100000; // Zabezpieczenie przed zapelnieniem flasha

// Stałe czasowe okien i reklamy
constexpr uint32_t OKNO_SEKUNDY = 900;              // 15 minut
constexpr uint32_t CZAS_REKLAMY_S = 60;             // Wybudzenie timerem co 1 minutę
constexpr uint32_t CZAS_TRWANIA_REKLAMY_MS = 4000;  // 4 sekundy reklamy przed uśpieniem
constexpr uint32_t BEZCZYNNOSC_TIMEOUT_MS = 30000;  // 30s bezczynności po połączeniu

// Progowy czas epoch (wartości mniejsze są ignorowane jako brak synchronizacji)
constexpr uint32_t MIN_PRAWIDLOWY_EPOCH = 1700000000;

// Identyfikatory BLE z oryginalnego kodu
#define SERVICE_UUID           "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHAR_CZAS_UUID          "beb5483e-36e1-4688-b7f5-ea07361b26a9"
#define CHAR_HIST_UUID          "beb5483e-36e1-4688-b7f5-ea07361b26aa"
#define CHAR_KOMENDA_UUID       "beb5483e-36e1-4688-b7f5-ea07361b26ab"
#define CHAR_INFO_UUID          "beb5483e-36e1-4688-b7f5-ea07361b26ac"

constexpr uint16_t COMPANY_ID = 0xFFFF;
constexpr char NAZWA_URZADZENIA[] = "Kolo-Chomika";

#endif // CONFIG_H