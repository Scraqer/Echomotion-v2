Zbuduj aplikację webową dla firmware Echomotionv2. Zanim zmienisz kod, zapoznaj się z firmware/kolo/config.h, rekord.h, BleSerwis*.cpp, Historia.cpp i OknoObrotow.cpp. Istniejący Index (1).html pokazuje sposób łączenia BLE, dekodowania INFO/HIST, synchronizacji historii, statystyk i wykresów — wykorzystaj go jako inspirację, ale nie zakładaj, że wszystkie jego opisy czasu reklamowania są aktualne.

## Połączenie BLE
- Nazwa urządzenia: „Kolo-Chomika” (filtr nazwy może używać prefiksu „Kolo”).
- UUID usługi: 4fafc201-1fb5-459e-8fcc-c5c9c331914b
- UUID charakterystyk:
  - CZAS, WRITE: beb5483e-36e1-4688-b7f5-ea07361b26a9
  - HIST, NOTIFY: beb5483e-36e1-4688-b7f5-ea07361b26aa
  - KOMENDA, WRITE: beb5483e-36e1-4688-b7f5-ea07361b26ab
  - INFO, READ: beb5483e-36e1-4688-b7f5-ea07361b26ac
- Protokół v2. Liczby wielobajtowe są unsigned i little-endian. Struktury są spakowane — bez paddingu.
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

Koniec transferu to rekord 10-bajtowy z seq = 0xFFFFFFFF (pozostałe pola są zerowe). To znacznik końca, nie rekord danych. Powiadomienia mogą być podzielone według MTU.

## Żądanie historii i synchronizacja
KOMENDA przyjmuje dokładnie 4 bajty: odSeq jako uint32 little-endian.
- odSeq=0: poproś o całą dostępną historię.
- Synchronizacja przyrostowa: poproś od ostatniego lokalnie zapisanego seq + 1.
- Czekaj na znacznik końca przed uznaniem transferu za kompletny.
- Zapisuj otrzymane rekordy po ID urządzenia i seq, deduplikując po tej parze.
- Zapisuj również częściowy transfer przed ponowieniem po rozłączeniu.
- Porównaj żądany odSeq z pierwszym odebranym seq. Jeśli urządzenie zaczęło później, zgłoś brak starszej historii i nie udawaj, że została pobrana.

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

Firmware reklamuje przez około 4 sekundy co około 300 sekund (5 minut), a po połączeniu może zasnąć po 30 sekundach bezczynności. Stara aplikacja zawiera wskazówkę o około 35 sekundach — zweryfikuj zachowanie względem firmware/config.h, nie kopiuj tej wartości. Aplikacja webowa nie może obiecać pracy BLE w tle po uśpieniu lub zamknięciu przez iOS; przetestuj rzeczywiste połączenie w Bluefy.

Dane aplikacji zapisuj lokalnie w IndexedDB, osobno dla każdego ID koła. Dodaj ręczny eksport/import JSON jako kopię zapasową, waliduj import i scalaj rekordy po ID urządzenia + seq. Nie wymagaj logowania ani serwera; strona będzie hostowana statycznie przez GitHub Pages (HTTPS).