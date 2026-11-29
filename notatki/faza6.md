# Faza 6 — rejestr wykonanych zmian

Ten dokument zawiera pełny rejestr zmian wykonanych w Fazach A–E oraz analiz
z Fazy D. Faza F nie została jeszcze wykonana. Nie utworzono commitów.

## Faza A — transfer historii

### Zmieniony plik
- `firmware/kolo/BleSerwisTransfer.cpp`

### Wykonane
- Po pobraniu komendy transferu każda zakończona próba, udana lub nieudana,
  kończy się wywołaniem `skonsumujKomende()`. Nie ma komendy, która po błędzie
  pozostałaby aktywna i uruchamiała transfer od nowa w każdej iteracji `loop()`.
- Rekord końca `{0xFFFFFFFF, 0, 0}` jest wysyłany tylko po poprawnym wysłaniu
  wszystkich rekordów. Przy błędzie nie wysyłam terminatora, aby telefon nie
  uznał niekompletnego transferu za zakończony. Ponowienie wymaga nowej komendy
  od telefonu.
- Dodano `esp_task_wdt_reset()` podczas iterowania rekordów oraz przed próbami
  `notify`. Po każdym udanym `notify` aktualizowane jest
  `ostatniaAktywnoscMs`.
- Nie zmieniano formatu ani rozmiaru paczek.

### A3 — sprawdzenie bez sprzętu
- Bez sprzętu można przetestować scenariusze za pomocą atrap NimBLE i historii:
  błąd `czytajOdSeq`, MTU <= 3, brak subskrypcji, nieudane trzy próby notify
  oraz udany transfer. Po każdej zakończonej próbie sprawdzić, że komenda
  została skonsumowana, błąd nie wysłał terminatora, a nowa komenda umożliwia
  kolejną próbę. Przy notify sprawdzić także reset watchdog i aktualizację
  `ostatniaAktywnoscMs` po sukcesie.
- Weryfikacja przebiegu: skompilowano firmware poleceniem
  `arduino-cli compile --fqbn esp32:esp32:dfrobot_firebeetle2_esp32c6 firmware\kolo`.
  Wynik kompilacji był poprawny: 755902 B programu, 23264 B zmiennych globalnych.
- Nie uruchomiono symulacji/atrap; opis bezsprzętowej weryfikacji jest
  scenariuszem ręcznym, nie wynikiem przeprowadzonego testu.

## Faza B — inicjalizacja i setup

### Zmienione pliki
- `firmware/kolo/kolo.ino`
- `notatki/Notatki.md`

### Wykonane
- `flushZamknieteOkna()` przyjmuje parametr `aktualizujBle`. Wywołanie
  `flushZamknieteOkna(false)` przed inicjalizacją BLE zapisuje zamknięte okna,
  ale nie aktualizuje INFO ani reklamy. Po udanym `bleSerwis.inicjalizuj()`
  nadal wykonywane jest `aktualizujDaneBle()`.
- Wynik `bleSerwis.inicjalizuj()` jest sprawdzany. Przy błędzie firmware
  zapisuje stan do RTC, konfiguruje wakeup timerem i GPIO, loguje błąd i
  rozpoczyna deep sleep.
- Przy błędzie `historia.begin()` stan jest odtwarzany/zapisywany do RTC,
  konfigurowane są wakeupy timerem i GPIO, a urządzenie przechodzi w deep
  sleep zamiast czekać w `delay(1000)`.
- Pełny start ma debounce `delay(30)` przed odczytem GPIO. Obrót LOW→HIGH
  jest zliczany niezależnie od przyczyny wybudzenia.
- Obsługa nowego czasu w `loop()` używa `bleSerwis.pobierzNowyCzas()`, które
  pobiera epoch i czyści flagę w sekcji krytycznej.
- W `notatki/Notatki.md` zapisano ryzyko poza zakresem: błąd
  `historia.pobierzInicjalnySeq()` w setup nadal może prowadzić do oczekiwania
  w pętli z `delay(1000)`. Tego przypadku nie naprawiano.

### Weryfikacja
- Kompilacja Arduino CLI zakończona powodzeniem; po końcowej poprawce Fazy B:
  756164 B programu i 23264 B zmiennych globalnych.
- Testów hostowych nie uruchamiano; faza nie zmieniała czystej logiki.

## Faza C — walidacja historii

### Zmienione pliki
- `firmware/kolo/HistoriaKompakcja.cpp`
- `firmware/kolo/Historia.cpp`
- `notatki/Notatki.md`

### Wykonane
- Usunięto błędny warunek z `sprawdzSekwencje()`, który odrzucał niektóre
  pliki z końcowym fragmentem bajtów. Walidacja sprawdza pełne rekordy;
  obcięty ogon obsługuje `naprawUcietyPlik()`.
- W `Historia::begin()` najpierw wykonywane jest `naprawUcietyPlik()`, potem
  `sprawdzSekwencje()`.
- Nie implementowano automatycznej obsługi dziury/uszkodzonej historii (C2)
  ani odzyskiwania zamkniętych rekordów po błędzie zapisu (C3).
- W `notatki/Notatki.md` opisano dwie opcje C2: kwarantannę
  `/historia.bin` jako `/historia.bad` z zachowaniem `ostSeq`, albo obecne
  zachowanie, wraz ze skutkami dla kursora/wykrywania luki przez telefon.
- W `notatki/Notatki.md` opisano C3: okno jest już zamknięte i jego obroty
  usunięte z bieżącego licznika, gdy zapis rekordu może jeszcze zawieść.
  Minimalna propozycja to przechowywanie niezapisanego sufiksu rekordów w RAM/RTC
  i ponawianie zapisu z zachowaniem poprawnej numeracji `seq`.

### Weryfikacja
- Kompilacja Arduino CLI zakończona powodzeniem: 756154 B programu,
  23264 B zmiennych globalnych.
- Testów hostowych nie uruchamiano; zmiana dotyczy warstwy LittleFS/Historia,
  a nie czystej logiki.

## Faza D — analiza, bez zmian w kodzie

### D1 — oryginalny NVS `kolo/obroty`
- W `old/kolo.ino` całkowity licznik jest zapisywany jako `int` pod kluczem
  `obroty` w namespace `kolo`; odczyt następuje przy zimnym starcie/resecie,
  nie przy zwykłym wybudzeniu z GPIO deep sleep.
- Zapis do NVS następuje przed snem po bezczynności i tylko wtedy, gdy licznik
  różni się od `zapisanyWNVS`. Obrót zmienia RTC, nie powoduje natychmiastowego
  zapisu do flash. Dzięki temu licznik przeżywa utratę zasilania od ostatniego
  checkpointu, a flash nie jest zapisywany przy każdym obrocie.
- Minimalna propozycja dla nowego modelu: odczyt przy zimnym starcie i zapis
  zmienionej wartości przy okresowym wybudzeniu timerem, nie przy szybkich
  wybudzeniach kontaktronem. Utrata zasilania może utracić zmiany od ostatniego
  checkpointu; sposób rozpoznania zimnego startu wymaga decyzji/implementacji.

### D2 — obrót na granicy okna podczas szybkich wybudzeń
- Szybka ścieżka zwiększa licznik RTC, ale nie aktualizuje numeru okna.
  Obrót po granicy 15-minutowego okna może więc trafić do starego okna aż do
  następnego pełnego wybudzenia.
- Przy timerze 300 s maksymalna błędna atrybucja trwa prawie 300 s, czyli do
  1/3 długości okna 900 s. Liczba obrotów zależy od rzeczywistej aktywności.
- Opcja 1: timer na wcześniejszy z terminów — następnej reklamy i granicy
  okna. Poprawia przypisanie, lecz dodatkowe wybudzenia zwiększają pobór energii
  oraz liczbę pełnych startów/BLE.
- Opcja 2: zapisać w RTC czas/granicę i osobny licznik obrotów po granicy,
  a rozdzielić je przy pełnym wybudzeniu. Nie dodaje wybudzeń, ale komplikuje
  stan RTC i odzysk po utracie/nieprawidłowym czasie.
- Żadnej z opcji nie implementowano; wymagana decyzja.

### D3 — GPIO4 i latencja
- Dokumentacja ESP-IDF dla ESP32-C6 potwierdza łączenie źródeł wybudzenia
  oraz wybudzenie GPIO poziomem. Zainstalowany Arduino core 3.3.12 ma w
  `soc_caps.h` maskę wakeup GPIO0–7, obejmującą GPIO4.
- W tym core `CONFIG_ESP_SLEEP_GPIO_ENABLE_INTERNAL_RESISTORS=y`; komentarz
  `esp_sleep.h` potwierdza automatyczne ustawienie wewnętrznego pull-up/down
  przez `esp_deep_sleep_enable_gpio_wakeup()` przed snem. Dla tej konfiguracji
  dodatkowe `rtc_gpio_*`/hold nie są wymagane. ESP-IDF zaleca zewnętrzny
  pull-up dla wybudzania poziomem LOW; przy przewodach/zakłóceniach sam
  wewnętrzny rezystor może nie wystarczyć.
- Nie mierzono czasu od wyjścia z deep sleep do odczytu GPIO — brak pomiaru
  na płytce. W kodzie odczyt następuje po zmianie częstotliwości CPU,
  `Serial.begin()`, `pinMode()` i sprawdzeniu czasu/przyczyny wake. Następnie
  szybka ścieżka wykonuje debounce 30 ms. Przeniesienie `Serial.begin()` za
  tę ścieżkę może skrócić start, ale zysk musi zostać zmierzony.
- Źródła i bardziej szczegółowy opis zapisano w `notatki/Notatki.md`:
  dokumentacja [ESP-IDF Sleep Modes dla ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/system/sleep_modes.html),
  [ESP-IDF GPIO & RTC GPIO dla ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/peripherals/gpio.html)
  oraz nagłówki/sdkconfig lokalnego core Arduino 3.3.12.

## Faza E — struktura i reklama

### Zmienione/utworzone pliki
- `firmware/kolo/kolo.ino`
- `firmware/kolo/Zasilanie.h`
- `firmware/kolo/Zasilanie.cpp`
- `firmware/kolo/Czas.cpp`
- `firmware/kolo/KoloOperacje.h` — nowy plik
- `firmware/kolo/KoloOperacje.cpp` — nowy plik
- `firmware/kolo/BleSerwis.h`
- `firmware/kolo/BleSerwis.cpp`
- `firmware/kolo/BleSerwisInfo.cpp`

### Wykonane
- Przeniesiono z `kolo.ino` do `Zasilanie` obsługę terminu okresowego,
  szybkiej ścieżki GPIO oraz konfigurację timer/GPIO deep sleep i wejście
  w deep sleep. `kolo.ino` wywołuje teraz metody zasilania.
- Aby utrzymać `kolo.ino` jako orkiestrację o długości około 150 linii,
  wydzielono globalne obiekty/stan RTC oraz operacje aktualizacji BLE,
  flush/zapisu rekordów i kopiowania stanu do RTC do nowego modułu
  `KoloOperacje.h/.cpp`. `kolo.ino` ma 120 linii.
- Usunięto `rtc_epochPrzedSnem` z `kolo.ino`; kopia epoch pozostaje w RTC
  wewnątrz `Czas.cpp`. Zapis i odtworzenie są wywoływane jako
  `Czas::zapiszKopieRTC()` i `Czas::odtworzZKopiiRTC()`.
- Obiekt zasilania zmieniono na `Zasilanie zasilanie;`, korzystający
  z domyślnego `GPIO_BATERII`.
- Dodano w `BleSerwis` stan czasu ostatniej udanej aktualizacji reklamy.
  Ponowna aktualizacja jest ograniczona do jednej na sekundę; pierwsze
  uruchomienie nadal odbywa się natychmiast. Format manufacturer data/nazwa
  reklamy nie zostały zmienione.

### Weryfikacja
- Kompilacja Arduino CLI zakończona powodzeniem: 756460 B programu,
  23264 B zmiennych globalnych.
- `kolo.ino`: 120 linii. Hostowych testów nie uruchamiano, ponieważ Faza E
  nie zmienia czystej logiki.

## Zmienione pliki — pełny indeks

- `firmware/kolo/BleSerwisTransfer.cpp` — A1/A2, komendy i watchdog transferu.
- `firmware/kolo/kolo.ino` — B1–B4 oraz wydzielenie odpowiedzialności w E1/E2.
- `firmware/kolo/HistoriaKompakcja.cpp` — C1, walidacja pełnych rekordów.
- `firmware/kolo/Historia.cpp` — C1, kolejność naprawy i walidacji.
- `firmware/kolo/Zasilanie.h/.cpp` — E1/E3, API baterii i obsługa snu.
- `firmware/kolo/Czas.cpp` — E2, jedyna kopia epoch w RTC.
- `firmware/kolo/KoloOperacje.h/.cpp` — nowe pliki; przeniesione operacje
  aplikacyjne i globalny stan potrzebny do orkiestracji.
- `firmware/kolo/BleSerwis.h/.cpp` i `BleSerwisInfo.cpp` — E4, limit
  częstotliwości aktualizacji reklamy.
- `notatki/Notatki.md` — ryzyko poza zakresem B, propozycje C2/C3 oraz
  szczegółowa analiza D1–D3.
- `notatki/faza6.md` — ten pełny rejestr wykonanych zmian i walidacji.

## Pozostałe

- Faza F (uruchomienie wszystkich testów hostowych, końcowa tabela zgodności
  SPEC i podsumowanie całości) nie została wykonana.
- Nie wykonano testów na sprzęcie ani pomiarów latencji GPIO/deep sleep.
- Nie implementowano decyzji C2, C3, D1 ani D2; zostały opisane do decyzji.
