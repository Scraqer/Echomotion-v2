# Faza 2 — historia, czas i zasilanie

## Zmiany

- Implementacje `Historia`, `Czas` i `Zasilanie` są dostępne z katalogu `firmware/`, zgodnie ze strukturą ze specyfikacji. Nagłówki i źródła w `firmware/kolo/` pozostają miejscem implementacji modułów.
- Operacje walidacji, naprawy i kompakcji historii wydzielono do `firmware/kolo/HistoriaKompakcja.cpp`, żeby pliki źródłowe pozostały blisko limitu 150 linii.
- Historia montuje LittleFS bez automatycznego formatowania. Sprawdza sekwencje i format pliku, naprawia niepełny końcowy rekord przez plik tymczasowy, a przy kompakcji zapisuje NVS `ostSeq` i zachowuje plik kopii umożliwiający odzyskanie po przerwaniu zamiany plików.
- Dopisanie wymaga dokładnie kolejnego seq; przed osiągnięciem limitu rozmiaru historia kompaktuje starszą połowę. Odczyt po seq nie zmienia ani nie kasuje danych.
- Czas odrzuca epoch poniżej progu, zwraca `0` dla czasu niezsynchronizowanego, sprawdza wynik `settimeofday` i udostępnia zapis/odtworzenie kopii epoch w `RTC_DATA_ATTR`.
- Zasilanie odczytuje napięcie baterii z ADC i przelicza je na zakres 0–100%. Funkcje deep sleep pozostawiono Fazie 4.
- Konfiguracja IntelliSense wskazuje lokalny toolchain Arduino-ESP32, core, wariant FireBeetle 2 ESP32-C6 oraz nagłówki SDK.

## Walidacja

- Testy hostowe `test_debounce`, `test_okno` i `test_dziennik` ponownie przeszły kompilację GCC z `-Wall -Wextra -Werror -pedantic`.
- Moduły fazy 2 i ich integrację w ścieżce `firmware/` skompilowano tymczasowym szkicem przez Arduino CLI dla `esp32:esp32:dfrobot_firebeetle2_esp32c6`, Arduino-ESP32 3.3.12.
- Diagnostyka VS Code nie zgłasza błędów.
- Nie zbudowano kompletnego urządzenia: `firmware/kolo.ino` (orkiestracja) należy do Fazy 4 i jeszcze nie istnieje.

## Ograniczenia i ryzyka

- Jeśli LittleFS nie daje się zamontować, `Historia::begin()` zwraca błąd zamiast formatować partycję i ryzykować utratę danych. Pierwsze uruchomienie z niesformatowaną partycją wymaga jawnego przygotowania systemu plików.
- Stary plik historii z rekordami 6-bajtowymi nie jest automatycznie migrowany ani kasowany. Niejednoznaczny lub nieprawidłowy format powoduje błąd inicjalizacji, aby nie nadpisać danych.
- Końcówka pliku, której długość może oznaczać zarówno stary format, jak i przerwany zapis nowego rekordu, jest traktowana jako błąd zamiast automatycznego obcięcia; to chroni istniejące dane, ale wymaga później jawnej decyzji migracyjnej.
- Przy kopii czasu `epochPrzedSnem` zachowuje czas z chwili zapisu. Jeśli zegar systemowy utraci czas podczas snu, odtworzona wartość nie uwzględnia długości snu; ryzyko z audytu pozostaje do rozstrzygnięcia.
