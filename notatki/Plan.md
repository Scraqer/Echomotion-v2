# Echomotionv2 — plan aplikacji webowej

## Problem i proponowane podejście

Rozwinąć istniejący panel `Index (1).html`, który już obsługuje BLE protokół v2, odczyt 15-minutowej historii, podstawowe statystyki, wykres i CSV. Zachować statyczne wdrożenie przez GitHub Pages oraz połączenie z kołem przez BLE. Dla iPhone/iPad użytkownik będzie otwierać stronę w Bluefy; zgodność połączenia trzeba zweryfikować na rzeczywistym urządzeniu.

Dane przechowywać lokalnie w IndexedDB, osobno dla każdego ID koła. Zachować synchronizację przyrostową po `seq`, dopisywać odebrane rekordy bez duplikatów i nie usuwać historii urządzenia. Dodać eksport/import JSON jako ręczną kopię bezpieczeństwa; logowanie, backend i automatyczny zapis do chmury są poza zakresem.

## Zadania

1. Zmapować obecny panel i protokół z firmware; ustalić selektory dla przeglądarek i sprawdzić dostępne lokalne testy.
2. Zastąpić nietrwałe/ograniczone `localStorage` dla rekordów IndexedDB z wersjonowaniem danych, obsługą odczytu/zapisu oraz obsługą błędów.
3. Utrzymać BLE odczyt INFO/HIST i synchronizację odporną na przerwanie; zapisywać ostatnią baterię i jej czas odczytu dla każdego koła.
4. Rozwinąć dashboard: historia, ostatnie odczyty, wykresy i zakresy czasu; wyliczać średnie obroty/min oraz szacowaną prędkość z obrotów i opcjonalnie ustawionej średnicy koła.
5. Dodać eksport/import JSON z walidacją i scalaniem po ID urządzenia oraz `seq`; zachować CSV i bezpieczne potwierdzenie czyszczenia lokalnej kopii.
6. Zweryfikować protokół i obliczenia testami, wykonać kontrolę ręczną w przeglądarce oraz dopisać zwięzłą instrukcję uruchomienia na GitHub Pages i Bluefy.

## Założenia i uwagi

- Jedno prywatne środowisko użytkownika, bez logowania i bez serwera.
- Bateria jest zapisywana tylko przy odebraniu INFO; aplikacja nie obiecuje pomiarów, kiedy iOS ją uśpi lub zamknie.
- Rekord co 15 minut to ok. 105 tys. rekordów na urządzenie przez 3 lata; JSON powinien zajmować rząd kilku–kilkunastu MB, zależnie od formatu i metadanych.
- Dane w IndexedDB są przypisane do przeglądarki/urządzenia i mogą zniknąć po wyczyszczeniu jej danych. Użytkownik wykonuje ręczne kopie JSON.
- GitHub Pages serwuje statyczną stronę przez HTTPS. Bluefy/BLE na iOS wymaga testu praktycznego; nie zakładać zgodności na podstawie Chrome/Android.
- Przed zmianami ponownie sprawdzić stan plików i zachować niezwiązane modyfikacje.
