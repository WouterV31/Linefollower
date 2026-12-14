/*
  LINEFOLLOWER – FINALE CODE (testversie)  (ESP32-S3 SuperMini)
  AANGEPAST 07/12/2026: nagekeken; wijzigingen gemarkeerd met "AANGEPAST".
  NIEUW 09/12/2026 (gemarkeerd met "NIEUW"):
    - IR-leds van de QTR-8A via GPIO12: meting leds uit en aan -> omgevingslicht valt weg
    - achtergrond aftrekken, zwarte groepen zoeken, de groep het dichtst bij de vorige positie volgen
    - kruispunten: bij (bijna) alles zwart even rechtdoor (vorige positie vasthouden)
    - snelheid: dode zone, boost op rechte stukken, meteen remmen in bochten, rustig optrekken
    - veiligheid: stop na 0,5 s lijn kwijt, stop als de cyclus te traag is,
      reset-oorzaak en stopreden zichtbaar op de pagina

  Samenwerkende onderdelen:
    - instelbare parameters via seriele commando's (Serial Monitor)
    - cyclustijd (niet-blokkerend, in microseconden)
    - debug aan/uit
    - start/stop (seriel, web en fysieke knop)
    - parameters in de externe EEPROM (I2C)
    - start/stop via externe interrupt (knop)
    - draadloze communicatie (eigen wifi-netwerk + webpagina)
    - sensoren: kalibratie wit/zwart (bewaard in EEPROM), normalisatie 0-1000,
      lijnpositie (gewogen gemiddelde), live zichtbaar op de webpagina
    - regeling: PID op de lijnpositie + motoraansturing

  Pinnen (definitieve pintabel):
    SDA  = GPIO44 (RX)   SCL = GPIO43 (TX)   (EEPROM, adres 0x50 - 0x57 automatisch gezocht)
    KNOP = GPIO11    (tussen GPIO11 en GND, INPUT_PULLUP, dalende flank)
    SENSOREN D1..D8 = GPIO 8, 9, 10, 7, 6, 5, 2, 1  (D1 zit fysiek rechts; in de code links -> rechts = D8..D1)
    MOTOREN: links IN1 = GPIO13, rechts IN3 = GPIO4; IN2 en IN4 vast aan GND (enkel vooruit)
    IR   = GPIO12    (LEDON van de QTR-8A; 11/12 getest op de robot)

  Seriele commando's (115200 baud, eindigen met Enter):
    help                  toon deze lijst
    get                   toon alle parameters en status
    set kp|ki|kd <waarde>
    set speed <0-255>
    set cycle <1000-100000>  (microseconden; NIEUW: min 1000, de meting zelf duurt ±0,7 ms)
    debug on|off
    start | stop
    save                  parameters nu opslaan in EEPROM
    defaults              standaardwaarden terugzetten (wist ook de kalibratie)
    white                 kalibreer wit  (alle sensoren boven wit houden)
    black                 kalibreer zwart (alle sensoren boven zwart houden)
    sensors               toon leds uit/aan, reflectie, wit/zwart, genormaliseerd en positie

  RIJDEN: eerst wit en zwart kalibreren, dan start.
    NIEUW: na deze versie OPNIEUW KALIBREREN (de ruwe waarde is nu de reflectie uit - aan).
    Test IR-pin: 'sensors' -> kolom "uit" moet duidelijk hoger zijn dan "aan" boven wit.
    Zijn uit en aan gelijk, dan werkt de IR-pin niet: zet IR_COMPENSATIE op false.
    De EEPROM is niet nodig om te rijden; zonder EEPROM geldt na elke herstart opnieuw
    de kalibratie en de standaardwaarden.

  Instellingen bord (Arduino IDE): "ESP32S3 Dev Module", USB CDC On Boot = Enabled.
  PlatformIO: build_flags = -DARDUINO_USB_CDC_ON_BOOT=1
  AANGEPAST: zonder USB CDC gebruikt Serial GPIO43/44 (TX/RX) en botst dat met de EEPROM.

  Wifi: netwerknaam en wachtwoord in secrets.h, webpagina op 192.168.4.1.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <esp_system.h>   // NIEUW: esp_reset_reason()

// Wifi-netwerk van de robot: WIFI_SSID en WIFI_PASS staan in secrets.h (niet op GitHub).
// Kopieer secrets_example.h naar secrets.h en vul daar het eigen wachtwoord in.
#include "secrets.h"

// ============================
// Pinnen en constanten
// ============================
const uint8_t  PIN_SDA  = 44; //RX
const uint8_t  PIN_SCL  = 43; //TX
const uint8_t  PIN_KNOP = 11;
const int      PIN_LED  = -1;      // zet op een vrije GPIO voor een knipperende test-led (-1 = geen)

// Motoren (DRV8833)
// AANGEPAST 07/12: IN2 en IN4 van de DRV8833 hangen vast aan GND (hardware).
// Elke motor draait dus enkel vooruit; achteruit of omkeren kan niet.
// Draait een motor de verkeerde kant op -> de 2 motordraadjes aan de DRV8833 omwisselen.
// IN2/IN4 = -1: de ESP stuurt die pinnen NOOIT aan (anders kortsluiting naar GND
// als de GPIO nog met die lijn verbonden is).
const int      PIN_IN1 = 13;       // motor links  (PWM = vooruit)
const int      PIN_IN2 = -1;       // hangt aan GND – niet gebruikt
const int      PIN_IN3 = 4;        // motor rechts (PWM = vooruit)
const int      PIN_IN4 = -1;       // hangt aan GND – niet gebruikt
// true = motoren draaien; false = testen ZONDER dat de motoren draaien (berekende snelheden blijven zichtbaar op de pagina).
const bool     MOTOREN_AAN     = true;
const int      MAX_PWM         = 180;     // 6 V-motoren op 7,4-8,4 V: nooit meer dan ~180 geven
// AANGEPAST: terug op 1.0f. Het wegdraaien kwam door de verkeerde sensorvolgorde.
// Test opgetild: lijn rechts onder de sensor -> linkerwiel sneller. Zo niet: -1.0f.
const float    STUUR_RICHTING = 1.0f;
const float    BOCHT_REM = 0.75f;       // 14/12: scherpere bochten -> in een scherpe bocht nog 25 % van maxSpeed (was 0.5 / 0.65)
const float    SCHAAL_L = 1.00f;   // verlaag (0.80 - 1.00) bij de snellere motor als de robot wegdraait
const float    SCHAAL_R = 1.00f;
const unsigned long KWIJT_MS = 500;       // NIEUW: was 2500; stoppen als de lijn zo lang weg is
const int      MIN_VERSCHIL = 150;        // minimaal verschil wit/zwart per sensor om als gekalibreerd te gelden

// NIEUW 09/12: IR-leds van de QTR-8A (LEDON-pin). HIGH = leds aan.
const uint8_t  PIN_IR          = 12;
// 11/12: origineel Pololu QTR-8A geplaatst (kloonbord had IR = VCC en te weinig contrast op 3,3 V).
// LEDON = MOSFET-gate met 47k pull-up (datasheet) -> GPIO12 mag de leds schakelen. 3.3V BYPASS dicht.
// NOOIT terug een bord waarbij IR en VCC verbonden zijn: dan IR_COMPENSATIE = false zetten.
const bool     IR_COMPENSATIE  = true;
const unsigned int IR_WACHT_US = 200;    // wachttijd na schakelen van de leds voor de meting

// NIEUW 09/12: lijn en kruispunten (genormaliseerd: wit 0, zwart 1000)
const int      LIJN_DREMPEL  = 250;      // vanaf hier telt een sensor als "zwart"
const int      KRUIS_AANTAL  = 4;        // 14/12: was 5 (schuin gekruiste lijn werd niet herkend). Zoveel van de 8 zwart = kruispunt
const unsigned long KRUIS_MS = 150;      // 14/12: rechtdoor tot zo lang NA het kruispunt (zolang 3+ zwart: altijd rechtdoor)
const unsigned long KRUIS_MAX_MS = 800;  // 14/12: nooit langer dan dit rechtdoor (veiligheid)
const long     KRUIS_RECHT   = 1000;     // 14/12: |positie| kleiner = robot rijdt recht -> 3 zwart is al een kruispunt
const unsigned long VLAK_MS  = 300;      // 14/12: zo lang ALLE sensoren zwart = zwart vlak of rand -> stoppen
const int      MIN_PWM       = 70;       // 14/12: minimum PWM voor het buitenste wiel (lager = N20 blijft staan in de bocht)

// NIEUW 09/12: snelheid (constanten; de EEPROM-structuur is vol)
const float    DODE_ZONE     = 0.04f;    // |fout| kleiner dan dit (±1 mm) = 0 voor P en I
const float    E_RECHT       = 0.15f;    // |fout| kleiner = recht stuk
const unsigned long BOOST_NA_MS = 300;   // zo lang recht voor de boost begint
const float    BOOST         = 1.15f;    // 14/12: was 1.30. Snelheid op rechte stukken = maxSpeed x BOOST
const float    E_BOCHT       = 0.30f;    // 14/12: was 0.50 (vroeger remmen). |fout| groter = bocht -> meteen remmen
const float    D_REM         = 3.0f;     // 14/12: was 6.0. |afgeleide| groter (fout per seconde) = bocht komt eraan -> remmen
const float    KWIJT_FACTOR  = 0.40f;    // 14/12: was 0.60. Snelheid als de lijn kwijt is = maxSpeed x 0,4
const float    VERSNELLING   = 300.0f;   // optrekken: max PWM-stappen per seconde (remmen gaat meteen)
const unsigned long START_MS = 500;      // eerste 0,5 s na start niet sneller dan bochtsnelheid

// NIEUW 09/12: veiligheid
const uint8_t  TE_TRAAG_MAX  = 3;        // zoveel cycli na elkaar rekentijd > 2 x cyclustijd = stoppen

const uint8_t  AANTAL_SENSOREN = 8;
// 11/12: origineel Pololu-bord, alle 8 sensoren aangesloten.
// 14/12: D1 en D8 (de buitenste) worden NIET gebruikt -> enkel D7..D2 (index 1..6).
const uint8_t  EERSTE_ACTIEF = 1, LAATSTE_ACTIEF = 6;
const long     MAX_POS = 2500;            // 14/12: was 3500. Positie loopt van -2500 (links, D7) tot +2500 (rechts, D2)
// AANGEPAST 07/12: volgens de echte bedrading op de robot (was {1, 2, 5, 6, 7, 8, 9, 10}).
// Na deze wijziging OPNIEUW KALIBREREN (wit + zwart).
// 11/12: omgedraaid, D1 zit fysiek RECHTS. Index 0 = meest linkse sensor (D8) ... index 7 = D1.
const uint8_t  PIN_SENSOR[AANTAL_SENSOREN] = {1, 2, 5, 6, 7, 10, 9, 8};   // D8..D1 (links -> rechts)
const int      KAL_METINGEN = 100;   // aantal metingen per sensor bij kalibratie (gemiddelde)

uint8_t        eepromAddr   = 0x50;   // wordt automatisch gezocht (0x50 - 0x57)
const uint16_t EEPROM_START = 0;
const uint32_t EEPROM_MAGIC = 0x4C464C37;   // 11/12: "LFL7" (nieuwe standaard Kp/Kd + sensorvolgorde -> opnieuw kalibreren)

const unsigned long DEBOUNCE_MS = 30;   // flank moet minstens zo lang laag blijven
const unsigned long RELEASE_MS  = 50;   // knop moet zo lang stabiel los zijn

// ============================
// Parameters
// ============================
struct __attribute__((packed)) Params {
  float    kp;
  float    ki;
  float    kd;
  int32_t  maxSpeed;     // 0 - 255
  uint32_t cycleTime;    // microseconden
  uint8_t  debug;
  int16_t  white[8];     // kalibratie: ruwe waarde op wit per sensor
  int16_t  black[8];     // kalibratie: ruwe waarde op zwart per sensor
};

struct __attribute__((packed)) Stored {
  uint32_t magic;
  Params   p;
  uint32_t checksum;
};

static_assert(sizeof(Stored) <= 64, "Stored moet in een EEPROM-pagina (64 bytes) passen");

Params params;

// ============================
// Toestand
// ============================
WebServer server(80);

bool runRobot = false;
bool eepromOk = false;
bool dirty    = false;           // parameters gewijzigd, nog niet opgeslagen
String lastMessage = "";

uint32_t cycleCount = 0;
unsigned long lastCycleStart = 0;
bool ledState = false;

String serialLine = "";

volatile bool knopFlag = false;
volatile unsigned long flankTijd = 0;

int  sensorRaw[AANTAL_SENSOREN];    // ruwe ADC-waarde (0 - 4095)
int  sensorNorm[AANTAL_SENSOREN];   // genormaliseerd: wit = 0, zwart = 1000
long lijnPositie = 0;               // -2500 (links, D7) ... 0 (midden) ... +2500 (rechts, D2)
long laatstePositie = 0;
bool lijnGezien = false;
unsigned long kwijtSinds = 0;

float prevE = 0, dFilt = 0, integraal = 0;
bool  havePrev = false;
int   motorL = 0, motorR = 0;

// NIEUW 09/12
int  sensorUit[AANTAL_SENSOREN];    // ADC met IR-leds uit (omgevingslicht)
int  sensorAan[AANTAL_SENSOREN];    // ADC met IR-leds aan
bool opKruispunt = false;
unsigned long kruisTot = 0;         // tot wanneer de vorige positie vastgehouden wordt
uint32_t aantalKruispunten = 0;
float huidigeBasis = 0;             // basissnelheid na optrekken/remmen
unsigned long rechtSinds = 0;       // sinds wanneer de robot recht rijdt (0 = niet recht)
unsigned long startTijd = 0;
uint8_t  teTraag = 0;               // aantal cycli na elkaar te traag
unsigned long rekentijdUs = 0;      // duur van de laatste cyclus
String stopReden = "";              // waarom de robot zelf stopte (zichtbaar op de pagina)

// voorwaartse declaraties
void motorenStop();
void resetPid();

// ============================
// Hulpfuncties
// ============================
float clampf(float v, float lo, float hi) {
  if (!(v >= lo)) return lo;     // vangt ook NaN op
  if (v > hi) return hi;
  return v;
}

long clampl(long v, long lo, long hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

bool isNumber(const String& s) {
  if (s.length() == 0) return false;
  bool punt = false;
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '-' && i == 0 && s.length() > 1) continue;
    if (c == '.' && !punt) { punt = true; continue; }
    if (c < '0' || c > '9') return false;
  }
  return true;
}

// ============================
// EEPROM (I2C, 24C256 / FM24C256)
// ============================
bool eepromDetect() {
  // A0..A2 bepalen het adres (0x50 - 0x57): zoek het eerste dat antwoordt
  for (uint8_t a = 0x50; a <= 0x57; a++) {
    Wire.beginTransmission(a);
    uint8_t fout = Wire.endTransmission();
    if (fout == 0) {
      eepromAddr = a;
      Serial.print("EEPROM gevonden op adres 0x");
      Serial.println(a, HEX);
      return true;
    }
  }
  return false;
}

// len mag niet over een paginagrens (64 bytes) gaan
bool eepromWrite(uint16_t addr, const uint8_t* data, size_t len) {
  Wire.beginTransmission(eepromAddr);
  Wire.write((uint8_t)(addr >> 8));
  Wire.write((uint8_t)(addr & 0xFF));
  Wire.write(data, len);
  if (Wire.endTransmission() != 0) return false;

  // ACK-polling: wacht tot de schrijfcyclus klaar is (max 20 ms)
  unsigned long t = millis();
  while (millis() - t < 20) {
    Wire.beginTransmission(eepromAddr);
    if (Wire.endTransmission() == 0) return true;
    delay(1);
  }
  return false;
}

bool eepromRead(uint16_t addr, uint8_t* data, size_t len) {
  Wire.beginTransmission(eepromAddr);
  Wire.write((uint8_t)(addr >> 8));
  Wire.write((uint8_t)(addr & 0xFF));
  if (Wire.endTransmission() != 0) return false;

  uint8_t got = Wire.requestFrom((uint8_t)eepromAddr, (uint8_t)len);
  if (got != len) return false;
  for (size_t i = 0; i < len; i++) data[i] = Wire.read();
  return true;
}

uint32_t calcChecksum(const Params& p) {
  const uint8_t* b = (const uint8_t*)&p;
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < sizeof(Params); i++) {
    h ^= b[i];
    h *= 16777619u;
  }
  return h;
}

void setDefaults() {
  params.kp = 1.20f;   // 11/12: startwaarde (fout -1..1, stuur -1..1): lijn aan de rand = volle stuuruitslag
  params.ki = 0.00f;
  params.kd = 0.05f;   // 11/12: remt het overslingeren in bochten (was 0.01)
  params.maxSpeed = 70;    // traag: N20 motoren lopen ongeveer vanaf 50
  params.cycleTime = 2000;
  params.debug = 0;
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    params.white[i] = 0;        // nog niet gekalibreerd: volledig ADC-bereik
    params.black[i] = 4095;
  }
}

void validateParams() {
  params.kp = clampf(params.kp, 0.0f, 50.0f);
  params.ki = clampf(params.ki, 0.0f, 50.0f);
  params.kd = clampf(params.kd, 0.0f, 100.0f);
  params.maxSpeed = clampl(params.maxSpeed, 0, 255);
  params.cycleTime = clampl((long)params.cycleTime, 1000, 100000);   // NIEUW: min 1000
  params.debug = params.debug ? 1 : 0;
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    params.white[i] = clampl(params.white[i], 0, 4095);
    params.black[i] = clampl(params.black[i], 0, 4095);
  }
}

bool saveParams() {
  if (!eepromOk) return false;
  Stored s;
  s.magic = EEPROM_MAGIC;
  s.p = params;
  s.checksum = calcChecksum(s.p);
  return eepromWrite(EEPROM_START, (const uint8_t*)&s, sizeof(s));
}

void loadParams() {
  Stored s;
  bool ok = eepromOk &&
            eepromRead(EEPROM_START, (uint8_t*)&s, sizeof(s)) &&
            s.magic == EEPROM_MAGIC &&
            s.checksum == calcChecksum(s.p);

  if (ok) {
    params = s.p;
    validateParams();
    Serial.println("Parameters geladen uit EEPROM");
  } else {
    setDefaults();
    dirty = true;                // standaardwaarden meteen wegschrijven
    Serial.println("Geen geldige data in EEPROM: standaardwaarden gebruikt");
  }
}

// Schrijft enkel als er iets gewijzigd is en de robot niet rijdt
void flushParams() {
  if (!dirty || runRobot) return;
  dirty = false;
  if (!eepromOk) {
    Serial.println("WAARSCHUWING: EEPROM niet gevonden, niet opgeslagen");
    return;
  }
  if (saveParams()) Serial.println("Parameters opgeslagen in EEPROM");
  else              Serial.println("FOUT: opslaan in EEPROM mislukt");
}

// ============================
// Parameters instellen (gedeeld door serial en web)
// ============================
bool setParam(const String& key, const String& val) {
  if (!isNumber(val)) {
    lastMessage = "Ongeldige waarde: " + val;
    return false;
  }
  if      (key == "kp")    params.kp = clampf(val.toFloat(), 0.0f, 50.0f);
  else if (key == "ki")    params.ki = clampf(val.toFloat(), 0.0f, 50.0f);
  else if (key == "kd")    params.kd = clampf(val.toFloat(), 0.0f, 100.0f);
  else if (key == "speed") params.maxSpeed = clampl(val.toInt(), 0, 255);
  else if (key == "cycle") params.cycleTime = clampl(val.toInt(), 1000, 100000);   // NIEUW: min 1000
  else {
    lastMessage = "Onbekende parameter: " + key;
    return false;
  }
  dirty = true;
  return true;
}

// Losse motortest (knoppen op de pagina): werkt alleen als de robot NIET rijdt.
const unsigned long TEST_MS = 2000;     // hoe lang een testknop de motor(en) laat draaien
int  testL = 0, testR = 0;              // 0..MAX_PWM, alleen vooruit
unsigned long testTot = 0;              // tijdstip waarop de test stopt (0 = geen test)

void setRun(bool r, const char* bron = "") {   // bron: wie gaf het commando (knop, web, serieel)
  runRobot = r;
  testTot = 0;
  if (r) {
    cycleCount = 0;
    resetPid();
    // NIEUW: start op bochtsnelheid, daarna rustig optrekken
    startTijd = millis();
    huidigeBasis = (float)params.maxSpeed * (1.0f - BOCHT_REM);
    rechtSinds = 0;
    teTraag = 0;
    opKruispunt = false;
    stopReden = "";
  } else {
    motorenStop();
  }
  Serial.printf("%s (%s)\n", r ? "ROBOT START" : "ROBOT STOP", bron);
}

void setDebug(bool d) {
  params.debug = d ? 1 : 0;
  dirty = true;
  Serial.print("Debug = ");
  Serial.println(d ? "AAN" : "UIT");
}

// NIEUW 09/12: robot stopt zelf; de reden blijft zichtbaar op de pagina tot de volgende start.
void stopMet(const String& reden) {
  setRun(false, "automatisch");
  stopReden = reden;
  lastMessage = reden;
  Serial.println(reden);
}

// NIEUW 09/12: waarom is de ESP32 (her)opgestart?
const char* resetOorzaak() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "aangezet";
    case ESP_RST_EXT:       return "reset-pin";
    case ESP_RST_SW:        return "software (upload/herstart)";
    case ESP_RST_PANIC:     return "crash (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:       return "watchdog (programma hing vast)";
    case ESP_RST_BROWNOUT:  return "spanningsdip (batterij/motoren?)";
    case ESP_RST_DEEPSLEEP: return "uit deep sleep";
    case ESP_RST_USB:       return "USB (upload of seriele monitor)";
    default:                return "onbekend";
  }
}

// ============================
// Motoren (DRV8833)
// ============================
// AANGEPAST: enkel vooruit (IN2/IN4 aan GND); de pin van IN2/IN4 wordt nooit aangestuurd.
void aandrijven(int pin, int snelheid) {
  if (!MOTOREN_AAN) return;
  if (snelheid < 0) snelheid = 0;
  if (snelheid > MAX_PWM) snelheid = MAX_PWM;
  analogWrite(pin, snelheid);
}

void motorenStop() {
  analogWrite(PIN_IN1, 0);
  analogWrite(PIN_IN3, 0);
  motorL = 0;
  motorR = 0;
}

void resetPid() {
  prevE = 0;
  dFilt = 0;
  integraal = 0;
  havePrev = false;
  kwijtSinds = 0;
}

// ============================
// Sensoren: kalibratie, normalisatie, positie
// ============================
// wit = 0, zwart = 1000 (ook als zwart een lagere ruwe waarde zou geven dan wit)
int normalise(int raw, int w, int b) {
  if (abs(b - w) < MIN_VERSCHIL) return 0;     // te weinig contrast: sensor negeren
  long v = (long)(raw - w) * 1000L / (b - w);
  return (int)clampl(v, 0, 1000);
}

bool isActief(int i) { return i >= EERSTE_ACTIEF && i <= LAATSTE_ACTIEF; }

// NIEUW 09/12: meting met omgevingslicht-compensatie.
//   1) IR-leds UIT -> enkel omgevingslicht
//   2) IR-leds AAN -> omgevingslicht + teruggekaatst IR
// De uitgang van de QTR-8A daalt bij meer licht, dus reflectie = uit - aan.
// Wit kaatst veel terug (grote waarde), zwart weinig (kleine waarde).
// Sensoren buiten EERSTE_ACTIEF..LAATSTE_ACTIEF blijven 0 (nu worden alle 8 gebruikt).
void meetReflectie() {
  if (IR_COMPENSATIE) {
    digitalWrite(PIN_IR, LOW);
    delayMicroseconds(IR_WACHT_US);
    for (int i = EERSTE_ACTIEF; i <= LAATSTE_ACTIEF; i++) sensorUit[i] = analogRead(PIN_SENSOR[i]);
    digitalWrite(PIN_IR, HIGH);
    delayMicroseconds(IR_WACHT_US);
  }
  for (int i = EERSTE_ACTIEF; i <= LAATSTE_ACTIEF; i++) sensorAan[i] = analogRead(PIN_SENSOR[i]);

  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    if (!isActief(i)) {
      sensorUit[i] = sensorAan[i] = sensorRaw[i] = 0;
    } else if (IR_COMPENSATIE) {
      sensorRaw[i] = max(0, sensorUit[i] - sensorAan[i]);
    } else {
      sensorUit[i] = 0;
      sensorRaw[i] = sensorAan[i];   // zonder compensatie: gewone meting
    }
  }
}

void readSensors() {
  meetReflectie();
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    sensorNorm[i] = isActief(i) ? normalise(sensorRaw[i], params.white[i], params.black[i]) : 0;
  }
}

// NIEUW 09/12: achtergrond = op één na laagste waarde van de actieve sensoren.
// De lijn bedekt hoogstens 2 à 3 van de 8 sensoren, dus deze waarde ligt altijd naast de lijn.
// Valt er overal wat grijs (schaduw, vuil), dan wordt dat zo afgetrokken.
int achtergrond() {
  int laagste = 1000, tweede = 1000;
  for (int i = EERSTE_ACTIEF; i <= LAATSTE_ACTIEF; i++) {
    int v = sensorNorm[i];
    if (v < laagste)     { tweede = laagste; laagste = v; }
    else if (v < tweede) { tweede = v; }
  }
  return tweede;
}

void lijnKwijt() {
  lijnGezien = false;
  if (kwijtSinds == 0) kwijtSinds = millis();
  if (runRobot) lijnPositie = (laatstePositie >= 0) ? MAX_POS : -MAX_POS;   // blijf draaien naar de laatste kant
}

// NIEUW 09/12: lijnpositie in 4 stappen
//   1) tel de zwarte sensoren
//   2) kruispunt: de vorige positie houden = rechtdoor (details zie hieronder)
//   3) achtergrond aftrekken en de zwarte groepen zoeken; volg de groep die het dichtst
//      bij de vorige positie ligt (een zijtak of een stuk lijn ernaast wordt genegeerd)
//   4) gewogen gemiddelde over die groep + 1 buur aan elke kant
//      (D1 = 0 ... D8 = 7000, -3500 zodat het midden 0 is)
void calculatePosition() {
  // 1) zwarte sensoren tellen
  int zwart = 0;
  for (int i = EERSTE_ACTIEF; i <= LAATSTE_ACTIEF; i++) {
    if (sensorNorm[i] >= LIJN_DREMPEL) zwart++;
  }

  // 14/12: alle sensoren lang zwart = geen kruispunt maar een zwart vlak of de rand van de baan -> stoppen
  static unsigned long volZwartSinds = 0;
  if (zwart == LAATSTE_ACTIEF - EERSTE_ACTIEF + 1) {
    if (volZwartSinds == 0) volZwartSinds = millis();
    if (runRobot && millis() - volZwartSinds > VLAK_MS) {
      volZwartSinds = 0;
      stopMet("Gestopt: " + String(VLAK_MS) + " ms alles zwart (zwart vlak of rand van de baan).");
    }
  } else {
    volZwartSinds = 0;
  }

  // 2) kruispunt (AANGEPAST 14/12: sloeg soms af op een kruispunt)
  //   herkennen: KRUIS_AANTAL of meer zwart, OF al 3 zwart als de robot recht op de lijn reed
  //              (een schuin gekruiste lijn geeft vaak maar 3 zwarte sensoren tegelijk)
  //   rechtdoor: zolang er 3 of meer zwart zijn + nog KRUIS_MS daarna (vroeger een vaste tijd,
  //              waardoor hij bij lage snelheid nog op het kruispunt stond en de zijlijn volgde),
  //              maximaal KRUIS_MAX_MS
  //   pas een nieuw kruispunt als er tussendoor weer gewoon een lijn was (max 2 zwart)
  static bool kruisVrij = true;
  static unsigned long kruisStart = 0;
  unsigned long nu = millis();
  if (zwart <= 2) kruisVrij = true;
  bool breed = (zwart >= KRUIS_AANTAL) || (zwart >= 3 && labs(laatstePositie) < KRUIS_RECHT);
  if (breed && kruisVrij && !opKruispunt) {
    opKruispunt = true;
    kruisVrij = false;
    kruisStart = nu;
    if (runRobot) aantalKruispunten++;
  }
  if (opKruispunt) {
    if (zwart >= 3) kruisTot = nu + KRUIS_MS;
    if ((long)(nu - kruisTot) < 0 && nu - kruisStart < KRUIS_MAX_MS) {
      lijnPositie = laatstePositie;   // rechtdoor: de positie van voor het kruispunt houden
      lijnGezien = true;
      kwijtSinds = 0;
      return;
    }
    opKruispunt = false;
  }

  // 3) achtergrond aftrekken en groepen zoeken
  int basis = achtergrond();
  int schoon[AANTAL_SENSOREN] = {0};
  for (int i = EERSTE_ACTIEF; i <= LAATSTE_ACTIEF; i++) schoon[i] = max(0, sensorNorm[i] - basis);

  int besteVan = -1, besteTot = -1;
  long besteAfstand = 0;
  int i = EERSTE_ACTIEF;
  while (i <= LAATSTE_ACTIEF) {
    if (schoon[i] < LIJN_DREMPEL) { i++; continue; }
    int van = i;
    while (i <= LAATSTE_ACTIEF && schoon[i] >= LIJN_DREMPEL) i++;
    int tot = i - 1;
    long midden = (long)(van + tot) * 500L - 3500;     // midden van de groep in positie-eenheden
    long afstand = labs(midden - laatstePositie);
    if (besteVan < 0 || afstand < besteAfstand) {
      besteVan = van; besteTot = tot; besteAfstand = afstand;
    }
  }
  if (besteVan < 0) { lijnKwijt(); return; }

  // 4) gewogen gemiddelde over de groep en zijn buren
  int van = max((int)EERSTE_ACTIEF, besteVan - 1);
  int tot = min((int)LAATSTE_ACTIEF, besteTot + 1);
  long weightedSum = 0, total = 0;
  for (int k = van; k <= tot; k++) {
    weightedSum += (long)schoon[k] * (k * 1000L);
    total       += schoon[k];
  }
  lijnPositie = weightedSum / total - 3500;   // total > 0: de groep heeft minstens één zwarte sensor
  laatstePositie = lijnPositie;
  lijnGezien = true;
  kwijtSinds = 0;
}

// Meet alle sensoren KAL_METINGEN keer (2 ms ertussen) en neemt het gemiddelde.
// Duurt ongeveer 0,25 s; enkel toegelaten als de robot stilstaat.
// NIEUW: kalibreert de reflectie (uit - aan), dezelfde waarde als tijdens het rijden.
bool calibrate(bool zwart) {
  if (runRobot) {
    lastMessage = "Stop de robot eerst.";
    return false;
  }
  long som[AANTAL_SENSOREN] = {0};
  for (int j = 0; j < KAL_METINGEN; j++) {
    meetReflectie();
    for (int i = 0; i < AANTAL_SENSOREN; i++) som[i] += sensorRaw[i];
    delay(2);
  }
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    int16_t gem = som[i] / KAL_METINGEN;
    if (zwart) params.black[i] = gem;
    else       params.white[i] = gem;
  }
  dirty = true;
  flushParams();

  lastMessage = zwart ? "Zwart gekalibreerd: " : "Wit gekalibreerd: ";
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    lastMessage += String(zwart ? params.black[i] : params.white[i]);
    if (i < AANTAL_SENSOREN - 1) lastMessage += ", ";
  }
  Serial.println(lastMessage);
  return true;
}

void printSensors() {
  readSensors();
  calculatePosition();
  // NIEUW: kolommen leds uit / aan; reflectie = uit - aan
  Serial.println("sensor   uit   aan  refl   wit  zwart  norm");
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    Serial.printf("D%d     %5d %5d %5d %5d %5d  %4d\n", AANTAL_SENSOREN - i, sensorUit[i], sensorAan[i], sensorRaw[i],
                  params.white[i], params.black[i], sensorNorm[i]);
  }
  Serial.printf("Positie = %ld (%s%s)\n", lijnPositie, lijnGezien ? "lijn gezien" : "lijn kwijt",
                opKruispunt ? ", kruispunt" : "");
}

// ============================
// Seriele commando's
// ============================
void printParams() {
  Serial.println("===== PARAMETERS =====");
  Serial.printf("Kp        = %.3f\n", params.kp);   // AANGEPAST: 3 decimalen
  Serial.printf("Ki        = %.3f\n", params.ki);
  Serial.printf("Kd        = %.4f\n", params.kd);   // AANGEPAST: 4 decimalen (kleine Kd)
  Serial.printf("MaxSpeed  = %ld\n", (long)params.maxSpeed);
  Serial.printf("CycleTime = %lu us\n", (unsigned long)params.cycleTime);
  Serial.printf("Debug     = %s\n", params.debug ? "AAN" : "UIT");
  Serial.printf("Status    = %s\n", runRobot ? "RUN" : "STOP");
  Serial.printf("EEPROM    = %s\n", eepromOk ? "OK" : "NIET GEVONDEN");
  Serial.printf("Stuurrichting = %.0f\n", STUUR_RICHTING);   // AANGEPAST
  Serial.printf("IR-compensatie = %s (pin %d)\n", IR_COMPENSATIE ? "AAN" : "UIT", PIN_IR);   // NIEUW
  Serial.printf("Reset-oorzaak  = %s\n", resetOorzaak());                                   // NIEUW
  if (stopReden.length()) Serial.printf("Laatste stop   = %s\n", stopReden.c_str());        // NIEUW
  Serial.println("======================");
}

void printHelp() {
  Serial.println("Commando's:");
  Serial.println("  help | get | start | stop | save | defaults");
  Serial.println("  set kp|ki|kd <waarde>");
  Serial.println("  set speed <0-255>");
  Serial.println("  set cycle <1000-100000>  (us)");
  Serial.println("  debug on|off");
  Serial.println("  white | black            (kalibratie)");
  Serial.println("  sensors                  (leds uit/aan, reflectie, genormaliseerd, positie)");
}

void executeCommand(String cmd) {
  cmd.trim();
  cmd.toLowerCase();
  if (cmd.length() == 0) return;

  int sp = cmd.indexOf(' ');
  String name = (sp < 0) ? cmd : cmd.substring(0, sp);
  String rest = (sp < 0) ? "" : cmd.substring(sp + 1);
  rest.trim();

  if (name == "help") {
    printHelp();
  } else if (name == "get" || name == "status") {
    printParams();
  } else if (name == "start") {
    setRun(true, "serieel");
  } else if (name == "stop") {
    setRun(false, "serieel");
  } else if (name == "debug") {
    if (rest == "on")       setDebug(true);
    else if (rest == "off") setDebug(false);
    else                    setDebug(!params.debug);
  } else if (name == "set") {
    int sp2 = rest.indexOf(' ');
    if (sp2 < 0) {
      Serial.println("Gebruik: set <kp|ki|kd|speed|cycle> <waarde>");
    } else {
      String key = rest.substring(0, sp2);
      String val = rest.substring(sp2 + 1);
      val.trim();
      if (setParam(key, val)) {
        Serial.println("OK");
        if (runRobot) Serial.println("(wordt opgeslagen zodra de robot stopt)");
      } else {
        Serial.println(lastMessage);
      }
    }
  } else if (name == "save") {
    dirty = true;
    if (runRobot) Serial.println("Wordt opgeslagen zodra de robot stopt");
  } else if (name == "defaults") {
    setDefaults();
    dirty = true;
    Serial.println("Standaardwaarden ingesteld");
  } else if (name == "white") {
    if (!calibrate(false)) Serial.println(lastMessage);
  } else if (name == "black") {
    if (!calibrate(true)) Serial.println(lastMessage);
  } else if (name == "sensors") {
    printSensors();
  } else {
    Serial.println("Onbekend commando, typ: help");
  }
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (serialLine.length() > 0) {
        executeCommand(serialLine);
        serialLine = "";
      }
    } else if (serialLine.length() < 64) {
      serialLine += c;
    }
  }
}

// ============================
// Externe interrupt (knop)
// ============================
// De interrupt meldt enkel dat er een dalende flank was (knop gaat naar GND).
// AANGEPAST 12/12: handleButton() kijkt nu ook zelf elke loop naar de pin.
//   - de knop telt als ingedrukt als hij DEBOUNCE_MS onafgebroken laag is
//     (ook als de interrupt een flank gemist heeft of door storing al gezet was)
//   - daarna pas opnieuw "gewapend" als hij RELEASE_MS onafgebroken los is
//   -> 1 keer drukken = 1 keer wisselen tussen START en STOP
void IRAM_ATTR knopISR() {
  if (!knopFlag) {
    flankTijd = millis();
    knopFlag = true;
  }
}

void handleButton() {
  static bool vergrendeld = false;      // true = al gewisseld, wachten tot de knop los is
  static unsigned long laagSinds = 0;   // sinds wanneer de pin onafgebroken laag is (0 = niet laag)
  static unsigned long losSinds  = 0;   // sinds wanneer de pin onafgebroken hoog is (0 = niet hoog)
  bool laag = (digitalRead(PIN_KNOP) == LOW);
  unsigned long nu = millis();

  if (laag) {
    losSinds = 0;
    if (laagSinds == 0) laagSinds = knopFlag ? flankTijd : nu;   // flank van de interrupt = beginmoment
    if (laagSinds == 0) laagSinds = 1;                           // 0 is gereserveerd voor "niet laag"
  } else {
    laagSinds = 0;
    knopFlag = false;                   // flank zonder echte druk (prellen/storing) vergeten
    if (losSinds == 0) losSinds = nu;
  }

  if (!vergrendeld) {
    if (laag && nu - laagSinds >= DEBOUNCE_MS) {
      vergrendeld = true;
      knopFlag = false;
      setRun(!runRobot, "knop");
    }
  } else if (!laag && nu - losSinds >= RELEASE_MS) {
    vergrendeld = false;                // knop stabiel los -> volgende druk telt weer
  }
}

// ============================
// Webpagina
// ============================
// AANGEPAST: Kd-veld step 0.001 (kleine waarden), Kp/Ki step 0.01.
const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Line Follower</title>
  <style>
    body { font-family: Arial; max-width: 600px; margin: auto; padding: 20px; background: #f4f4f4; }
    .card { background: white; padding: 15px; border-radius: 12px; margin-bottom: 15px; box-shadow: 0 0 8px rgba(0,0,0,0.12); }
    .running { color: #28a745; font-weight: bold; }
    .stopped { color: #dc3545; font-weight: bold; }
    input { width: 100%; padding: 12px; font-size: 18px; margin: 5px 0 15px; box-sizing: border-box; }
    .mt { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; }
    .mt button { padding: 8px; font-size: 14px; margin-top: 0; }
    summary { font-weight: bold; cursor: pointer; }
    button { width: 100%; padding: 15px; font-size: 18px; margin-top: 8px; border: none; border-radius: 10px; font-weight: bold; color: white; cursor: pointer; }
    button:disabled { opacity: 0.4; cursor: not-allowed; }
    .save { background: #2196F3; } .start { background: #28a745; } .stop { background: #dc3545; } .debug { background: #ff9800; }
    h1 { text-align: center; }
    .white { background: #9e9e9e; } .black { background: #212121; } .orange { background: #ff9800; }
    table { width: 100%; border-collapse: collapse; font-size: 15px; }
    th, td { padding: 4px; text-align: right; border-bottom: 1px solid #eee; }
    th:first-child, td:first-child { text-align: left; }
    .bar { background: #ddd; height: 12px; border-radius: 6px; width: 100px; display: inline-block; vertical-align: middle; }
    .bar div { background: #212121; height: 12px; border-radius: 6px; }
    /* 11/12: live weergave van de lijn onder de sensoren */
    .strook { position: relative; height: 120px; background: #fafafa; border: 1px solid #ccc; border-radius: 8px; overflow: hidden; }
    .zwartelijn { position: absolute; top: 0; bottom: 0; width: 16%; margin-left: -8%; left: 50%; background: #111; transition: left .15s linear; }
    .zwartelijn.weg { background: repeating-linear-gradient(45deg, #dc3545 0 6px, transparent 6px 12px); opacity: .35; }
    .vakjes { position: absolute; left: 5%; right: 5%; bottom: 8px; height: 56px; display: grid; grid-template-columns: repeat(8, 1fr); gap: 4px; }
    .vakje { position: relative; background: rgba(255,255,255,.9); border: 1px solid #777; border-radius: 4px; overflow: hidden; }
    .vakje div { position: absolute; left: 0; right: 0; bottom: 0; height: 0; background: #ff9800; transition: height .15s linear; }
    .vakje span { position: absolute; top: 2px; left: 0; right: 0; text-align: center; font-size: 11px; font-weight: bold; color: #333; }
    .lijntekst { display: flex; justify-content: space-between; font-size: 14px; margin-top: 6px; }
  </style>
</head>
<body>
  <h1>Line Follower</h1>

  <div class="card"><span id="msg" style="color:green;font-weight:bold;"></span>&nbsp;</div>

  <!-- 11/12: wat de sensoren nu zien. Zwarte balk = berekende lijnpositie, oranje = hoe zwart elke sensor ziet -->
  <div class="card">
    <div class="strook">
      <div class="zwartelijn" id="zlijn"></div>
      <div class="vakjes" id="vakjes"></div>
    </div>
    <div class="lijntekst"><span>D8 (links)</span><b id="lijnstat">...</b><span>D1 (rechts)</span></div>
  </div>

  <div class="card">
    <h2>PID Instellingen</h2>
    Kp [-]<input type="number" step="0.01" min="0" max="50" id="kp">
    Ki [-]<input type="number" step="0.01" min="0" max="50" id="ki">
    Kd [-]<input type="number" step="0.001" min="0" max="100" id="kd">
    Max Speed [0 - 255]<input type="number" min="0" max="255" id="speed">
    Cycle Time [&micro;s]<input type="number" min="1000" max="100000" id="cycle">
    <button class="save" id="save" onclick="save()">OPSLAAN</button>
  </div>

  <div class="card">
    <h2>Robot Bediening</h2>
    <button class="start" onclick="cmd('/start')">START</button>
    <button class="stop" onclick="cmd('/stop')">STOP</button>
    <button class="debug" onclick="cmd('/debug')">DEBUG AAN / UIT</button>
  </div>

  <div class="card">
    <h2>Sensoren</h2>
    <button class="white" id="calw" onclick="cal('/calibrateWhite')">KALIBREER WIT</button>
    <button class="black" id="calb" onclick="cal('/calibrateBlack')">KALIBREER ZWART</button>
    <p><b>Lijnpositie:</b> <span id="pos">...</span> &nbsp;(-2500 = links/D7, 0 = midden, +2500 = rechts/D2; D1 en D8 niet gebruikt)</p>
    <p style="font-size:13px">uit/aan = meting met IR-leds uit/aan, refl = uit - aan (boven wit moet uit duidelijk hoger zijn dan aan)</p>
    <table>
      <thead><tr><th>sensor</th><th>uit</th><th>aan</th><th>refl</th><th>wit</th><th>zwart</th><th>norm</th><th></th></tr></thead>
      <tbody id="sens"></tbody>
    </table>
  </div>

  <div class="card">
    <h2>Status</h2>
    <p><b>Status:</b> <span id="state">...</span></p>
    <p><b>Debug:</b> <span id="dbg">...</span></p>
    <p><b>Motoren:</b> links <span id="ml">0</span>, rechts <span id="mr">0</span></p>
    <p><b>Knop (GPIO11):</b> <span id="knop">...</span></p>
    <p><b>Cycli sinds start:</b> <span id="cyc">0</span></p>
    <p><b>EEPROM:</b> <span id="eep">...</span></p>
    <p><b>Basissnelheid:</b> <span id="bas">0</span> &nbsp; <b>Kruispunten:</b> <span id="kru">0</span></p>
    <p><b>Rekentijd cyclus:</b> <span id="rek">0</span> &micro;s</p>
    <p><b>Laatste stop:</b> <span id="stp" class="stopped">-</span></p>
    <p><b>Reset-oorzaak:</b> <span id="rst">...</span></p>
  </div>

  <details class="card">
    <summary>Motortest (alleen vooruit; robot stilstaand, wielen vrij)</summary>
    <p style="margin:6px 0">Snelheid: <b id="tsv">100</b> (max 180)</p>
    <input type="range" id="tsnel" min="40" max="180" value="100" style="width:100%" oninput="$('tsv').textContent=this.value">
    <div class="mt">
      <button class="debug" onclick="mt('lv')">Links vooruit</button>
      <button class="debug" onclick="mt('rv')">Rechts vooruit</button>
      <button class="debug" onclick="mt('bv')" style="grid-column: span 2;">Beide vooruit</button>
    </div>
    <button class="stop" onclick="mt('s')">STOP MOTORTEST</button>
  </details>

  <script>
    let filled = false;
    const $ = id => document.getElementById(id);

    // 11/12: 8 sensorvakjes aanmaken (D8 links, D1 rechts)
    const vakjes = [];
    for (let i = 0; i < 8; i++) {
      const v = document.createElement('div');
      v.className = 'vakje';
      v.innerHTML = '<div></div><span>' + (8 - i) + '</span>';
      $('vakjes').appendChild(v);
      vakjes.push(v.firstChild);
    }

    // positie -3500 (links) .. +3500 (rechts) -> horizontale plaats in % van de strook
    // (vakjes tussen 5 % en 95 %, elk 11,25 % breed; midden van D1 = 10,6 %)
    function toonLijn(s) {
      for (let i = 0; i < 8; i++) vakjes[i].style.height = (s.norm[i] / 10) + '%';
      const pct = 5 + 11.25 * (s.pos / 1000 + 4);
      $('zlijn').style.left = Math.max(0, Math.min(100, pct)) + '%';
      $('zlijn').classList.toggle('weg', !s.gezien);
      $('lijnstat').textContent = !s.gezien ? 'lijn kwijt' : (s.kruis ? 'kruispunt' : 'positie ' + s.pos);
    }

    async function refresh() {
      try {
        const s = await (await fetch('/status')).json();
        $('state').textContent = s.run ? 'ROBOT ACTIEF' : 'ROBOT GESTOPT';
        $('state').className = s.run ? 'running' : 'stopped';
        $('dbg').textContent = s.debug ? 'AAN' : 'UIT';
        $('cyc').textContent = s.cycles;
        $('ml').textContent = s.ml;
        $('knop').textContent = s.knop ? 'INGEDRUKT' : 'los';   // 12/12: test of de ESP de knop ziet
        $('mr').textContent = s.mr;
        $('eep').textContent = s.eeprom ? 'OK' : 'NIET GEVONDEN';
        $('save').disabled = s.run;
        $('calw').disabled = s.run;
        $('calb').disabled = s.run;
        $('pos').textContent = s.pos + (s.kruis ? ' (kruispunt)' : '');
        toonLijn(s);
        $('bas').textContent = s.basis;
        $('kru').textContent = s.nkruis;
        $('rek').textContent = s.rek;
        $('stp').textContent = s.stop || '-';
        $('rst').textContent = s.reset;
        let rows = '';
        for (let i = 0; i < s.raw.length; i++) {
          rows += '<tr><td>D' + (8 - i) + '</td><td>' + s.uit[i] + '</td><td>' + s.aan[i] +
                  '</td><td>' + s.raw[i] + '</td><td>' + s.white[i] +
                  '</td><td>' + s.black[i] + '</td><td>' + s.norm[i] +
                  '</td><td><div class="bar"><div style="width:' + (s.norm[i] / 10) + '%"></div></div></td></tr>';
        }
        $('sens').innerHTML = rows;
        if (!filled) {
          $('kp').value = s.kp; $('ki').value = s.ki; $('kd').value = s.kd;
          $('speed').value = s.speed; $('cycle').value = s.cycle;
          filled = true;
        }
      } catch (e) {
        $('state').textContent = 'GEEN VERBINDING';
        $('state').className = 'stopped';
      }
    }

    async function cmd(path) {
      const r = await fetch(path);
      const tekst = await r.text();
      if (tekst !== 'OK') $('msg').textContent = tekst;
      refresh();
    }

    async function mt(k) {
      const r = await fetch('/mtest?k=' + k + '&v=' + $('tsnel').value);
      $('msg').textContent = await r.text();
    }

    async function cal(path) {
      $('msg').textContent = 'Bezig met kalibreren...';
      const r = await fetch(path);
      $('msg').textContent = await r.text();
      refresh();
    }

    async function save() {
      const q = new URLSearchParams({
        kp: $('kp').value, ki: $('ki').value, kd: $('kd').value,
        speed: $('speed').value, cycle: $('cycle').value
      });
      const r = await fetch('/save?' + q);
      $('msg').textContent = await r.text();
      filled = false;
      refresh();
    }

    setInterval(refresh, 500);
    refresh();
  </script>
</body>
</html>
)rawliteral";

void handleRoot() {
  server.send(200, "text/html", PAGE);
}

// voegt "naam":[a,b,c,...] toe aan de JSON-tekst
void jsonArray(String& j, const char* naam, const int* v) {
  j += ",\""; j += naam; j += "\":[";
  for (int i = 0; i < AANTAL_SENSOREN; i++) {
    if (i) j += ",";
    j += String(v[i]);
  }
  j += "]";
}

void handleStatus() {
  int w[AANTAL_SENSOREN], b[AANTAL_SENSOREN];
  for (int i = 0; i < AANTAL_SENSOREN; i++) { w[i] = params.white[i]; b[i] = params.black[i]; }

  String j;
  j.reserve(900);
  j += "{\"run\":";      j += runRobot ? "true" : "false";
  j += ",\"debug\":";    j += params.debug ? "true" : "false";
  j += ",\"kp\":";       j += String(params.kp, 3);   // AANGEPAST: was 2 decimalen
  j += ",\"ki\":";       j += String(params.ki, 3);
  j += ",\"kd\":";       j += String(params.kd, 4);   // AANGEPAST: kleine Kd ging verloren bij OPSLAAN
  j += ",\"speed\":";    j += String((long)params.maxSpeed);
  j += ",\"cycle\":";    j += String((unsigned long)params.cycleTime);
  j += ",\"cycles\":";   j += String((unsigned long)cycleCount);
  j += ",\"eeprom\":";   j += eepromOk ? "true" : "false";
  j += ",\"pos\":";      j += String(lijnPositie);
  j += ",\"ml\":";       j += String(motorL);
  j += ",\"mr\":";       j += String(motorR);
  // NIEUW 09/12 (teksten bevatten geen aanhalingstekens)
  j += ",\"basis\":";    j += String((int)huidigeBasis);
  j += ",\"kruis\":";    j += opKruispunt ? "true" : "false";
  j += ",\"gezien\":";   j += lijnGezien ? "true" : "false";
  j += ",\"knop\":";     j += (digitalRead(PIN_KNOP) == LOW) ? "true" : "false";   // 12/12
  j += ",\"nkruis\":";   j += String((unsigned long)aantalKruispunten);
  j += ",\"rek\":";      j += String(rekentijdUs);
  j += ",\"stop\":\"";   j += stopReden;       j += "\"";
  j += ",\"reset\":\"";  j += resetOorzaak();  j += "\"";
  jsonArray(j, "uit",   sensorUit);
  jsonArray(j, "aan",   sensorAan);
  jsonArray(j, "raw",   sensorRaw);
  jsonArray(j, "norm",  sensorNorm);
  jsonArray(j, "white", w);
  jsonArray(j, "black", b);
  j += "}";
  server.send(200, "application/json", j);
}

void handleSave() {
  if (runRobot) {
    server.send(409, "text/plain", "Stop de robot eerst.");
    return;
  }
  const char* keys[] = {"kp", "ki", "kd", "speed", "cycle"};
  bool ok = true;
  for (int i = 0; i < 5; i++) {
    if (server.hasArg(keys[i])) {
      if (!setParam(String(keys[i]), server.arg(keys[i]))) { ok = false; break; }
    }
  }
  if (!ok) {
    server.send(400, "text/plain", lastMessage);
    return;
  }
  flushParams();
  server.send(200, "text/plain", eepromOk ? "Instellingen opgeslagen." : "Toegepast, maar EEPROM niet gevonden.");
}

void handleStart() { setRun(true, "web"); server.send(200, "text/plain", runRobot ? "OK" : lastMessage); }
void handleStop()  { setRun(false, "web"); server.send(200, "text/plain", "OK"); }
void handleDebug() { setDebug(!params.debug); server.send(200, "text/plain", "OK"); }

void handleCalibrateWhite() {
  if (calibrate(false)) server.send(200, "text/plain", lastMessage);
  else                  server.send(409, "text/plain", lastMessage);
}

void handleMotorTest() {
  if (runRobot) { server.send(409, "text/plain", "Stop de robot eerst."); return; }
  String k = server.arg("k");
  int v = server.arg("v").toInt();
  if (v < 0) v = 0;
  if (v > MAX_PWM) v = MAX_PWM;
  int l = 0, r = 0;
  if      (k == "lv") { l =  v; }
  else if (k == "rv") { r =  v; }
  else if (k == "bv") { l =  v; r =  v; }
  else if (k != "s")  { server.send(400, "text/plain", "Onbekend commando"); return; }
  testL = l; testR = r;
  motorL = l; motorR = r;
  testTot = (k == "s" || (l == 0 && r == 0)) ? 0 : millis() + TEST_MS;
  if (testTot == 0) { motorenStop(); lastMessage = "Test gestopt."; }
  else lastMessage = String("Motortest ") + k + " snelheid " + String(v) + (MOTOREN_AAN ? "" : " (MOTOREN_AAN staat uit)");
  server.send(200, "text/plain", lastMessage);
}

void handleCalibrateBlack() {
  if (calibrate(true)) server.send(200, "text/plain", lastMessage);
  else                 server.send(409, "text/plain", lastMessage);
}

// ============================
// Cyclus: sensoren lezen, PID, motoren (AANGEPAST: commentaar)
// ============================
// NIEUW 09/12: gewenste basissnelheid
//   lijn kwijt                        -> maxSpeed x KWIJT_FACTOR
//   grote fout of fout groeit snel    -> bochtsnelheid (meteen remmen)
//   anders                            -> trager naarmate de fout groter is
//   lang genoeg recht                 -> boost
//   eerste START_MS na start          -> nooit sneller dan bochtsnelheid
float gewensteSnelheid(float e) {
  float vmax  = (float)params.maxSpeed;
  float bocht = vmax * (1.0f - BOCHT_REM);
  unsigned long nu = millis();

  if (!lijnGezien) { rechtSinds = 0; return vmax * KWIJT_FACTOR; }
  if (fabsf(e) > E_BOCHT || fabsf(dFilt) > D_REM) { rechtSinds = 0; return bocht; }

  float v = vmax * (1.0f - BOCHT_REM * fabsf(e));
  if (fabsf(e) < E_RECHT) {
    if (rechtSinds == 0) rechtSinds = nu;
    if (nu - rechtSinds >= BOOST_NA_MS) v = vmax * BOOST;
  } else {
    rechtSinds = 0;
  }
  if (nu - startTijd < START_MS && v > bocht) v = bocht;
  if (v > MAX_PWM) v = MAX_PWM;
  return v;
}

void cycle() {
  unsigned long cyclusStart = micros();   // NIEUW: rekentijd meten
  cycleCount++;

  readSensors();          // elke cyclus: ruw + genormaliseerd
  calculatePosition();    // lijnpositie = input voor de PID

  uint32_t ticksPerSeconde = 1000000UL / params.cycleTime;
  uint32_t halveperiode = ticksPerSeconde / 2;      // led knippert aan 1 Hz
  if (halveperiode == 0) halveperiode = 1;

  static unsigned long vorigeUs = 0;
  unsigned long nuUs = micros();
  float dt = (float)(nuUs - vorigeUs) / 1000000.0f;
  vorigeUs = nuUs;
  if (dt < 0.0005f) dt = 0.0005f;
  if (dt > 0.1f)    dt = 0.1f;

  if (runRobot) {
    if (cycleCount % halveperiode == 0) ledState = !ledState;

    if (!lijnGezien && kwijtSinds != 0 && millis() - kwijtSinds > KWIJT_MS) {
      stopMet("Gestopt: lijn " + String(KWIJT_MS) + " ms kwijt.");   // NIEUW: stopreden op de pagina
    } else {
      float e = STUUR_RICHTING * (float)lijnPositie / (float)MAX_POS;   // -1 .. +1
      float d = havePrev ? (e - prevE) / dt : 0.0f;
      prevE = e;
      havePrev = true;
      dFilt += 0.3f * (d - dFilt);                     // afgeleide licht uitmiddelen

      // NIEUW: dode zone – kleine fouten (±1 mm) niet bijsturen, zo geen gewiebel op rechte stukken
      float eReg = (fabsf(e) < DODE_ZONE) ? 0.0f : e;
      integraal = clampf(integraal + eReg * dt, -1.0f, 1.0f);

      float stuur = clampf(params.kp * eReg + params.ki * integraal + params.kd * dFilt, -1.0f, 1.0f);

      // NIEUW: remmen gaat meteen, optrekken geleidelijk (VERSNELLING PWM per seconde)
      float doel = gewensteSnelheid(e);
      if (doel < huidigeBasis) huidigeBasis = doel;
      else                     huidigeBasis = min(doel, huidigeBasis + VERSNELLING * dt);

      // stuur > 0: linker wiel sneller, rechter wiel trager
      // Het binnenste wiel gaat nooit achteruit (minimum 0, IN2/IN4 hangen toch aan GND).
      float vl = huidigeBasis * (1.0f + stuur) * SCHAAL_L;
      float vr = huidigeBasis * (1.0f - stuur) * SCHAAL_R;
      motorL = (int)clampl((long)vl, 0, MAX_PWM);   // AANGEPAST: begrensd op MAX_PWM (pagina toont echte waarde)
      motorR = (int)clampl((long)vr, 0, MAX_PWM);

      // 14/12: het snelste (buitenste) wiel krijgt minstens MIN_PWM, anders blijft de robot
      // in een scherpe bocht staan (N20 draait niet bij een lage PWM). Beide wielen worden in
      // dezelfde verhouding opgeschaald, zodat de bocht even scherp blijft.
      int buiten = max(motorL, motorR);
      if (buiten == 0) {
        motorL = motorR = MIN_PWM;
      } else if (buiten < MIN_PWM) {
        motorL = motorL * MIN_PWM / buiten;
        motorR = motorR * MIN_PWM / buiten;
      }
      aandrijven(PIN_IN1, motorL);
      aandrijven(PIN_IN3, motorR);
    }
  } else {
    ledState = false;
    if (testTot != 0 && (long)(millis() - testTot) < 0) {
      aandrijven(PIN_IN1, testL);
      aandrijven(PIN_IN3, testR);
    } else if (testTot != 0) {     // AANGEPAST: enkel 1x stoppen na de test, niet elke cyclus analogWrite
      testTot = 0;
      motorenStop();
    }
  }

  if (PIN_LED >= 0) digitalWrite(PIN_LED, ledState);

  if (params.debug && cycleCount % ticksPerSeconde == 0) {
    Serial.printf("[debug] cyclus %lu, status %s, led %d, positie %ld, motoren %d/%d\n",
                  (unsigned long)cycleCount, runRobot ? "RUN" : "STOP", ledState ? 1 : 0, lijnPositie,
                  motorL, motorR);   // AANGEPAST: motorwaarden erbij
  }

  // NIEUW 09/12: duurt de cyclus zelf langer dan 2 x de cyclustijd, dan klopt de regeling niet meer.
  // Na TE_TRAAG_MAX keer na elkaar stopt de robot.
  rekentijdUs = micros() - cyclusStart;
  if (runRobot && rekentijdUs > 2UL * params.cycleTime) {
    if (++teTraag >= TE_TRAAG_MAX) {
      stopMet("Gestopt: cyclus te traag (" + String(rekentijdUs) + " us bij cyclustijd " +
              String((unsigned long)params.cycleTime) + " us).");
    }
  } else {
    teTraag = 0;
  }
}

// ============================
// setup en loop
// ============================
void setup() {
  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN3, OUTPUT);
  // NIEUW 09/12: GPIO12 stuurt nu de IR-leds van de QTR-8A (LEDON). GPIO3 blijft vrije ingang.
  // 09/12: IR_COMPENSATIE = false -> GPIO12 blijft ingang (stuurt niets: veilig bij kortsluiting naar GND)
  if (IR_COMPENSATIE) {
    pinMode(PIN_IR, OUTPUT);
    digitalWrite(PIN_IR, HIGH);
  } else {
    pinMode(PIN_IR, INPUT);
  }
  pinMode(3, INPUT);
  motorenStop();

  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("Linefollower finale code (testversie)");   // AANGEPAST
  Serial.printf("Reset-oorzaak: %s\n", resetOorzaak());     // NIEUW

  pinMode(PIN_KNOP, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_KNOP), knopISR, FALLING);

  if (PIN_LED >= 0) pinMode(PIN_LED, OUTPUT);

  analogReadResolution(12);   // 0 - 4095
  analogSetAttenuation(ADC_11db);   // volledig bereik tot ±3,1 V

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(100000);   // 100 kHz (AANGEPAST commentaar: pull-ups zitten op de EEPROM-module)
  delay(50);
  for (int poging = 0; poging < 3 && !eepromOk; poging++) {
    eepromOk = eepromDetect();
    if (!eepromOk) delay(20);
  }
  if (!eepromOk) Serial.println("WAARSCHUWING: EEPROM niet gevonden (controleer SDA/SCL en A0-A2)");

  loadParams();
  validateParams();

  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_SSID, WIFI_PASS);
  // 09/12: stabielere verbinding. De SuperMini heeft een kleine antenne die bij vol vermogen
  // slecht werkt; lager vermogen = stabieler en minder stroompieken (bereik blijft enkele meters).
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  WiFi.setSleep(false);
  Serial.print("Wifi: ");
  Serial.print(WIFI_SSID);
  Serial.print("  IP: ");
  Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.on("/save", handleSave);
  server.on("/start", handleStart);
  server.on("/stop", handleStop);
  server.on("/debug", handleDebug);
  server.on("/calibrateWhite", handleCalibrateWhite);
  server.on("/calibrateBlack", handleCalibrateBlack);
  server.on("/mtest", handleMotorTest);
  server.begin();

  printParams();
  Serial.println("Typ 'help' voor de commando's");
  lastCycleStart = micros();
}

void loop() {
  server.handleClient();
  handleSerial();
  handleButton();
  flushParams();

  unsigned long nu = micros();
  if ((unsigned long)(nu - lastCycleStart) >= params.cycleTime) {
    lastCycleStart = nu;
    cycle();
  }
}
