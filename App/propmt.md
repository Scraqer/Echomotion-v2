Zbuduj aplikację webową dla firmware Echomotionv2. Zanim zmienisz kod, zapoznaj się z firmware/kolo/config.h, rekord.h, BleSerwis*.cpp, Historia.cpp i OknoObrotow.cpp. App/index.html jest aktualnym panelem BLE; korzystaj z jego połączenia, dekodowania INFO/HIST, synchronizacji, statystyk i wykresów.

## Połączenie BLE
- Nazwa urządzenia: „Kolo-Chomika” (filtr nazwy może używać prefiksu „Kolo”).
- UUID usługi: 4fafc201-1fb5-459e-8fcc-c5c9c331914b
- UUID charakterystyk:
  - CZAS, WRITE: beb5483e-36e1-4688-b7f5-ea07361b26a9
  - HIST, NOTIFY: beb5483e-36e1-4688-b7f5-ea07361b26aa
  - KOMENDA, WRITE: beb5483e-36e1-4688-b7f5-ea07361b26ab
  - INFO, READ: beb5483e-36e1-4688-b7f5-ea07361b26ac
- Protokół v3. Liczby wielobajtowe są unsigned i little-endian. Struktury są spakowane — bez paddingu. Rekordy INFO i HIST zachowują dotychczasowy format.
- Wykonuj operacje GATT sekwencyjnie. Najpierw włącz NOTIFY dla HIST, dopiero potem wyślij komendę pobrania historii.

## INFO — READ, dokładnie 18 bajtów
Dekoduj przez DataView z littleEndian=true:
- offset 0: wersja protokołu, uint8
- offset 1: ID koła, uint32
- offset 5: ostatni numer seq na urządzeniu, uint32
- offset 9: łączny licznik obrotów urządzenia, uint32
- offset 13: bateria w procentach, uint8
- offset 14: aktualny czas urządzenia jako Unix epoch w sekundach, uint32; 0 oznacza brak synchronizacji czasu

Sprawdź wersję protokołu. Używaj ID urządzenia, nie samej nazwy, do rozdzielania danych w lokalnej bazie. Baterię zapisuj jako ostatni odczyt wraz z lokalnym czasem odebrania, bo INFO nie zawiera czasu pomiaru baterii. Procent jest szacunkiem wyliczanym przez firmware z napięcia, a nie osobnym odczytem procentowym z baterii.

## HIST — NOTIFY, rekordy po 10 bajtów
Jedna paczka może zawierać wiele rekordów; nie zakładaj jednego NOTIFY na rekord ani stałej liczby rekordów na paczkę. Parsuj kolejne bloki po 10 bajtów:
- offset 0: seq, uint32
- offset 4: epoch początku okna, uint32 sekund UTC
- offset 8: liczba obrotów w tym oknie, uint16

Okno trwa 900 sekund (15 minut), a epoch rekordu to początek okna zaokrąglony w dół do granicy 15-minutowej UTC. Firmware zapisuje rekordy tylko dla okien z obrotami; brak rekordu nie zawsze oznacza potwierdzone zero. Nie twórz fałszywych rekordów zerowych. Jeśli kilka rekordów ma ten sam epoch, zsumuj ich obroty — firmware może rozdzielić bardzo dużą liczbę obrotów na rekordy uint16.

Koniec strony to rekord 10-bajtowy z seq = 0xFFFFFFFF; epoch zawiera najstarszy dostępny seq, a count liczbę rekordów w stronie. To znacznik, nie rekord danych. Strona ma maksymalnie 64 rekordy. Powiadomienia mogą zawierać wiele rekordów, zależnie od MTU.

## Żądanie historii i synchronizacja
KOMENDA v3 ma 12 bajtów: magic `0x33564C42` uint32, odSeq uint32 i docelowy lastSeq uint32, wszystko little-endian. Odczytaj docelowy lastSeq z INFO przed synchronizacją. Po odebraniu strony sprawdź liczbę i ciągłość rekordów, zapisz ją w IndexedDB, a następnie wyślij kolejną KOMENDĘ z odSeq równym pierwszemu brakującemu seq. To żądanie następnej strony potwierdza zapis poprzedniej. Powtarzaj stronę po timeoutcie; wznowienie po rozłączeniu zaczyna się od pierwszego niezapisanego seq. Synchronizację uznaj za kompletną dopiero po ciągłości do docelowego lastSeq i poprawnym znaczniku końca.

Starsze aplikacje mogą wysłać dotychczasowe 4 bajty odSeq; firmware zachowuje dla nich pełny strumień ze znacznikiem końca o epoch=count=0. Aplikacja v3 ma wymagać INFO v3 do synchronizacji stronicowanej.

Seq rośnie od 1 i nie jest ponownie numerowany przy kompakcji. Urządzenie nie kasuje historii po odczycie, ale przy zapełnieniu usuwa najstarszą połowę rekordów. Klient przechowuje kursor synchronizacji. Ostatni seq w INFO i suma obrotów są stanem urządzenia, nie wyliczaj ich z lokalnej historii — lokalna historia może być niepełna lub starsze rekordy mogły zostać skompaktowane.

## CZAS — WRITE, 4 bajty
Zapisz Unix epoch UTC w sekundach jako uint32 little-endian. Firmware akceptuje wartości od 1700000000; przy poprawnym czasie okna są przypisywane do 15-minutowych granic UTC. Nie wysyłaj milisekund.

## Interpretacja i widoki
- Wyświetlaj epoch w lokalnej strefie użytkownika, ale zachowuj oryginalny czas UTC.
- Dla pełnego, 15-minutowego okna średnia liczba obrotów/min = liczba_obrotów / 15.
- Jeśli użytkownik poda średnicę koła D w metrach, szacowana średnia prędkość liniowa w km/h = liczba_obrotów × π × D / 900 × 3,6. Bez średnicy pokazuj RPM, ale nie wymyślaj km/h. Z 15-minutowego agregatu nie da się odtworzyć prędkości chwilowej.
- Łączny licznik z INFO służy do pokazania stanu całkowitego urządzenia; rekordy HIST służą do wykresów i statystyk przedziałowych.
- Wykresy godzinowe/dzienne sumują rekordy po czasie. Rozróżniaj brak danych od potwierdzonej aktywności zerowej.

## Reklama i ograniczenia
Reklama producenta ma Company ID 0xFFFF, po którym znajduje się 14 bajtów:
wersja uint8, ID uint32, ostatniSeq uint32, licznikObrotów uint32, bateria uint8 — wszystkie pola wielobajtowe little-endian. Nie ma tam epoch ani historii; to tylko skrócony stan urządzenia. Używaj tego odczytu tylko jeśli Bluefy udostępnia skanowanie danych producenta; do pobrania historii potrzebne jest połączenie GATT.

Firmware reklamuje stale, gdy nie ma połączenia, z interwałem 500 ms. Po połączeniu rozłącza klienta po 120 sekundach bez aktywności GATT i wraca do ciągłej reklamy. Fallback 2 s reklamy co 15 s jest tylko do rozważenia, jeśli pomiar średniego poboru przekroczy budżet 2,9–3,8 mA; nie zakładaj, że jest wdrożony. Aplikacja webowa nie może obiecać pracy BLE w tle po uśpieniu lub zamknięciu przez iOS; przetestuj rzeczywiste połączenie w Bluefy.

Dane aplikacji zapisuj lokalnie w IndexedDB, osobno dla każdego ID koła. Dodaj ręczny eksport/import JSON jako kopię zapasową, waliduj import i scalaj rekordy po ID urządzenia + seq. Nie wymagaj logowania ani serwera; strona będzie hostowana statycznie przez GitHub Pages (HTTPS).