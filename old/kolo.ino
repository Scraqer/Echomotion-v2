#include <NimBLEDevice.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <LittleFS.h>
#include <time.h>
#include <sys/time.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"

// UUID usługi i charakterystyk BLE
#define SERVICE_UUID              "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID       "beb5483e-36e1-4688-b7f5-ea07361b26a8" // Live data
#define CHARAKTERYSTYKA_CZAS_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a9" // WRITE: Sync czasu
#define CHARAKTERYSTYKA_HIST_UUID "beb5483e-36e1-4688-b7f5-ea07361b26aa" // NOTIFY: Historia

// Piny płytki FireBeetle 2 ESP32-C6
#define LED_PIN      15
#define REED_PIN     4
#define BATTERY_PIN  0

#define SCIEZKA_HISTORII "/historia.bin"
const uint32_t BUCKET_SECONDS = 15UL * 60UL;
const uint32_t MIN_WAZNY_EPOCH = 1700000000UL;   // czas wcześniejszy niż ~2023 traktujemy jako niezsynchronizowany
const size_t   MAX_ROZMIAR_HISTORII = 100000;    // zabezpieczenie przed zapełnieniem flasha

#pragma pack(push, 1)
struct Rekord {
  uint32_t epoch;   // Czas UTC początku okna
  uint16_t liczba;  // Liczba obrotów w oknie (może być kilka rekordów z tym samym epoch - telefon je sumuje)
};
#pragma pack(pop)

NimBLECharacteristic *pCharacteristic;
NimBLECharacteristic *pCzasCharacteristic;
NimBLECharacteristic *pHistoriaCharacteristic;
NimBLEServer *pServer;

volatile bool czyPolaczony = false;
volatile bool czyHistSubskrybowana = false;
uint16_t polaczonyHandle = 0;
volatile bool trzebaWyslacHistorie = false;

// Synchronizacja czasu zgłoszona z callbacku BLE, obsługiwana w loop()
volatile bool czekaSyncCzasu = false;
volatile uint32_t oczekujacyEpoch = 0;

// Dane w pamięci RTC przeżywające Deep Sleep
RTC_DATA_ATTR int licznikObrotow = 0;
RTC_DATA_ATTR int ostatnioWyslaneObroty = -1;
RTC_DATA_ATTR uint32_t biezacyPoczatekBucket = 0;
RTC_DATA_ATTR uint16_t biezacyLicznikBucket = 0;
RTC_DATA_ATTR int stanPrzedSnem = HIGH;       // stan kontaktronu w chwili uśnięcia
RTC_DATA_ATTR uint32_t epochPrzedSnem = 0;    // zapasowa kopia czasu
RTC_DATA_ATTR int zapisanyWNVS = -1;          // ostatnia wartość licznika zapisana do NVS

int laststate = HIGH;
unsigned long ostatniObrot = 0;
const unsigned long DEBOUNCE_MS = 30;

unsigned long ostatniaWysylka = 0;
const unsigned long INTERWAL_WYSYLKI_MS = 3000;

volatile unsigned long ostatniaAktywnosc = 0;
const unsigned long CZAS_BEZCZYNNOSCI_MS = 30000;

const int LICZBA_PROBEK_ADC = 16;

Preferences preferencje;
#define NVS_NAMESPACE       "kolo"
#define NVS_KLUCZ           "obroty"
#define NVS_KLUCZ_OFFSET    "ostOffset"

#define WDT_TIMEOUT_S 15

// --- NVS ---
void zapiszDoNVS(int wartosc) {
  preferencje.begin(NVS_NAMESPACE, false);
  preferencje.putInt(NVS_KLUCZ, wartosc);
  preferencje.end();
}

int wczytajZNVS() {
  preferencje.begin(NVS_NAMESPACE, true);
  int wartosc = preferencje.getInt(NVS_KLUCZ, 0);
  preferencje.end();
  return wartosc;
}

void zapiszOffsetHistorii(uint32_t offset) {
  preferencje.begin(NVS_NAMESPACE, false);
  preferencje.putUInt(NVS_KLUCZ_OFFSET, offset);
  preferencje.end();
}

uint32_t wczytajOffsetHistorii() {
  preferencje.begin(NVS_NAMESPACE, true);
  uint32_t wartosc = preferencje.getUInt(NVS_KLUCZ_OFFSET, 0);
  preferencje.end();
  return wartosc;
}

// --- Czas i okna ---
bool czasWazny() {
  return (uint32_t)time(nullptr) > MIN_WAZNY_EPOCH;
}

uint32_t poczatekBucketa(time_t t) {
  return (uint32_t)((t / BUCKET_SECONDS) * BUCKET_SECONDS);
}

void zapiszRekordHistorii(uint32_t epoch, uint16_t liczba) {
  File f = LittleFS.open(SCIEZKA_HISTORII, "a");
  if (!f) return;
  if (f.size() >= MAX_ROZMIAR_HISTORII) { f.close(); return; }
  Rekord r = { epoch, liczba };
  f.write((const uint8_t*)&r, sizeof(Rekord));
  f.close();
}

void flushBucket() {
  if (biezacyLicznikBucket > 0 && biezacyPoczatekBucket != 0) {
    zapiszRekordHistorii(biezacyPoczatekBucket, biezacyLicznikBucket);
    biezacyLicznikBucket = 0;
  }
}

// Pilnuje, żeby obroty trafiały do właściwego okna 15 min
void sprawdzOkno() {
  if (!czasWazny()) return;  // bez czasu obroty czekają w liczniku okna
  uint32_t poczatek = poczatekBucketa(time(nullptr));
  if (biezacyPoczatekBucket == 0) {
    biezacyPoczatekBucket = poczatek;   // przejmuje obroty zliczone przed synchronizacją
  } else if (poczatek != biezacyPoczatekBucket) {
    flushBucket();                      // zapis starego okna
    biezacyPoczatekBucket = poczatek;
  }
}

void zliczObrot() {
  sprawdzOkno();                        // najpierw okno, potem obrót
  licznikObrotow++;
  biezacyLicznikBucket++;
  ostatniaAktywnosc = millis();
}

void zastosujSynchronizacjeCzasu(uint32_t epoch) {
  if (epoch < MIN_WAZNY_EPOCH) return;  // ignoruj śmieci
  struct timeval tv;
  tv.tv_sec = (time_t)epoch;
  tv.tv_usec = 0;
  settimeofday(&tv, NULL);

  sprawdzOkno();                        // domknie stare okno, jeśli czas się zmienił
  ostatniaAktywnosc = millis();
  trzebaWyslacHistorie = true;
}

// --- Wysyłka historii ---
bool wyslijPaczke(uint8_t* dane, size_t dlugosc) {
  for (int proba = 0; proba < 3; proba++) {
    pHistoriaCharacteristic->setValue(dane, dlugosc);
    if (pHistoriaCharacteristic->notify()) {
      delay(20);
      return true;
    }
    delay(50);
  }
  return false;
}

void wyslijHistorie() {
  uint32_t offset = wczytajOffsetHistorii();

  uint16_t mtu = 23;
  if (pServer != nullptr) {
    uint16_t negocjowane = pServer->getPeerMTU(polaczonyHandle);
    if (negocjowane > 0) mtu = negocjowane;
  }
  int rekordowNaPaczke = (mtu - 3) / (int)sizeof(Rekord);
  if (rekordowNaPaczke < 1) rekordowNaPaczke = 1;
  if (rekordowNaPaczke > 38) rekordowNaPaczke = 38;

  bool blad = false;
  size_t rozmiar = 0;

  File f = LittleFS.open(SCIEZKA_HISTORII, "r");
  if (f) {
    rozmiar = f.size();
    if (offset > rozmiar) offset = 0;            // plik był czyszczony
    offset -= offset % sizeof(Rekord);           // wyrównanie do rekordu
    f.seek(offset);

    uint8_t bufor[240];
    int wBuforze = 0;

    while (f.available() >= (int)sizeof(Rekord)) {
      esp_task_wdt_reset();
      if (f.read(bufor + wBuforze * sizeof(Rekord), sizeof(Rekord)) != sizeof(Rekord)) break;
      wBuforze++;

      if (wBuforze >= rekordowNaPaczke) {
        if (!wyslijPaczke(bufor, wBuforze * sizeof(Rekord))) { blad = true; break; }
        offset += wBuforze * sizeof(Rekord);     // offset rośnie tylko po udanej wysyłce
        wBuforze = 0;
      }
    }

    if (!blad && wBuforze > 0) {
      if (wyslijPaczke(bufor, wBuforze * sizeof(Rekord))) offset += wBuforze * sizeof(Rekord);
      else blad = true;
    }
    f.close();
  }

  if (!blad) {
    Rekord eof = { 0, 0 };                        // znacznik końca transferu
    pHistoriaCharacteristic->setValue((uint8_t*)&eof, sizeof(Rekord));
    pHistoriaCharacteristic->notify();
  }

  zapiszOffsetHistorii(offset);

  // Wszystko wysłane -> wyczyść plik, żeby nie rósł w nieskończoność
  if (!blad && rozmiar > 4096 && offset >= rozmiar) {
    LittleFS.remove(SCIEZKA_HISTORII);
    zapiszOffsetHistorii(0);
  }

  ostatniaAktywnosc = millis();
}

// --- Callbacki BLE ---
class MojeCallbacki: public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pSrv, NimBLEConnInfo& connInfo) override {
      czyPolaczony = true;
      polaczonyHandle = connInfo.getConnHandle();
      ostatniaAktywnosc = millis();
      ostatnioWyslaneObroty = -1;   // wymusza wysłanie aktualnego stanu na żywo
    }
    void onDisconnect(NimBLEServer* pSrv, NimBLEConnInfo& connInfo, int reason) override {
      czyPolaczony = false;
      czyHistSubskrybowana = false;
      NimBLEDevice::startAdvertising();
    }
};

class CzasCallbacki: public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pChar, NimBLEConnInfo& connInfo) override {
      std::string wartosc = pChar->getValue();
      if (wartosc.size() >= 4) {
        uint32_t epoch;
        memcpy(&epoch, wartosc.data(), 4);
        oczekujacyEpoch = epoch;     // tylko zapis - właściwa obsługa w loop()
        czekaSyncCzasu = true;
      }
    }
};

class HistCallbacki: public NimBLECharacteristicCallbacks {
    void onSubscribe(NimBLECharacteristic* pChar, NimBLEConnInfo& connInfo, uint16_t subValue) override {
      czyHistSubskrybowana = (subValue & 0x0001);
      if (czyHistSubskrybowana) trzebaWyslacHistorie = true;
    }
};

float odczytajNapiecieBaterii() {
  long sumaMiliVolt = 0;
  for (int i = 0; i < LICZBA_PROBEK_ADC; i++) {
    sumaMiliVolt += analogReadMilliVolts(BATTERY_PIN);
    delayMicroseconds(100);
  }
  float avgMiliVolt = sumaMiliVolt / (float)LICZBA_PROBEK_ADC;
  return (avgMiliVolt * 2.0) / 1000.0;
}

int przeliczNaProcenty(float napiecie) {
  int procent = map(napiecie * 100, 330, 420, 0, 100);
  return constrain(procent, 0, 100);
}

void setup() {
  setCpuFrequencyMhz(80);
  Serial.begin(115200);

  rtc_gpio_deinit((gpio_num_t)REED_PIN);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(REED_PIN, INPUT_PULLUP);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  // Watchdog: najpierw próba rekonfiguracji (core 3.x ma go już zainicjalizowanego)
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = WDT_TIMEOUT_S * 1000,
    .idle_core_mask = 0,
    .trigger_panic = true
  };
  if (esp_task_wdt_reconfigure(&wdt_config) != ESP_OK) {
    esp_task_wdt_init(&wdt_config);
  }
  esp_task_wdt_add(NULL);

  if (!LittleFS.begin(true)) {
    Serial.println("Blad LittleFS");
  }

  // Dlaczego się obudziłem?
  esp_sleep_wakeup_cause_t powod = esp_sleep_get_wakeup_cause();
  bool zGpio = (powod == ESP_SLEEP_WAKEUP_GPIO);

  if (zGpio) {
    Serial.println("Wybudzenie kontaktronem.");
    // Zapasowe odtworzenie czasu, gdyby zegar systemowy się wyzerował
    if (!czasWazny() && epochPrzedSnem > MIN_WAZNY_EPOCH) {
      struct timeval tv;
      tv.tv_sec = (time_t)epochPrzedSnem;
      tv.tv_usec = 0;
      settimeofday(&tv, NULL);
    }
  } else {
    Serial.println("Pierwszy start / Reset.");
    licznikObrotow = wczytajZNVS();
    zapisanyWNVS = licznikObrotow;
    ostatnioWyslaneObroty = -1;
    stanPrzedSnem = HIGH;
  }

  // Aktualny stan kontaktronu jako punkt wyjścia (po chwili na ustalenie pull-upa)
  delay(5);
  laststate = digitalRead(REED_PIN);
  ostatniObrot = millis();

  // Budziło nas odjechanie magnesu (HIGH) -> to był pełny obrót, zlicz go
  if (zGpio && stanPrzedSnem == LOW && laststate == HIGH) {
    zliczObrot();
  }

  ostatniaAktywnosc = millis();

  // BLE
  NimBLEDevice::init("Kolo-Chomika");
  NimBLEDevice::setMTU(247);
  NimBLEDevice::setPower(0);

  pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new MojeCallbacki());

  NimBLEService *pService = pServer->createService(SERVICE_UUID);

  pCharacteristic = pService->createCharacteristic(
                      CHARACTERISTIC_UUID,
                      NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
                    );

  pCzasCharacteristic = pService->createCharacteristic(
                        CHARAKTERYSTYKA_CZAS_UUID,
                        NIMBLE_PROPERTY::WRITE
                      );
  pCzasCharacteristic->setCallbacks(new CzasCallbacki());

  pHistoriaCharacteristic = pService->createCharacteristic(
                        CHARAKTERYSTYKA_HIST_UUID,
                        NIMBLE_PROPERTY::NOTIFY
                      );
  pHistoriaCharacteristic->setCallbacks(new HistCallbacki());

  pService->start();

  NimBLEAdvertising *pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->start();

  ostatniaWysylka = millis();
}

void loop() {
  esp_task_wdt_reset();

  // 0. Synchronizacja czasu zgłoszona z callbacku BLE
  if (czekaSyncCzasu) {
    czekaSyncCzasu = false;
    zastosujSynchronizacjeCzasu(oczekujacyEpoch);
  }

  // 1. Zliczanie obrotów
  int state = digitalRead(REED_PIN);
  if (state != laststate) {
    unsigned long teraz = millis();
    if (teraz - ostatniObrot > DEBOUNCE_MS) {
      if (state == HIGH) {
        zliczObrot();              // okno sprawdzane PRZED zliczeniem
      }
      ostatniObrot = teraz;
      laststate = state;
    }
  }

  // 1b. Upływ okna nawet bez obrotów
  sprawdzOkno();

  // 1c. Wysyłka historii: telefon połączony, zasubskrybował HIST, czas znany
  if (trzebaWyslacHistorie && czyPolaczony && czyHistSubskrybowana && czasWazny()) {
    trzebaWyslacHistorie = false;
    wyslijHistorie();
  }

  // 2. Dane "live" co 3 s
  unsigned long teraz = millis();
  if (teraz - ostatniaWysylka >= INTERWAL_WYSYLKI_MS) {
    ostatniaWysylka = teraz;

    if (licznikObrotow != ostatnioWyslaneObroty) {
      ostatnioWyslaneObroty = licznikObrotow;

      float napiecie = odczytajNapiecieBaterii();
      int poziomProcent = przeliczNaProcenty(napiecie);

      String dane = "Obroty: " + String(licznikObrotow) +
                    " | Bat: " + String(poziomProcent) +
                    "% (" + String(napiecie, 2) + "V)";

      if (czyPolaczony) {
        pCharacteristic->setValue(dane);
        pCharacteristic->notify();
      }
    }
  }

  // 3. Deep Sleep
  if (millis() - ostatniaAktywnosc > CZAS_BEZCZYNNOSCI_MS) {
    Serial.println("Usypianie...");
    flushBucket();
    if (licznikObrotow != zapisanyWNVS) {
      zapiszDoNVS(licznikObrotow);
      zapisanyWNVS = licznikObrotow;
    }
    if (czasWazny()) epochPrzedSnem = (uint32_t)time(nullptr);
    Serial.flush();
    delay(50);

    digitalWrite(LED_PIN, LOW);

    int obecnyStan = digitalRead(REED_PIN);
    stanPrzedSnem = obecnyStan;   // po wybudzeniu wiemy, na co czekaliśmy

    rtc_gpio_init((gpio_num_t)REED_PIN);
    rtc_gpio_set_direction((gpio_num_t)REED_PIN, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pulldown_dis((gpio_num_t)REED_PIN);
    rtc_gpio_pullup_en((gpio_num_t)REED_PIN);

    if (obecnyStan == LOW) {
      esp_deep_sleep_enable_gpio_wakeup((1ULL << REED_PIN), ESP_GPIO_WAKEUP_GPIO_HIGH);
    } else {
      esp_deep_sleep_enable_gpio_wakeup((1ULL << REED_PIN), ESP_GPIO_WAKEUP_GPIO_LOW);
    }

    esp_deep_sleep_start();
  }

  delay(10);
}