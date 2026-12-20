# Echomotionv2 — plan aplikacji webowej

## Problem i proponowane podejście

Rozwijać panel `index.html`, który obsługuje BLE protokół v3, odczyt 15-minutowej historii, podstawowe statystyki, wykres i CSV. Zachować statyczne wdrożenie przez GitHub Pages oraz połączenie z kołem przez BLE. Dla iPhone/iPad użytkownik będzie otwierać stronę w Bluefy; zgodność połączenia trzeba zweryfikować na rzeczywistym urządzeniu.

Dane przechowywać lokalnie w IndexedDB, osobno dla każdego ID koła. Synchronizację przyrostową oprzeć na ciągłości `seq`, dopisywać odebrane rekordy bez duplikatów i nie usuwać historii urządzenia. Transfer ma być porcjowany i wznawialny: zapisywać odebrane porcje, wykrywać brakujące `seq`, wznawiać od pierwszego brakującego rekordu i oznaczać synchronizację jako kompletną dopiero po odebraniu znacznika końca oraz potwierdzeniu ciągłości dostępnych rekordów. Dodać eksport/import JSON jako ręczną kopię bezpieczeństwa; logowanie, backend i automatyczny zapis do chmury są poza zakresem.

## Zadania

1. **Ustalić kontrakt synchronizacji:** przed transferem pobrać z INFO docelowy `lastSeq`; synchronizować tylko rekordy dostępne na urządzeniu w chwili tego odczytu. Odczyt nie usuwa danych z urządzenia. Limit urządzenia pozostaje 10 000 rekordów z dotychczasową kompakcją najstarszej połowy.
2. **Ograniczyć RAM firmware:** czytać historię z LittleFS do jednego małego bufora o stałym rozmiarze; nie kopiować całej historii do RAM. Przy zbyt małym wolnym heap przerwać transfer z błędem, zachowując historię i możliwość wznowienia.
3. **Wprowadzić strony transferu z potwierdzeniem aplikacyjnym:** komenda wskazuje pierwszy żądany `seq`, a firmware wysyła ograniczoną stronę rekordów i znacznik końca strony. Aplikacja prosi o następną stronę dopiero po sprawdzeniu i trwałym zapisie poprzedniej strony w IndexedDB — to potwierdza postęp bez nowej charakterystyki ACK. Ustalić wersjonowanie/negocjację tak, by starsza aplikacja nie uznała końca strony za koniec całej historii; wdrażać zgodną aplikację i firmware.
4. **Zapewnić kompletność i wznowienie w aplikacji:** śledzić najwyższy ciągły, zapisany `seq`, nie najwyższy odebrany. Deduplikować po ID urządzenia i `seq`, wykrywać brakujące, powtórzone lub niepełne rekordy i żądać ponownie od pierwszej luki. Synchronizację uznać za pełną dopiero po zapisie wszystkich stron, ciągłości do docelowego `lastSeq` i poprawnym znaczniku końca. Po rozłączeniu zachować zapisane strony i wznowić od pierwszej brakującej.
5. **Jawnie obsłużyć utratę starszych rekordów:** jeśli urządzenie zacznie od `seq` większego niż żądany, bo wcześniejsze rekordy usunęła kompakcja, pokazać nieodwracalną lukę. Nie oznaczać brakujących, już usuniętych danych jako zsynchronizowanych.
6. **Dokończyć użyteczność aplikacji:** zapisywać baterię i czas odczytu, rozwinąć dashboard i zakresy czasu, zachować CSV oraz dodać walidowany eksport/import JSON i bezpieczne potwierdzenie czyszczenia. Skorygować tekst interfejsu o limicie 120 s.
7. **Zweryfikować przed wdrożeniem:** testować porcje/MTU, przerwania i wznowienie, zapis IndexedDB, kompakcję oraz luki w `seq`. Na płytce zmierzyć minimalny wolny heap, wykonać wiele pełnych synchronizacji i kompakcji oraz potwierdzić, że heap nie maleje z każdym przebiegiem. Sprawdzić także bezpieczne przerwanie przy niskim heap, rozłączenie i ponowne połączenie, a potem ręcznie Bluefy. Backend i serwer pozostają poza zakresem.

## Założenia i uwagi

- Scenariusz użycia: urządzenie zbiera dane o biegu chomika; użytkownik podchodzi z telefonem mniej więcej co 3 dni do tygodnia i synchronizuje historię. Telefon przechowuje długoterminowe lokalne archiwum; serwer może powstać później, ale nie jest częścią obecnego zakresu.
- Pamięć urządzenia ma limit pliku 100 000 bajtów, czyli nominalnie 10 000 rekordów po 10 bajtów. Przed przekroczeniem limitu firmware kompakcją usuwa najstarszą połowę rekordów, zachowując `seq`; nie usuwa całych 10 000 naraz. Przy maksymalnie 96 rekordach dziennie tygodniowa synchronizacja to do 672 rekordów, więc limit urządzenia wystarcza dla przyjętego trybu użycia. Prognoza około 105 000 rekordów przez 3 lata dotyczy archiwum telefonu, nie pamięci urządzenia.
- Transfer firmware czyta strony do bufora stałego zamiast kopiować całą historię do RAM. Przed transferem, wysyłką i kompakcją sprawdzany jest wolny heap oraz największy wolny blok; przy wyniku poniżej 16 KiB operacja zostaje przerwana bez usuwania źródłowej historii. Firmware loguje bieżący i minimalny heap. To ogranicza zużycie pamięci, ale nie dowodzi braku wycieku — wielokrotne transfery i kompakcję trzeba jeszcze sprawdzić na płytce.
- Implementacja ma pozostać prosta i czytelna: zmieniać tylko kod potrzebny do transferu, jego ochrony i testów; bez szerokiego refaktoru ani dodatkowych funkcji.
- Powiadomienia BLE nie potwierdzają na poziomie aplikacji, że telefon trwale zapisał każdą porcję. Dlatego ciągłość `seq`, znacznik końca i wznowienie od luki są wymagane; urządzenie nie kasuje rekordów po wysłaniu. Brakujących rekordów starszych niż najstarszy zachowany `seq` nie da się odzyskać i trzeba to jawnie zgłosić.
- Jedno prywatne środowisko użytkownika, bez logowania i bez serwera.
- Bateria jest zapisywana tylko przy odebraniu INFO; aplikacja nie obiecuje pomiarów, kiedy iOS ją uśpi lub zamknie.
- Przy 96 rekordach dziennie telefon może przechowywać ok. 105 tys. rekordów dla jednego koła przez 3 lata; JSON powinien zajmować rząd kilku–kilkunastu MB, zależnie od formatu i metadanych.
- Dane w IndexedDB są przypisane do przeglądarki/urządzenia i mogą zniknąć po wyczyszczeniu jej danych. Użytkownik wykonuje ręczne kopie JSON.
- GitHub Pages serwuje statyczną stronę przez HTTPS. Bluefy/BLE na iOS wymaga testu praktycznego; nie zakładać zgodności na podstawie Chrome/Android.
- Po połączeniu urządzenie rozłącza klienta po 120 sekundach bez aktywności GATT. Aplikacja odświeżająca INFO co 2,5 sekundy lub odbierająca porcje historii utrzymuje aktywność; tekst interfejsu nie może opisywać tego jako limitu długości połączenia.
- Gdy urządzenie nie jest połączone, BLE reklamuje stale z interwałem 500 ms; nie usypia się po zakończeniu okna reklamowania. Budżet średniego poboru to 2,9–3,8 mA. Reklamę przez 2 s co 15 s można rozważyć dopiero, gdy pomiar przekroczy ten budżet; nie jest to obecnie wdrożone.
- Przed zmianami ponownie sprawdzić stan plików i zachować niezwiązane modyfikacje.
