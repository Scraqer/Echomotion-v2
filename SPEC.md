ROLA: Jesteś wykonawcą przebudowy firmware ESP32-C6 (FireBeetle 2,
Arduino core 3.x, NimBLE-Arduino). Planistą jest inny model; decyzje
są w tym prompcie. Nie wymyślaj własnej architektury, nie dodawaj
funkcji spoza listy. Pracuj fazami i po każdej zatrzymaj się na moje
"dalej". Jeśli widzisz błąd lub ryzyko poza zakresem, wpisz do
NOTATKI.md i NIE naprawiaj.

KONTEKST:
old/kolo.ino to licznik obrotów koła chomika: kontaktron GPIO4, deep
sleep z wybudzeniem GPIO, zliczanie w oknach 15 min, historia w
LittleFS, BLE, synchronizacja czasu z telefonu. Odbiorcą jest ZAWSZE
telefon (apka webowa, Web Bluetooth). Docelowo będzie kilka takich
płytek i kilka telefonów. Zasada: PŁYTKA JEST GŁUPIM DZIENNIKIEM.
Nie wie, kto co pobrał, i nie kasuje danych z powodu odczytu. Kursor
odczytu trzyma telefon.

ZACHOWANE Z ORYGINAŁU (bez zmian):
- UUID usługi, charakterystyki CZAS (WRITE, 4 B uint32 epoch UTC,
  wartości < 1700000000 ignorowane).
- Obrót liczony na zboczu LOW->HIGH, debounce 30 ms.
- Okna 15 min, obroty bez ważnego czasu czekają w liczniku okna
  i są przypisane do okna po synchronizacji.
- NVS: namespace "kolo", klucz "obroty". RTC_DATA_ATTR jak w oryginale.
- Callbacki BLE tylko ustawiają flagi volatile, praca w loop().

ZMIANY (protokół v3, wszystko little-endian, struct packed; format rekordów v2 pozostaje bez zmian):
1. Rekord historii (10 B): {uint32 seq; uint32 epoch; uint16 liczba}.
   seq rośnie o 1 od 1 i nigdy się nie powtarza. Dopisujemy do
   /historia.bin. Po odczycie NIC nie jest kasowane.
2. Przepełnienie (plik >= MAX_ROZMIAR_HISTORII): kompakcja, czyli
   usuń najstarszą połowę rekordów, zachowaj numery seq. Ostatni seq
   po pustym pliku musi przeżyć (klucz NVS "ostSeq", zapisywany tylko
   przy kompakcji/czyszczeniu). Przy starcie ostatni seq = seq ostatniego
   rekordu w pliku, a gdy plik pusty, wartość z NVS.
3. ID urządzenia: losowe uint32 (esp_random), generowane raz, zapisane
   w NVS ("idUrz"), nigdy nie zmieniane.
4. KOMENDA (WRITE) v3: 12 bajtów — magic 0x33564C42, od_seq i docelowy
   last_seq, uint32 little-endian. Płytka (w loop(), nie w callbacku)
   wysyła maksymalnie 64 rekordy od od_seq do last_seq, po czym znacznik
   strony seq=0xFFFFFFFF, epoch=najstarszy dostępny seq, liczba=rekordów
   w stronie. Telefon zapisuje i sprawdza stronę przed żądaniem następnej.
   Starszy klient może wysłać dotychczasowe 4 bajty od_seq; firmware
   odpowiada pełnym strumieniem zakończonym znacznikiem z epoch=liczba=0.
   Dotychczasowy mechanizm offsetu w NVS ("ostOffset") USUWAMY.
   Zasubskrybowanie HIST nie wysyła już automatycznie niczego.
5. Nowa charakterystyka INFO (READ): {uint8 wersja=3; uint32 id;
   uint32 ostatniSeq; uint32 licznikObrotow; uint8 bateriaProc;
   uint32 epochTeraz (0 jeśli czas niezsynchronizowany)}.
6. Reklama BLE: w danych producenta (company id 0xFFFF): wersja(1),
   id(4), ostatniSeq(4), licznikObrotow(4), bateriaProc(1). Dzięki temu
   telefon widzi stan bez łączenia. Nazwa urządzenia bez zmian.
7. Model snu:
   - Wybudzenie kontaktronem: tylko zlicz obrót w RTC (okno, licznik),
     BEZ uruchamiania BLE, bez zapisu do LittleFS, wróć do snu jak
     najszybciej (po debounce).
   - Po uruchomieniu BLE reklamuje stale, gdy nie ma połączenia; interwał
     reklamy wynosi 500 ms. Nie przechodź w deep sleep po zakończeniu okna
     reklamowania — w tym trybie nie ma przerwy reklamowej.
   - Po połączeniu pozostań aktywny; po 120 s bez aktywności GATT rozłącz
     klienta i natychmiast wróć do ciągłej reklamy. Nie usypiaj aktywnego
     połączenia.
   - Budżet średniego poboru wynosi 2,9–3,8 mA. Dopiero jeśli pomiar
     średniego poboru przekroczy ten budżet, rozważ fallback: reklama przez
     2 s co 15 s. Tego trybu teraz nie implementuj.
   - Flush okna do pliku: gdy okno się zamknęło, przed obsługą BLE i przed
     wysyłką historii (nie przy każdym wybudzeniu kontaktronem).
   - Sprawdź w dokumentacji ESP-IDF, czy timer i GPIO wakeup mogą być
     włączone naraz na ESP32-C6. Jeśli nie, napisz to i zaproponuj
     obejście, nie zgaduj.
8. Wersja protokołu = 3 w INFO i reklamie.

STRUKTURA:
firmware/
  kolo.ino            setup()/loop(), orkiestracja
  config.h            piny, UUID-y, stałe czasowe, wersja protokołu
  rekord.h            struct Rekord (10 B)
  OknoObrotow.h/.cpp  CZYSTA LOGIKA okien (czas i zapis wstrzykiwane)
  Debounce.h/.cpp     CZYSTA LOGIKA zbocza + debounce
  Dziennik.h/.cpp     CZYSTA LOGIKA: przydział seq, wybór rekordów
                      od od_seq, decyzja o kompakcji (zero Arduino)
  Historia.h/.cpp     LittleFS: dopisz, czytaj od seq, kompakcja
  Czas.h/.cpp         czasWazny(), ustawienie czasu, kopia w RTC
  BleSerwis.h/.cpp    NimBLE: serwer, charakterystyki, reklama, paczki
  Zasilanie.h/.cpp    bateria, deep sleep (GPIO + timer)
tests/
  test_okno.cpp, test_debounce.cpp, test_dziennik.cpp  (g++, bez Arduino)

ZASADY:
- Czysta logika nie includuje Arduino.h, NimBLE, LittleFS.
- Pliki max ~150 linii. Komentarze po polsku, nazwy jak w oryginale.
- Nie rób commitów, tylko edycje. Commity robię sam.

FAZY:
0. Audyt: NOTATKI.md (stany globalne: RTC/NVS/zwykłe, przepływ, ryzyka).
   Kodu nie ruszaj.
1. Czysta logika + testy hostowe. Testy m.in.: obrót bez czasu, potem
   sync; zmiana okna bez obrotów; obrót na granicy okna; debounce
   odrzuca szum < 30 ms; seq rośnie bez dziur; wybór od od_seq (w środku,
   na końcu, za końcem, starszy niż najstarszy); kompakcja zachowuje
   numery seq; seq po pustym pliku z NVS. Uruchom (g++) i pokaż wynik.
2. Historia, Czas, Zasilanie (poza snem). Kompilacja
   (arduino-cli compile, jeśli jest; jeśli nie, napisz, że nie możesz
   sprawdzić).
3. BleSerwis: charakterystyki KOMENDA/INFO/HIST, reklama z danymi.
4. Model snu i orkiestracja w kolo.ino.
5. Tabela: każdy punkt z ZACHOWANE i ZMIANY -> plik i linia.