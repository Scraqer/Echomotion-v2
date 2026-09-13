#include <NimBLEDevice.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include "driver/rtc_io.h" // Obsługa podciągania pinów RTC podczas Deep Sleep

#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8"

#define LED_PIN      15
#define REED_PIN     4     // Pin kontaktronu
#define BATTERY_PIN  0     // GPIO0 to bezpieczny pin ADC1_CH0 na ESP32-C6

NimBLECharacteristic *pCharacteristic;
bool czyPolaczony = false;

// RTC_DATA_ATTR = wartość przeżywa deep sleep (szybki restart bez utraty danych)
RTC_DATA_ATTR int licznikObrotow = 0;
RTC_DATA_ATTR int ostatnioWyslaneObroty = -1;

int laststate = HIGH;
unsigned long ostatniObrot = 0;
const unsigned long DEBOUNCE_MS = 30; // 30 ms – bez problemu zlicza sprinty (300+ RPM)

unsigned long ostatniaWysylka = 0;
const unsigned long INTERWAL_WYSYLKI_MS = 3000; // Wysyłka co 3 sekund (podgląd niemal na żywo)

unsigned long ostatniaAktywnosc = 0;
const unsigned long CZAS_BEZCZYNNOSCI_MS = 30000; // 30s bez ruchu = usypiamy

const int LICZBA_PROBEK_ADC = 16;

Preferences preferencje;
#define NVS_NAMESPACE "kolo"
#define NVS_KLUCZ     "obroty"

#define WDT_TIMEOUT_S 15 // Czas resetu Watchdoga w sekundach

// --- Trwały zapis/odczyt licznika w NVS (przeżywa wymianę baterii) ---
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

// Callbacki NimBLE v2.x
class MojeCallbacki: public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
      czyPolaczony = true;
      Serial.println("Telefon polaczony ze strona WWW!");
    }
    void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
      czyPolaczony = false;
      Serial.println("Telefon rozlaczony - wznawiam rozglaszanie...");
      NimBLEDevice::startAdvertising();
    }
};

float odczytajNapiecieBaterii() {
  long sumaMiliVolt = 0;
  for (int i = 0; i < LICZBA_PROBEK_ADC; i++) {
    sumaMiliVolt += analogReadMilliVolts(BATTERY_PIN);
    delayMicroseconds(200);
  }
  float avgMiliVolt = sumaMiliVolt / (float)LICZBA_PROBEK_ADC;
  return (avgMiliVolt * 2.0) / 1000.0;
}

int przeliczNaProcenty(float napiecie) {
  int procent = map(napiecie * 100, 330, 420, 0, 100);
  return constrain(procent, 0, 100);
}

void setup() {
  Serial.begin(115200);
  delay(500);

  pinMode(LED_PIN, OUTPUT);
  pinMode(REED_PIN, INPUT_PULLUP);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  // --- Poprawiony Watchdog dla ESP32 Arduino Core 3.x ---
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = WDT_TIMEOUT_S * 1000,
    .idle_core_mask = 0,
    .trigger_panic = true
  };
  esp_task_wdt_init(&wdt_config);
  esp_task_wdt_add(NULL);

  // Weryfikacja powodu wybudzenia
  esp_sleep_wakeup_cause_t powod = esp_sleep_get_wakeup_cause();
  if (powod == ESP_SLEEP_WAKEUP_EXT1) {
    Serial.println("Obudzony sygnalem z kontaktronu.");
  } else {
    Serial.println("Pierwsze uruchomienie / reset - wczytuje stan z pamieci NVS.");
    licznikObrotow = wczytajZNVS();
    ostatnioWyslaneObroty = -1;
  }

  ostatniaAktywnosc = millis();

  Serial.println("Start NimBLE...");
  NimBLEDevice::init("Kolo-Chomika");
  NimBLEServer *pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new MojeCallbacki());

  NimBLEService *pService = pServer->createService(SERVICE_UUID);
  pCharacteristic = pService->createCharacteristic(
                      CHARACTERISTIC_UUID,
                      NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
                    );

  pService->start();

  NimBLEAdvertising *pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->start();

  Serial.println("BLE gotowe i widoczne pod Web Bluetooth!");
  ostatniaWysylka = millis();
}

void loop() {
  esp_task_wdt_reset();

  // 1. Zliczanie obrotów w czasie rzeczywistym
  int state = digitalRead(REED_PIN);
  digitalWrite(LED_PIN, state == LOW ? HIGH : LOW);

  if (state != laststate) {
    unsigned long teraz = millis();
    if (teraz - ostatniObrot > DEBOUNCE_MS) {
      if (state == HIGH) {
        licznikObrotow++;
        ostatniaAktywnosc = teraz; // Kazdy ruch resetuje licznik bezczynnosci
        Serial.print("Obrocono kolo. Suma: ");
        Serial.println(licznikObrotow);
      }
      ostatniObrot = teraz;
      laststate = state;
    }
  }

  // 2. Wysyłanie paczki danych co 5 sekund (tylko gdy wykryto zmianę)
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

      Serial.print("--- Wysylanie danych do strony: ");
      Serial.println(dane);

      if (czyPolaczony) {
        pCharacteristic->setValue(dane);
        pCharacteristic->notify();
      }
    }
  }

  // 3. Usypianie po 30s bezczynności
  if (state == HIGH && (millis() - ostatniaAktywnosc > CZAS_BEZCZYNNOSCI_MS)) {
    Serial.println("Brak ruchu - zapisuje stan i usypiam...");
    zapiszDoNVS(licznikObrotow);
    Serial.flush();
    delay(100);

    // Włączenie podciągania rezystora na czas Deep Sleep (zapobiega fałszywym wybudzeniom)
    rtc_gpio_pullup_en((gpio_num_t)REED_PIN);
    rtc_gpio_pulldown_dis((gpio_num_t)REED_PIN);

    esp_sleep_enable_ext1_wakeup(1ULL << REED_PIN, ESP_EXT1_WAKEUP_ANY_LOW);
    esp_deep_sleep_start();
  }
}