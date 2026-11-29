Nie zapisałem `NOTATKI.md`, bo jestem w trybie Plan i nie mogę edytować plików. Audyt jest zrobiony, a pełna treść notatek jest niżej, gotowa do zapisania po przełączeniu w tryb Act. Kodu nie ruszałem.

## Co sprawdziłem
- **Workspace:** zawiera tylko `SPEC.md` i `old/kolo.ino`. Brak `firmware/` i `tests/`.
- **Narzędzia:** nie udało mi się odczytać wyniku `Get-Command arduino-cli` ani `g++`, bo shell nie zwrócił wyjścia. Nie wiem więc, czy są zainstalowane. Sprawdzę to na początku Fazy 1 i 2.
- **Dokumentacja ESP-IDF (pytanie z pkt 7 ze SPEC):**
  - **Potwierdzone w dokumentacji ESP32-C6:** źródła wybudzenia można łączyć. Cytat: *"These sources can also be combined so that the chip will wake up when any of the sources are triggered."* Timer i GPIO mogą więc działać naraz, a obejście nie jest potrzebne.
  - **Potwierdzone w `esp_sleep.h` (IDF v5.5):** `esp_deep_sleep_enable_gpio_wakeup` działa tylko poziomem (`ESP_GPIO_WAKEUP_GPIO_LOW` albo `HIGH`), bez zboczy. To zgadza się z logiką `stanPrzedSnem` z oryginału.
  - **Niezweryfikowane:** fetch ucinał strony dokumentacji, więc nie zobaczyłem fragmentu specyficznego dla C6. Nie potwierdziłem makra `SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP` dla C6 ani maski pinów. Z pamięci GPIO0–7 to piny LP, więc GPIO4 pasuje, ale to nie jest sprawdzone.
  - **Do ustalenia w Fazie 2:** wersja IDF w zainstalowanym Arduino core 3.x. W gałęzi master IDF API ma inną nazwę enuma i dla niektórych układów tryby zboczowe. Stałe `LOW/HIGH` istnieją w obu wersjach.

## Treść do zapisania w `c:\Programowanie\Echomotionv2\NOTATKI.md`

### 1. Stany globalne (z `old/kolo.ino`)

| Rodzaj | Zmienne | Uwagi |
|---|---|---|
| **RTC_DATA_ATTR** (przeżywa deep sleep) | `licznikObrotow` (int), `ostatnioWyslaneObroty`, `biezacyPoczatekBucket`, `biezacyLicznikBucket` (uint16), `stanPrzedSnem`, `epochPrzedSnem`, `zapisanyWNVS` | `ostatnioWyslaneObroty` dotyczy tylko "live" i nie ma sensu w RTC. |
| **NVS** (namespace `kolo`) | `obroty` (int), `ostOffset` (uint32) | `ostOffset` do usunięcia. Po aktualizacji ze starego firmware klucz zostaje w NVS. |
| **LittleFS** | `/historia.bin` (rekordy 6 B: epoch+liczba) | Stary format jest niezgodny z nowym (10 B). |
| **Zwykłe (RAM, giną przy śnie)** | wskaźniki BLE, `czyPolaczony`, `czyHistSubskrybowana`, `trzebaWyslacHistorie`, `czekaSyncCzasu`, `oczekujacyEpoch` (volatile), `polaczonyHandle`, `laststate`, `ostatniObrot`, `ostatniaWysylka`, `ostatniaAktywnosc` (volatile), obiekt `preferencje` | Callbacki BLE piszą do `polaczonyHandle` bez `volatile`. |
| **Zegar systemowy** | `settimeofday` | Przy resecie ginie, więc istnieje kopia `epochPrzedSnem`. Czy zegar przeżywa deep sleep na C6, trzeba sprawdzić. |

### 2. Przepływ w oryginale
- **`setup()`:**
  - Ustawia CPU 80 MHz, Serial, WDT 15 s, LittleFS i BLE (zawsze, także po wybudzeniu kontaktronem).
  - Wybudzenie GPIO: odtwarza czas z `epochPrzedSnem`.
  - Każdy inny powód wybudzenia jest traktowany jak reset: `licznikObrotow` jest wczytywany z NVS, a `stanPrzedSnem` ustawiany na HIGH.
  - Obrót jest zliczany, gdy `stanPrzedSnem==LOW` i stan pinu jest teraz HIGH.
- **`loop()`:** pobiera sync czasu z flagi, odpytuje kontaktron co 10 ms z debounce, wywołuje `sprawdzOkno()`, wysyła historię i co 3 s dane "live".
- **Sen:** po 30 s bezczynności robi flush okna, zapis do NVS, uzbraja wybudzenie GPIO poziomem przeciwnym do bieżącego i usypia. Nie deinicjalizuje BLE.

### 3. Ryzyka

**Krytyczne dla nowego modelu snu:**
1. **Wybudzenie timerem.** Gałąź `else` w `setup()` traktuje każde wybudzenie inne niż GPIO jako reset. Przy wybudzeniu timerem nadpisałaby licznik z NVS (utrata obrotów) i zresetowała `stanPrzedSnem`. Trzeba rozróżnić `TIMER`, `GPIO` i reset.
2. **Gubienie obrotów przy szybkim śnie.**
   - Każdy obrót to dwa wybudzenia (zbocze LOW i zbocze HIGH), a każde wymaga bootu.
   - Jeśli impuls kończy się przed ponownym uzbrojeniem, obrót przepada. Przy `stanPrzedSnem==HIGH` wybudzenie poziomem LOW, po którym pin już jest HIGH, nie jest liczone.
   - W oryginale maskowało to 30 s czuwania po każdym wybudzeniu.
   - Zmierzyć czas bootu. Do rozważenia: zliczanie, gdy wybudzono poziomem LOW, a pin jest już HIGH. Wymaga to decyzji planisty.
3. **Ścieżka kontaktronu ma być szybka.** W oryginale każde wybudzenie robi Serial, WDT, `LittleFS.begin(true)` i BLE. W nowym modelu ścieżka kontaktronu musi to pominąć.
4. **Kolejność nasłuchu poziomu.** Odczyt stanu i uzbrojenie wybudzenia nie są atomowe. Wybudzenie GPIO jest poziomowe, więc przy drganiach styków możliwe są pętle wybudzeń.
5. **Zliczanie po `stanPrzedSnem`.** `esp_sleep_get_wakeup_cause()` zwraca jedną przyczynę. Przy zbiegu timera i GPIO bezpieczniej oprzeć się na porównaniu `stanPrzedSnem` z aktualnym stanem pinu, a nie na przyczynie.
6. **Brak `NimBLEDevice::deinit` przed snem.** Oryginał go nie wywołuje, a dokumentacja ESP-IDF wymaga wyłączenia BT przed deep sleep.
7. **`onDisconnect` restartuje reklamę.** To koliduje z modelem "4 s reklamy, potem sen".

**Dane i protokół:**
8. **Bufor wysyłki.** Cap 38 rekordów i `bufor[240]` pasują do rekordu 6 B. Przy 10 B i MTU 247 jest 24 rekordy na paczkę, a cap 38 przepełniłby bufor.
9. **Reklama się nie mieści.** Pakiet to 31 B. Flagi (3) + UUID128 (18) + dane producenta (18) = 39 B. Nazwa "Kolo-Chomika" (14) + UUID128 (18) w scan response = 32 B, o 1 B za dużo. Wariant: primary = flagi + dane producenta, scan response = nazwa, a UUID usunięty z reklamy. Wymaga wtedy `namePrefix` plus `optionalServices` w Web Bluetooth. Decyzja planisty.
10. **Czytanie reklamy w apce.** Dane producenta w Web Bluetooth czyta się przez `watchAdvertisements()`, które wymaga wcześniejszego wyboru urządzenia. Do weryfikacji. Safari/iOS nie ma Web Bluetooth.
11. **Okno 4 s co 300 s.** To ~1,3% czasu. Użytkownik raczej nie złapie płytki podczas `requestDevice`. Kwestia użyteczności, poza zakresem.
12. **`ostSeq` zapisywany tylko przy kompakcji.**
    - Jeśli `LittleFS.begin(true)` sformatuje system plików po błędzie, seq wystartuje ze starej wartości z NVS.
    - Numery mogą się wtedy powtórzyć i naruszyć "seq nigdy się nie powtarza". Telefon z kursorem wyższym niż nowe seq nie dostanie nowych rekordów.
    - Telefon powinien wykrywać `ostatniSeq < kursor`.
13. **Częściowy zapis rekordu.** Zasilanie utracone w trakcie dopisywania daje plik o rozmiarze niepodzielnym przez 10 i trwałe przesunięcie wszystkich kolejnych rekordów. Oryginał wyrównywał tylko offset odczytu. Potrzebne ucięcie ogona przy starcie.
14. **Kompakcja.** Powinna być atomowa (plik tymczasowy + `rename`), bo przerwanie zasilania w trakcie grozi utratą historii. Plik 100 kB to ok. 10 000 rekordów, a przepisanie połowy może trwać sekundy, więc trzeba karmić WDT (15 s).
15. **Stara historia.** `/historia.bin` w formacie 6 B zostanie błędnie sparsowany jako 10 B. Potrzebna migracja (usunięcie pliku i klucza `ostOffset`). Decyzja planisty.
16. **`flushBucket()` zeruje licznik także po nieudanym zapisie.** Przy braku miejsca lub błędzie otwarcia pliku obroty przepadają. Oryginalny `zapiszRekordHistorii` po cichu pomija zapis przy pełnym pliku.
17. **Flush przed każdą reklamą.** Tworzy kilka rekordów z tym samym `epoch` i różnymi `seq`, a telefon je sumuje. Przy ciągłej aktywności daje to do ~288 zapisów dziennie i szybsze zapełnianie pliku.
18. **Sync czasu od drugiego telefonu.** Różnica zegarów może cofnąć lub przesunąć okno i dać nierosnące `epoch` w historii. Nie ma autoryzacji: każdy telefon może pisać CZAS i KOMENDĘ. Wszystkie płytki mają tę samą nazwę, więc rozróżnia je tylko ID w danych producenta.
19. **`epochPrzedSnem`.** To czas z chwili uśnięcia, nie z chwili wybudzenia. Po odtworzeniu czas jest spóźniony o długość snu, więc obroty mogą trafić do złego okna. Dotyczy tylko sytuacji, gdy zegar się wyzeruje.
20. **Wyścig przy CZAS.** `oczekujacyEpoch` i `czekaSyncCzasu` to dwie osobne zmienne. Dwa szybkie zapisy mogą zgubić pierwszy.
21. **Notify bez subskrypcji.** Po zmianie SPEC zasubskrybowanie HIST nic nie wysyła. Jeśli KOMENDA przyjdzie bez subskrypcji, `notify()` się nie powiedzie, a rekordy przepadną po cichu. Trzeba zdecydować, co wtedy robić.
22. **Wielu subskrybentów.** `notify()` idzie do wszystkich subskrybentów, a NimBLE domyślnie dopuszcza kilka połączeń. Przy dwóch telefonach historia trafi do obu.

**Debounce i inne:**
23. **Debounce.**
    - Oryginał to hold-off: odrzuca zbocza w ciągu 30 ms od ostatniego zaakceptowanego, ale pierwsze zbocze po ciszy przyjmuje natychmiast.
    - Pojedynczy impuls zakłóceń po okresie ciszy zostanie więc zaakceptowany (o ile trafi w próbkowanie co 10 ms).
    - Test "odrzuca szum < 30 ms" zależy od tej semantyki. Planista musi wskazać, którą implementować.
    - Próbkowanie co 10 ms gubi też impulsy krótsze niż 10 ms w czuwaniu.
24. **Zapis do NVS.** `obroty` jest zapisywane tylko przy zasypianiu. SPEC zabrania zapisu do LittleFS przy wybudzeniu kontaktronem, ale nie mówi nic o NVS. Zasilanie utracone między zapisami gubi obroty. Do ustalenia, kiedy zapisywać.
25. **Typy.** `licznikObrotow` to `int`, a INFO wymaga uint32. Rzutowanie wystarczy, ale to różnica typów.
26. **Błędy ignorowane.** Wyniki `esp_deep_sleep_enable_gpio_wakeup` i `LittleFS.begin` nie są sprawdzane. Przy błędzie LittleFS sprawdzenie jest tylko w `setup()` i nic z niego nie wynika.
27. **Struktura projektu.** `arduino-cli` wymaga, żeby katalog szkicu nazywał się tak jak plik `.ino`. `firmware/kolo.ino` nie skompiluje się bez zmiany nazwy katalogu (to dotyczy też `old/kolo.ino`). Decyzja planisty.

### 4. Luki w SPEC (potrzebne decyzje planisty)
- **UUID.** SPEC nie podaje UUID dla KOMENDA i INFO ani nie mówi wprost, że UUID HIST zostaje. Propozycja: `…b26ab` (KOMENDA) i `…b26ac` (INFO), do akceptacji.
- **Charakterystyka "live".** SPEC nie mówi, czy `CHARACTERISTIC_UUID` (tekst "Obroty: … | Bat: …") zostaje, i pomija mechanizm `ostatnioWyslaneObroty`.
- **Zliczanie przy czuwaniu BLE.** SPEC nie mówi, czy podczas reklamy i połączenia kontaktron jest nadal odpytywany w `loop()`.
- **Format rekordu końca.** Zakładam `{seq=0xFFFFFFFF, epoch=0, liczba=0}`.
- **`od_seq=0`.** Zakładam, że oznacza "od początku".
- **Bezczynność po połączeniu.** SPEC nie definiuje, co się liczy jako aktywność w limicie 30 s.
- **Rozmiar INFO.** Wychodzi 18 B, a dane producenta w reklamie to 14 B plus 2 B company id.

## Następny krok
Faza 1 została wykonana i zweryfikowana testami hostowymi. Kontynuuj kolejną fazę dopiero po "dalej". Przed Fazą 3 rozstrzygnij układ pakietu reklamy (pkt 9).

## Aktualizacja audytu workspace (2026-10-23)

### Diagnostyka VS Code („Problems”)
- `config.h`, `rekord.h`, `Debounce.h`, `Debounce.cpp`, `OknoObrotow.h/.cpp` i `Dziennik.h/.cpp` zgłaszają brak standardowych nagłówków C++ (`cstdint`, `vector`) oraz nieuzupełnione `includePath`.
- To wskazuje na nieustawioną konfigurację IntelliSense/toolchainu C++, nie na błąd w składni zgłoszonych include'ów. Nie należy usuwać poprawnych nagłówków standardowych, by ukryć diagnostykę.
- W audycie Fazy 0 `g++` i `arduino-cli` nie były dostępne. Na potrzeby Fazy 1 zainstalowano lokalny MSYS2/GCC; `arduino-cli` nadal nie był sprawdzany dla Fazy 2.
- Po skonfigurowaniu kompilatora dla C++ i Arduino core należy ponownie pobrać „Problems”; dopiero wtedy odróżnimy błędy kodu od wtórnych błędów IntelliSense.

### Stan plików względem SPEC
- Istnieją `firmware/kolo/config.h`, `rekord.h`, `Debounce.h/.cpp`, `OknoObrotow.h/.cpp` i `Dziennik.h/.cpp`.
- Te pliki znajdują się w `firmware/kolo/`, natomiast SPEC wymaga plików szkicu bezpośrednio w `firmware/`, w tym `firmware/kolo.ino`. Obecny plik `.ino` jest tylko w `old/kolo.ino`.
- Brakuje `Historia.h/.cpp`, `Czas.h/.cpp`, `BleSerwis.h/.cpp`, `Zasilanie.h/.cpp` oraz `firmware/kolo.ino`. Testy hostowe są już w `tests/`. To niezgodności zakresu przyszłych faz; nie wykraczają poza Fazę 1.

### Faza 1 — wykonane zmiany i walidacja
- `Debounce` czeka na nieprzerwany stabilny stan przez 30 ms; krótszy impuls nie zmienia zaakceptowanego stanu. Pomiar czasu używa odejmowania bez znaku, więc działa również przez przepełnienie `millis()`. Zaakceptowanym zdarzeniem pozostaje wyłącznie LOW→HIGH.
- Liczniki okna i obrotów bez czasu używają `uint32_t` i nasycają się zamiast zawijać. Zamknięcie okna emituje kilka rekordów po maksymalnie `UINT16_MAX` obrotów, jeśli pojedynczy licznik przekroczy rozmiar pola rekordu.
- Sekwencje nie zawijają się i nie kolidują ze znacznikiem końca `0xFFFFFFFF`; po `0xFFFFFFFE` alokacja zwraca `BRAK_SEQ` (0), pozostawiając ostatni przydzielony numer bez zmian.
- Kompakcja usuwa najstarszą połowę i nie obniża `outOstatniSeq` poniżej przekazanego zapisanego kursora. Pusta historia nie zmienia kursora, więc po odtworzeniu z NVS można kontynuować numerację.
- Dodano hostowe testy dla obrotów przed synchronizacją, pustych okien, granicy okna, dużej liczby obrotów, debounce szumu i przepełnienia czasu, alokacji seq, zakresów pobierania, kompakcji oraz restartu z kursorem.
- Wszystkie trzy testy skompilowano lokalnym GCC 16.1 z `-std=c++17 -Wall -Wextra -Werror -pedantic` i zakończyły się powodzeniem: `test_debounce`, `test_okno`, `test_dziennik`.
- Dodano `.vscode/c_cpp_properties.json` wskazujący lokalny MSYS2 GCC; po tej konfiguracji diagnostyka VS Code nie zgłasza błędów dla workspace.

Faza 0 została ograniczona do audytu i opisu diagnostyki; kodu nie zmieniono.

- Zaktualizowałem Debounce.cpp: zaakceptowane zbocze LOW→HIGH wymaga teraz stabilnego stanu przez 30 ms. Krótsze impulsy są odrzucane, a pomiar działa także przy przepełnieniu licznika czasu.
- Poprawiłem OknoObrotow.cpp i OknoObrotow.h: liczniki nie zawijają się, a liczba większa niż uint16_t jest zapisywana jako kilka rekordów.
- Poprawiłem Dziennik.cpp i Dziennik.h: seq nie zawija się ani nie koliduje ze znacznikiem końca 0xFFFFFFFF; kompakcja zachowuje zapisany ostatni seq.
- Dodałem testy hostowe: test_debounce.cpp, test_okno.cpp i test_dziennik.cpp.
- Dodałem konfigurację IntelliSense w c_cpp_properties.json. Panel „Problems” nie zgłasza już błędów.
- Uzupełniłem Notatki.md o wyniki Fazy 1.
Weryfikacja: wszystkie trzy testy skompilowały się lokalnym GCC 16.1 z -Wall -Wextra -Werror -pedantic i przeszły: test_debounce, test_okno, test_dziennik. Zainstalowałem lokalnie MSYS2/GCC, bo wcześniej brakowało kompilatora. Fazę 2 zostawiam nietkniętą — czekam na „dalej”.
11 files changed+226

### Ryzyko poza zakresem Fazy B
- W `firmware/kolo/kolo.ino`, po niepowodzeniu `historia.pobierzInicjalnySeq()` w `setup()`, nadal ustawiane jest `historiaGotowa = false` i wykonywany jest `return`. `loop()` pozostaje wtedy w ścieżce z `delay(1000)` zamiast przejść do deep sleep. Nie zmieniałem tego, ponieważ poprawka dotyczyła wyłącznie błędu `historia.begin()` i obsługi inicjalizacji BLE.

## Faza C — ustalenia i zmiany

### C1 — obcięty ogon historii
- Usunięto z `Historia::sprawdzSekwencje()` warunek odrzucający rozmiar pliku, gdy nie jest wielokrotnością rozmiaru rekordu i jest wielokrotnością 6 B. Walidacja sprawdza pełne rekordy; resztkę odcina `naprawUcietyPlik()`.
- W `Historia::begin()` kolejność to teraz: naprawa obciętego ogona, potem walidacja sekwencji.

### C2 — uszkodzenie/dziura wykryta przez walidację (wdrożono opcję A)

**Opcja A: kwarantanna do `/historia.bad` i pusty plik**
- Przenieść uszkodzony `/historia.bin` do `/historia.bad`, utworzyć pusty plik i zachować w NVS dotychczasowe `ostSeq`. Nowe rekordy rozpoczną się od `ostSeq + 1`; historii przed uszkodzeniem nie będzie już można pobrać z urządzenia.
- Telefon, który ma starszy kursor, zobaczy skok numeracji do nowych rekordów i może wykryć lukę po `seq`. W tym wariancie potrzebne jest także dalsze działanie urządzenia, aby telefon mógł odczytać stan i nowe rekordy.

**Opcja B: obecne zachowanie**
- `Historia::begin()` zwraca `false`; plik pozostaje na miejscu, urządzenie nie uruchamia obsługi historii/BLE i nie udostępnia nowych danych. Dane nie są nadpisywane przez automatyczne odtworzenie pustej historii, ale urządzenie pozostaje niesprawne do czasu interwencji. Telefon nie dostaje rekordów po luce ani sygnału BLE pozwalającego ocenić zakres utraty.

- Wybrano opcję A: uszkodzony plik jest przenoszony do pierwszej wolnej nazwy `/historia.bad[.N]`, a `ostSeq` jest podnoszony do najwyższego zaobserwowanego numeru przed rozpoczęciem nowej historii. Automatyczne formatowanie LittleFS nie jest włączane. Jeśli montowanie lub kwarantanna zawiedzie, urządzenie pozostaje w bezpiecznej ścieżce snu.

### C3 — rekordy utracone przy błędzie zapisu (wdrożono zatwierdzanie częściowe)
- `OknoObrotow::sprawdzIZamknijOkno()` oraz `ustawCzas()` zwracają zamknięte rekordy i jednocześnie zmieniają stan okna, usuwając z niego te obroty. `zapiszZamknieteRekordy()` może potem zwrócić `false` (np. błąd dopisania), a `flushZamknieteOkna()` nie zachowuje wektora po błędzie. Obroty, których rekord nie został trwale zapisany, znikają z kolejnego flushu.
- Minimalna naprawa: zachować rekordy, których zapis się nie powiódł, w trwałym stanie oczekującym w RAM/RTC i ponawiać ich zapis. Przy częściowym powodzeniu bufor musi zawierać tylko niezapisany sufiks; przed retry należy prawidłowo przydzielić seq, aby nie powielać rekordów już zapisanych ani nie tworzyć dziur. Samo odtworzenie liczników okna jest prostsze, ale może ponownie zaksięgować rekordy, które wcześniej zdążyły się zapisać.

- Wdrożenie: flush pracuje na kopii stanu okna; po każdym udanym dopisaniu odpowiadająca liczba obrotów jest zatwierdzana w stanie źródłowym. Niezapisana reszta pozostaje w oknie i jest zachowywana w RTC przed snem. Retry przydziela `seq` od końca rzeczywiście zapisanej historii.

## Faza D — analiza, bez zmian kodu

### D1 — NVS `kolo` / `obroty`
- W `old/kolo.ino` `zapiszDoNVS()` zapisuje całkowity `licznikObrotow` jako `int` pod namespace `kolo`, klucz `obroty`; `wczytajZNVS()` odczytuje tę wartość. Przy pierwszym starcie/resetcie (nie przy GPIO deep-sleep wake) licznik jest odtwarzany z NVS. W RTC znajduje się `zapisanyWNVS`, ustawiany wtedy na odczytaną wartość.
- Zapis następuje przy wejściu w deep sleep po bezczynności, tylko gdy `licznikObrotow != zapisanyWNVS`; po zapisie aktualizowany jest `zapisanyWNVS`. Obrót tylko zwiększa licznik RTC, bez natychmiastowego zapisu NVS. Sens: licznik przeżywa utratę zasilania/reset pomiędzy okresami pracy, a warunek zmiany ogranicza zużycie flash.
- Minimalne przywrócenie w modelu v2: odczytać `obroty` z NVS tylko przy zimnym starcie/resecie, nie nadpisywać licznika RTC na każdym wybudzeniu z deep sleep, i zapisać zaktualizowany licznik NVS przy okresowym wybudzeniu timerem (np. raz na 300 s), przed powrotem do snu, wyłącznie gdy różni się od ostatniego zapisu. Nie zapisywać przy każdym szybkim wybudzeniu kontaktronem. Utrata zasilania może wtedy cofnąć NVS do ostatniego checkpointu, czyli w najgorszym razie o okres checkpointu; dokładny sposób rozróżnienia zimnego startu od zachowanego RTC wymaga implementacji.

### D2 — obrót między granicą okna a następnym timerem (wdrożono opcję 1)
- Szybka ścieżka GPIO zwiększa `rtc_biezaceObroty`, ale nie wyznacza nowego okna. `okno.odtworzStan()` i flush odbywają się dopiero przy pełnym starcie. Obrót po granicy 15-minutowego okna, przed kolejnym okresowym wybudzeniem, zostaje więc przypisany do poprzedniego okna.
- Przy obecnym interwale `CZAS_REKLAMY_S = 300` maksymalny czas błędnej atrybucji to prawie 300 s; liczba błędnie przypisanych obrotów równa jest liczbie obrotów w tym okresie. To nie usuwa ich z historii, ale opóźnia ich znacznik okna; bez danych o częstości obrotów nie da się podać liczby rekordów/obrotów. W stosunku do 900-sekundowego okna to do 1/3 długości okna.
- Opcja 1: ustawiać timer na wcześniejszy z terminów: następny okres reklamy i następna granica okna. Dokładniej przypisuje obroty, ale wymusza dodatkowe pełne wybudzenia, flush i BLE przy granicy, jeśli nie pokrywa się ona z timerem; zwiększa pobór energii i aktywność flash/BLE.
- Opcja 2: zapamiętać w RTC granicę/czas oraz licznik obrotów zliczonych po granicy i rozdzielić je przy pełnym wybudzeniu. Nie dodaje wybudzeń, więc nie zwiększa poboru energii z ich powodu, lecz wymaga poprawnego przechowywania czasu/zmiany okna oraz dodatkowego licznika, a nieprawidłowości czasu lub utrata RTC komplikują odzysk.

- Wybrano opcję 1: przy zsynchronizowanym czasie timer snu ustawiany jest na wcześniejszy termin — okres reklamy albo następną granicę okna. Może to dodać pełne wybudzenie i reklamę BLE przy granicy, zwiększając pobór energii.
- Deadline snu korzysta z monotonicznego licznika RTC, a pełne wybudzenie odtwarza czas ścienny z RTC i zapisanego punktu synchronizacji. Dzięki temu szybkie GPIO nie restartuje odliczania, a granica okna nie opiera się na nieaktualnym czasie odtworzonym z chwili poprzedniego snu.

### D3 — ESP32-C6: GPIO4, pull-up i czas od wybudzenia
- Dokumentacja [ESP-IDF Sleep Modes dla ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/system/sleep_modes.html) potwierdza, że źródła wybudzenia można łączyć. Sekcja GPIO deep-sleep mówi, że wybudzenie działa poziomem i dotyczy GPIO z domeny VDDPST1.
- W faktycznie zainstalowanym pakiecie Arduino ESP32 3.3.12 (`esp32c6-libs/3.3.12`) `soc_caps.h` podaje, że GPIO0–7 obsługują deep-sleep wakeup, więc GPIO4 jest obsługiwane. `esp_sleep.h` dokumentuje `esp_deep_sleep_enable_gpio_wakeup()`: API samo nie zmienia konfiguracji pinu, ale przy aktywnym `CONFIG_ESP_SLEEP_GPIO_ENABLE_INTERNAL_RESISTORS` (w lokalnym `sdkconfig` jest `y`) ustawia wewnętrzny pull-up/pull-down przed snem zgodnie z poziomem wybudzenia. Zatem w tym zbudowanym core pull-up dla GPIO4 jest zapewniany automatycznie dla trybu wybudzenia LOW; dodatkowe `rtc_gpio_*` ani jawne hold nie są wymagane dla tego mechanizmu. Nie należy mylić tego API z EXT1; dokumentacja EXT1 ma osobne zasady konfigurowania RTC IO/hold. Lokalny opis API zaleca zewnętrzny pull-up dla wybudzania poziomem LOW, więc przy długich przewodach/zakłóceniach sam wewnętrzny rezystor może nie dawać wystarczającej odporności elektrycznej.
- Nie wykonałem pomiaru czasu startu do odczytu pinu, bo nie ma tu płytki ani instrumentacji. W kodzie pierwsze `digitalRead(GPIO_KONTAKTRON)` jest po `setCpuFrequencyMhz(80)`, `Serial.begin(115200)`, `pinMode`, `esp_sleep_get_wakeup_cause()` i odczycie `gettimeofday()`. Szybka ścieżka wykonuje potem jawne `delay(30)` debounce przed drugim odczytem. Rzeczywista latencja od wyjścia z deep sleep do pierwszego odczytu obejmuje też ROM/boot i inicjalizację Arduino, których czasu nie da się rzetelnie wyliczyć z samego kodu.
- Potencjalne skrócenie bez zmiany zachowania: przenieść `Serial.begin()` za wczesny warunek szybkiej ścieżki (ta gałąź nie emituje logów); uzyskałoby się oszczędność czasu inicjalizacji portu, ale jej wielkość trzeba zmierzyć. Zmiana kolejności `setCpuFrequencyMhz()` wymagałaby osobnego pomiaru i oceny wpływu na timing.
- Źródła: [ESP-IDF Sleep Modes, ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/system/sleep_modes.html), [ESP-IDF GPIO & RTC GPIO, ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/peripherals/gpio.html), lokalne nagłówki i sdkconfig pakietu ESP32 Arduino 3.3.12 wskazane wyżej.