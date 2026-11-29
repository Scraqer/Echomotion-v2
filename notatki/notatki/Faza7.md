# Faza 7 — Stabilizacja trybu Live BLE, trwałość NVS i obsługa błędów

Dokument zawiera wymagania i raport wdrożenia. Zmiany w `firmware/kolo/` zostały zaimplementowane; kompilacja firmware i testy hostowe przeszły. Zachowanie sprzętowe BLE, NVS, LittleFS i deep sleep wymaga jeszcze weryfikacji na płytce.

## 1. Stabilność BLE

### Odświeżanie bezczynności przy odczycie INFO

Dodaj callback `InfoCallbacki` dla `pCharInfo`. W `onRead()` aktualizuj `bleSerwis.ostatniaAktywnoscMs = millis()` i podepnij callback w `BleSerwis::inicjalizuj()`. Odczyt INFO przez aplikację ma być traktowany jako aktywność, tak jak zapis czasu lub komendy.

### Nie restartuj reklamy podczas połączenia

W `BleSerwis::aktualizujReklame()` nie wywołuj `stop()` ani `start()` reklamy, kiedy istnieje aktywne połączenie BLE. Aktualizacja danych reklamowych może zostać pominięta na czas połączenia; aktualne INFO nadal jest dostępne przez charakterystykę.

### Wznów reklamę po ostatnim rozłączeniu

W `SerwerCallbacki::onDisconnect()` wznowienie reklamy ma nastąpić tylko wtedy, gdy `server->getConnectedCount() == 0`. Przy wielu połączeniach nie restartuj reklamy po rozłączeniu jednego klienta, jeśli inny nadal jest podłączony. Użyj API dostępnego w wersji NimBLE zainstalowanej dla projektu i sprawdź jego wynik; nie zakładaj, że reklama uruchomi się automatycznie.

## 2. Trwałość licznika całkowitego w NVS

Użyj namespace `kolo`, klucza `obroty` i wartości `uint32_t`. Sprawdź wyniki otwarcia namespace oraz zapisu (`putUInt()` powinno zapisać `sizeof(uint32_t)` bajtów). Błąd zapisu zgłoś na `Serial`; nie przedstawiaj nieudanego zapisu jako trwałego checkpointu. Błąd nie może prowadzić do pętli aktywnej zamiast snu.

### Rozróżnianie zimnego startu i wybudzenia

- Nie odczytuj NVS i nie nadpisuj zachowanego stanu RTC przy każdym wybudzeniu z deep sleep.
- Przywracaj licznik z NVS przy zimnym starcie, gdy stan RTC nie jest wiarygodny. Ustal to na podstawie przyczyny resetu (`esp_reset_reason()`) i jawnego znacznika poprawności/wersji stanu RTC; nie polegaj wyłącznie na wartości licznika RTC, która po zimnym starcie może być niezainicjalizowana.
- Przy wybudzeniu z deep sleep zachowaj licznik RTC. Jeśli projekt dodatkowo porównuje RTC z NVS, użyj większej wartości, by nie cofnąć licznika.
- Brak klucza `obroty` jest prawidłowy przy pierwszym uruchomieniu i oznacza licznik początkowy równy zero. `Preferences::getUInt()` nie zwraca statusu odczytu, dlatego nie opisuj go jako operacji z osobnym wynikiem powodzenia; jeśli trzeba rozróżnić błąd odczytu od braku klucza, użyj API NVS zwracającego kod błędu.
- Po odtworzeniu wartości z NVS ustaw licznik całkowity w `OknoObrotow`, nie zmieniając pozostałego stanu okna bez uzasadnienia.

### Zapis checkpointu

Przed planowanym snem po pełnym wybudzeniu timerem zapisz bieżący całkowity licznik do NVS, jeśli różni się od ostatniego poprawnie zapisanego checkpointu. Nie zapisuj przy każdym szybkim wybudzeniu GPIO. Wspólny zapis stanu przed snem powinien zachować RTC i synchronizować licznik NVS; błędy zapisu mają być jawnie logowane.

NVS zawiera **ostatni poprawnie zapisany checkpoint**, a nie gwarantowany stan z chwili utraty zasilania. Utrata zasilania może zgubić wszystkie obroty naliczone od ostatniego udanego zapisu; nie ma stałej górnej granicy tego okresu, bo aktywna sesja BLE może opóźniać sen i checkpoint. Nie opisuj tej zmiany jako gwarancji zachowania najnowszego przebiegu po każdej utracie zasilania.

## 3. Bezpieczny sen, gdy `historiaGotowa == false`

W `loop()` zastąp ścieżkę z `delay(1000)` bezpieczną obsługą błędu. Ma ona:

1. Wypisać komunikat błędu na `Serial`.
2. Zapisać aktualny stan licznika i okna do RTC (`zapiszStanDoRTC()`).
3. Odczytać stan kontaktronu, zapisać go do `rtc_stanPrzedSnem` i przekazać tę samą wartość do istniejącej metody `zasilanie.uspijPoInterwale(stan, czasZsynchronizowany)`.
4. Zasnąć z wybudzeniem timerem i GPIO skonfigurowanym przez moduł `Zasilanie`.

Nie dodawaj wywołania `zasilanie.uspij()` — takiej metody obecnie nie ma. Obsłuż w ten sposób zarówno błąd `historia.begin()`, jak i błąd `pobierzInicjalnySeq()` prowadzący do `historiaGotowa == false`.

## 4. Odzyskiwanie historii, bezpieczny flush i granice okien

### Kwarantanna niespójnej historii

Gdy walidacja sekwencji wykryje niespójność, plik jest zachowywany pod pierwszą wolną nazwą `/historia.bad`, `/historia.bad.1` itd. Przed przeniesieniem firmware zapisuje w NVS najwyższy zaobserwowany `seq`, aby nowe rekordy nie użyły ponownie istniejących numerów. Urządzenie kontynuuje pracę z pustą historią; pliki z kwarantanny nie są dostępne przez BLE. Jeśli montowanie LittleFS lub samo przeniesienie pliku zawiedzie, inicjalizacja pozostaje w stanie błędu i używa bezpiecznego snu awaryjnego — nie formatuje automatycznie partycji.

### Ochrona obrotów przy nieudanym lub częściowym flushu

Zamykanie okna odbywa się na kopii roboczej. Każdy rekord jest zatwierdzany w stanie źródłowym dopiero po poprawnym dopisaniu go do LittleFS. Przy częściowym powodzeniu zliczone obroty odpowiadające zapisanym rekordom są usuwane z oczekującego licznika, a niezapisana reszta pozostaje w stanie okna i RTC do ponowienia. Ponowienie pobiera dalsze numery `seq` z ostatniego zapisanego rekordu, więc nie dopisuje ponownie udanej części. Przed każdym dopisaniem plik jest sprawdzany pod kątem niepełnego ogona i naprawiany albo zapis zostaje odrzucony.

### Pełne wybudzenie na granicy okna

Gdy czas jest zsynchronizowany, moduł `Zasilanie` ustawia timer na wcześniejszy z terminów: standardowy interwał reklamy albo następną granicę okna. Deadline snu opiera się na monotonicznym liczniku RTC, a `Czas` odtwarza czas ścienny z RTC i zapisanego punktu czasu, więc szybkie wybudzenia GPIO nie przesuwają deadline'u ani nie powodują użycia starego czasu po kolejnym pełnym wybudzeniu. Pozwala to zamknąć okno przy granicy zamiast przypisywać późniejsze obroty do poprzedniego okna. Może to powodować dodatkowe pełne wybudzenie z reklamą BLE na granicy okna, co zwiększa pobór energii. Bez prawidłowego czasu pozostaje standardowy interwał.

## 5. Weryfikacja i kryteria akceptacji

- Skompiluj firmware:
  `arduino-cli compile --fqbn esp32:esp32:dfrobot_firebeetle2_esp32c6 firmware/kolo`
- Skompiluj i uruchom testy hostowe `tests/test_debounce.cpp`, `tests/test_okno.cpp` i `tests/test_dziennik.cpp` za pomocą `g++`.
- Testy hostowe nie weryfikują NimBLE, NVS, LittleFS ani deep sleep. Na płytce sprawdź: odpytywanie INFO dłużej niż 30 sekund, ponowne wykrywanie reklamy po rozłączeniu (również przy wielu klientach, jeśli są obsługiwani), odtworzenie licznika po zimnym starcie, zachowanie RTC po wybudzeniu timerem/GPIO oraz sen awaryjny po błędzie historii.
- Sprawdź działanie przy braku klucza NVS i jawnie zasymuluj błąd zapisu/odczytu, jeśli użyte API pozwala na wiarygodne sprawdzenie wyniku.
- Wynik kompilacji: sukces dla `esp32:esp32:dfrobot_firebeetle2_esp32c6`.
- Wynik testów hostowych: `test_debounce`, `test_okno` i `test_dziennik` przeszły; `test_okno` obejmuje też częściowe zatwierdzenie obrotów i ponowienie flushu.
- `arduino-cli board list` nie wykrył podłączonych płytek, więc firmware nie został wgrany. Testy sprzętowe BLE, odtworzenia NVS, kwarantanny uszkodzonego pliku, retry po częściowym błędzie zapisu, snu awaryjnego oraz wybudzenia przy granicy okna pozostają niewykonane.
- Wniosek: kod kompiluje się i przechodzi testy hostowe, jest więc gotowy do próby wgrania na wskazany target. Pełna gotowość funkcjonalna nie jest potwierdzona do czasu testów na fizycznej płytce.
