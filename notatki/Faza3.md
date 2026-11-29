# Raport: Faza 3 - Implementacja BleSerwis

## Wprowadzone zmiany i pliki
- Utworzono `firmware/kolo/BleSerwis.h` i `firmware/kolo/BleSerwis.cpp` zgodnie z wytycznymi SPEC, dbając, by odpowiedzialności NimBLE nie przenikały do plików czystej logiki. 
- Zdefiniowano odpowiednie flagi `volatile` uaktualniane bezpośrednio przez bardzo lekkie callbacki. Pętla w Fazie 4 użyje ich do aktualizacji `Czas` i wywołania metody ładującej z LittleFS (`obsluzWysylkeHistorii`).

## Zastosowane UUID, Format i Semantyka
- **KOMENDA (WRITE, 4 B):** Wczytuje 4 bajty little-endian `od_seq`.
- **CZAS (WRITE, 4 B):** Wczytuje 4 bajty little-endian `epoch`, bezpiecznie ignorując wartości mniejsze niż 1 700 000 000.
- **INFO (READ, 18 B):** Standardowy `sizeof(InfoData)`. Ze względu na ESP32 (natywne little-endian), rzutowanie struktury na `uint8_t*` jest w 100% zadowalającym sposobem serializacji przy flagach `#pragma pack(push, 1)` ustalonych w Faza 1. 

## Nierozstrzygnięte decyzje / Ryzyka / Łatanie Luk
1. **Zabezpieczenie przed przepełnieniem reklamy:** Zgodnie z analizą przed-fazową zignorowałem jawnie wrzucanie `SERVICE_UUID` do pakietu BLE reklamy. Reklama została rozdzielona rygorystycznie na `Primary Advertisement` (Flags 3B + ManufData 16B = 19B limitów NimBLE 31B) i `Scan Response` (Name 14B).
2. **Zachowanie aktywności 30s:** Zaprojektowałem obsługę polegającą na tym, że każdy zapis do charakterystyki lub ustanowienie połączenia BLE wykonuje `ostatniaAktywnoscMs = millis()`.
3. **KOMENDA bez subskrypcji HIST:** Luka rozwiązana w sposób obronny. Metoda `obsluzWysylkeHistorii()` odrzuci transfer, zerując flagę żądania komendy, i zwróci `false`, jeżeli użytkownik wymusi `KOMENDA` na telefonie z wyłączonym nasłuchiwaniem charakterystyki HIST. Próba pchania paczek bez subskrypcji blokowałaby firmware.
4. **Pojedynczy Subskrybent:** Wynegocjowane MTU pobierane jest tylko z aktualnego uchwytu `polaczonyHandle`. Urządzenie może technicznie posiadać multum klientów, jednak zakłada się obsługę 1:1, co Faza 4 ewentualnie zawęzi wyłączeniem reklamy w trybie `czyPolaczony == true`.

## Najważniejsza polityka dostępu do pamięci (NIE KASUJE!)
Po pomyślnym wysłaniu pakietu końcowego `seq=0xFFFFFFFF`, firmware tylko zrzuca (resetuje) flagę nowej komendy. API `Historia` nie jest wywoływane w celu skasowania jakichkolwiek wyeksportowanych danych.

## Weryfikacja techniczna
- Zgodnie ze wskazówkami testy hostowe Fazy 1 wciąż działają bez wpływu. Kod pomyślnie zwalidowany pod `esp32:esp32:dfrobot_firebeetle2_esp32c6` używając Arduino CLI z osobnym lokalnym testowym szkicem inicjującym `bleSerwis.inicjalizuj()`.