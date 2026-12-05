# elektronisch schema

Elektronisch schema van de plan B opstelling, getekend in EasyEDA.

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

* elke sensoruitgang D1 … D8 heeft een weerstand van 100 kΩ naar GND (R2 t/m R9)
* de DRV8833 wordt rechtstreeks gevoed door de batterijen (na de schakelaar), de rest via de buck converter op 3,3 V
* power-led met 220 Ω tussen 3,3 V en GND
* ontkoppelcondensatoren 100 nF: C1 tussen 3V3 en GND van de ESP32, C2 tussen VCC en GND van de DRV8833
* EEPROM AT24C256: A0, A1, A2 en WP aan GND (I2C-adres 0x50, schrijven toegelaten)
* twee 18650-cellen in serie (BT1 en BT2, max. 8,4 V); BT1(-) is GND, BT2(+) gaat via de schakelaar naar de DRV8833 en de buck converter
* gemeenschappelijke GND: IN- en OUT- van de buck converter liggen op dezelfde massa
