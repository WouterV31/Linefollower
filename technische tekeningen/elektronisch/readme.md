# elektronisch schema

Elektronisch schema van de plan B opstelling, getekend in EasyEDA (revisie 1.1, 05/12/2026).

![elektrisch schema line follower](elektrisch%20schema%20line%20follower.png)

* [elektrisch schema line follower.pdf](elektrisch%20schema%20line%20follower.pdf)
* afbeelding: [elektrisch schema line follower.png](elektrisch%20schema%20line%20follower.png)
* origineel EasyEDA-bestand (EasyEDA Pro): [elektrisch schema line follower.epro2](elektrisch%20schema%20line%20follower.epro2)

### pintoewijzing ESP32-S3 SuperMini

| ESP32-pin | aangesloten op | functie |
|---|---|---|
| GPIO1, 2, 5, 6, 7, 8, 9, 10 | QTR-8A D1 … D8 | sensoren (allemaal ADC1, werkt ook met wifi aan) |
| RX (GPIO44) | EEPROM SDA | I2C data |
| TX (GPIO43) | EEPROM SCL | I2C klok (`Wire.begin(44, 43)`) |
| GPIO13 | DRV8833 IN1 | motor M1 |
| GPIO12 | DRV8833 IN2 | motor M1 |
| GPIO4 | DRV8833 IN3 | motor M2 |
| GPIO3 | DRV8833 IN4 | motor M2 |
| GPIO11 | drukknop (andere kant naar GND, interne pull-up) | start/stop |
| 3V3 | buck converter OUT+ | voeding ESP32, QTR-8A, EEPROM |

* voeding: 2x 18650 Li-ion in serie (BT1, BT2, max. 8,4 V) → schakelaar → DRV8833 VCC en buck converter IN+; de buck converter maakt 3,3 V voor de rest
* alle GND's (batterij, DRV8833, buck in/uit, ESP32, QTR-8A, EEPROM) zijn met elkaar verbonden
* elke sensoruitgang D1 … D8 heeft een weerstand van 100 kΩ naar GND (R2 t/m R9)
* QTR-8A: VCC en IR aan 3,3 V
* DRV8833-module: EEP aan 3,3 V (driver altijd actief), ULT niet aangesloten
* EEPROM: AT24C256-module (VCC, GND, SDA, SCL, WP); VCC aan 3,3 V, WP aan GND (schrijven toegelaten). A0/A1/A2 en de pull-ups op SDA/SCL zitten op de module; het basisprogramma zoekt het adres (0x50 – 0x57) zelf af
* power-led met 220 Ω tussen 3,3 V en GND

### aanpassingen revisie 1.1
Na feedback van de docent:

- [x] VCC van de EEPROM aan 3V3 (hing aan GND)
- [x] EEPROM-pinnen gelijk aan de [proof of concept draadloze communicatie](../../code/proof%20of%20concepts/wireless%20communication/): SDA = RX (GPIO44), SCL = TX (GPIO43)
- [x] EEPROM getekend als module (VCC, GND, SDA, SCL, WP), naam AT24C256
- [x] microcontroller benoemd als ESP32-S3 SuperMini, pinnamen GPIO43/TX en GPIO44/RX
- [x] twee 18650-batterijen in serie in plaats van één
- [x] EEP van de DRV8833 aan 3V3
- [x] export als `.png` naast de `.pdf`
