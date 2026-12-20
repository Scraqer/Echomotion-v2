#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>

// Wersja protokołu BLE i struktury danych
constexpr uint8_t PROTOKOL_WERSJA = 3;

// Konfiguracja sprzętowa GPIO
constexpr uint8_t GPIO_KONTAKTRON = 4;
constexpr uint8_t GPIO_BATERII = 0;
constexpr uint32_t DEBOUNCE_MS = 30;
constexpr uint32_t MAX_ROZMIAR_HISTORII = 100000; // Zabezpieczenie przed zapelnieniem flasha
constexpr uint16_t BLE_REKORDOW_NA_STRONE = 64;
constexpr uint32_t BLE_KOMENDA_STRONY_MAGIC = 0x33564C42; // "BLV3" little-endian
constexpr uint32_t MIN_WOLNY_HEAP_HISTORII = 16 * 1024;

// Stałe czasowe okien, reklamy i połączenia BLE
constexpr uint32_t OKNO_SEKUNDY = 900;              // 15 minut
constexpr uint32_t CZAS_REKLAMY_S = 300;            // Awaryjne wybudzenie po błędzie
constexpr uint16_t BLE_INTERWAL_REKLAMY = 800;      // 500 ms w jednostkach 0,625 ms NimBLE
constexpr uint32_t BEZCZYNNOSC_TIMEOUT_MS = 120000; // 120 s bezczynności GATT po połączeniu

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