# Raport: Faza 4 & 5 - Orkiestracja, model snu i zgodność ze SPEC

## Architektura i ograniczenia czasu

- Wybudzenie GPIO przed terminem reklamy korzysta z szybkiej ścieżki: po debounce aktualizuje liczniki `RTC_DATA_ATTR` i wraca do deep sleep bez inicjalizowania BLE ani LittleFS.
- Pełne wybudzenie odtwarza stan okna, domyka okna i zapisuje rekordy do LittleFS przed reklamą lub obsługą żądania historii.
- `gettimeofday()` udostępnia czas systemowy używany do wyznaczania granic okien i terminu reklamy. Zapisany `rtc_epochPrzedSnem` jest jedynie kopią czasu z chwili zapisu; kod odtwarzający tę kopię nie dodaje czasu spędzonego we śnie. Jeśli czas systemowy zostanie utracony, odtworzony czas może więc być opóźniony, co może przypisać obroty do niewłaściwego okna. Nie należy traktować kopii jako gwarancji precyzyjnego czasu ani jako korekty dryfu.
- Liczniki RTC mają typ `uint32_t` i nasycają się przy maksimum, zamiast zawijać. Pozostaje ograniczenie po utracie zasilania RTC: obroty zapisane wyłącznie w RTC nie przetrwają takiej utraty.

## Tabela zgodności ze SPEC

Ocena dotyczy kodu źródłowego; nie zastępuje testu na docelowej płytce. „Częściowa” oznacza, że wymóg jest widoczny w kodzie, ale ma wskazane ograniczenie albo nie został zweryfikowany sprzętowo.

| Punkt | Wymaganie | Ocena | Lokalizacja |
|---|---|---|---|
| Z-1 | UUID usługi i charakterystyki CZAS zachowane | Zgodne | [config.h](../../firmware/kolo/config.h), wiersze 25-26 |
| Z-2 | Zbocze LOW->HIGH, debounce 30 ms | Zgodne w logice debounce; ścieżka deep sleep wykonuje własne opóźnienie 30 ms | [Debounce.cpp](../../firmware/kolo/Debounce.cpp), wiersze 9-22; [kolo.ino](../../firmware/kolo/kolo.ino), wiersze 120-131 |
| Z-3 | Okna 15-minutowe, oczekiwanie na synchronizację czasu | Zgodne w logice okien | [config.h](../../firmware/kolo/config.h), wiersze 16, 22; [OknoObrotow.cpp](../../firmware/kolo/OknoObrotow.cpp), wiersze 36-64 |
| Z-4 | NVS namespace `kolo` i RTC | Częściowo zgodne: namespace i stan RTC są używane; aktualny kod zapisuje `ostSeq` oraz `idUrz`, nie klucz `obroty` z pierwotnego opisu | [Historia.cpp](../../firmware/kolo/Historia.cpp), wiersze 12-15; [kolo.ino](../../firmware/kolo/kolo.ino), wiersze 17-24 |
| Z-5 | Callbacki BLE odkładają pracę do pętli | Częściowo zgodne: callbacki ustawiają flagi; występuje też synchronizacja blokadą, a zachowanie wymaga testu BLE | [BleSerwis.cpp](../../firmware/kolo/BleSerwis.cpp), wiersze 32-56, 149-178 |
| M-1 | Rekord historii 10 B | Zgodne: struktura spakowana i `static_assert` | [rekord.h](../../firmware/kolo/rekord.h), wiersze 9-13, 36 |
| M-2 | Kompakcja starszej połowy i trwały `ostSeq` | Częściowo zgodne: implementacja istnieje; wymaga testu przerwania zasilania i LittleFS | [Historia.cpp](../../firmware/kolo/Historia.cpp), wiersze 12-15, 36-45; [HistoriaKompakcja.cpp](../../firmware/kolo/HistoriaKompakcja.cpp), wiersze 91-124; [kolo.ino](../../firmware/kolo/kolo.ino), wiersze 51-84 |
| M-3 | Losowe ID `uint32_t` zachowane w NVS | Zgodne w kodzie inicjalizacji | [kolo.ino](../../firmware/kolo/kolo.ino), wiersze 145-153 |
| M-4 | KOMENDA `od_seq`, transfer w paczkach MTU i znacznik końca | Zgodne w implementacji; wymaga testu interoperacyjności z aplikacją | [BleSerwisTransfer.cpp](../../firmware/kolo/BleSerwisTransfer.cpp), wiersze 3-47 |
| M-5 | INFO ma 18 B | Zgodne: struktura spakowana i `static_assert` | [rekord.h](../../firmware/kolo/rekord.h), wiersze 16-24, 37 |
| M-6 | Reklama Manufacturer Data z Company ID `0xFFFF` | Zgodne w implementacji; wymaga odczytu na urządzeniu | [BleSerwisInfo.cpp](../../firmware/kolo/BleSerwisInfo.cpp), wiersz 24; [config.h](../../firmware/kolo/config.h), wiersz 31 |
| M-7 | Szybkie wybudzenie GPIO oraz okresowe wybudzenie timerem | Częściowo zgodne: obie ścieżki i konfiguracja źródeł są w kodzie; zużycie energii, współdziałanie źródeł i dokładność czasu wymagają testu na ESP32-C6 | [kolo.ino](../../firmware/kolo/kolo.ino), wiersze 115-135, 231-236 |
| M-8 | Wersja protokołu 2 w INFO i reklamie | Zgodne w inicjalizacji struktur | [config.h](../../firmware/kolo/config.h), wiersz 7; [kolo.ino](../../firmware/kolo/kolo.ino), wiersze 39-43 |

## Walidacja

Wyniki wykonane 2026-10-27:

- Testy hostowe `test_debounce`, `test_okno` i `test_dziennik` skompilowały się MSYS2 GCC 16.1 z `-std=c++17 -Wall -Wextra -Werror -pedantic` i wszystkie zakończyły się powodzeniem.
- Pełny szkic skompilował się przez Arduino CLI dla `esp32:esp32:dfrobot_firebeetle2_esp32c6`. Raport kompilatora: 755884 B pamięci programu (57%) i 23264 B pamięci globalnej (7%).
- Nie wykonano testu na fizycznej płytce. Integracja BLE, zużycie energii, zachowanie po utracie RTC/zasilania i odporność kompakcji na przerwanie zasilania nadal wymagają osobnej weryfikacji.
