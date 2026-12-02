# basis programma

volgende zaken werken samen in dit programma:

* instelbare parameters via seriële commando's en via de webpagina
  * cyclustijd
  * debug on/off
  * start/stop
* parameters worden opgeslagen in een externe EEPROM (I2C)
* start/stop kan ook met een drukknop via een externe interrupt
* draadloze communicatie (wifi access point + webpagina)

In de cyclus komen later het uitlezen van de sensoren, de PID-regeling en de aansturing van de motoren (zie [finale code](../finaal/)).

## code

[basisprogramma/basisprogramma.ino](basisprogramma/basisprogramma.ino)

Arduino IDE: board **ESP32S3 Dev Module**, **USB CDC On Boot: Enabled**.
Staat USB CDC uit, dan gebruikt `Serial` de pinnen TX (GPIO43) en RX (GPIO44), en daar hangt de EEPROM.

## aansluitingen

| functie | ESP32-S3 SuperMini |
|---|---|
| EEPROM SDA | RX (GPIO44) |
| EEPROM SCL | TX (GPIO43) |
| start/stop-knop | GPIO11, andere kant naar GND (interne pull-up) |

Zie het [elektrisch schema](../../technische%20tekeningen/elektronisch/).

## werking

| onderdeel | uitwerking |
|---|---|
| cyclus | vaste cyclustijd in µs met `micros()`, zonder `delay()`: `loop()` blijft de webserver, de seriële poort en de knop afhandelen |
| debug | met debug aan wordt elke seconde het cyclusnummer en de status naar de seriële monitor gestuurd |
| EEPROM | AT24C256 op I2C (100 kHz). Het adres (0x50 – 0x57) wordt automatisch gezocht. Alle parameters staan samen op adres 0, met een vaste herkenningswaarde en een checksum: is de EEPROM leeg of ongeldig, dan worden de standaardwaarden gebruikt en meteen opgeslagen. Na het schrijven wordt gewacht tot de EEPROM klaar is (ACK polling) |
| opslaan | gewijzigde parameters worden pas weggeschreven als de robot stilstaat |
| interrupt | de knop geeft een interrupt op de dalende flank. De interrupt zet enkel een vlag; in `loop()` wordt gecontroleerd of de knop na 30 ms nog ingedrukt is en wordt gewacht tot hij 50 ms stabiel los is (ontdenderen). Elke druk wisselt tussen start en stop |
| wifi | de robot maakt een eigen netwerk `LineFollower`; de webpagina staat op `192.168.4.1` |

## seriële commando's

115200 baud, elk commando afsluiten met Enter.

| commando | functie |
|---|---|
| `help` | lijst met commando's |
| `get` | alle parameters en de status |
| `set kp <waarde>` | Kp instellen (0 – 50) |
| `set ki <waarde>` | Ki instellen (0 – 50) |
| `set kd <waarde>` | Kd instellen (0 – 100) |
| `set speed <waarde>` | maximale snelheid (0 – 255) |
| `set cycle <waarde>` | cyclustijd in µs (100 – 100000) |
| `debug on` / `debug off` | debug-uitvoer aan / uit (`debug` zonder waarde wisselt) |
| `start` / `stop` | robot starten / stoppen |
| `save` | parameters opslaan in de EEPROM |
| `defaults` | standaardwaarden terugzetten |

## standaardwaarden

| parameter | waarde |
|---|---|
| kp | 0,30 |
| ki | 0,00 |
| kd | 2,00 |
| speed | 180 |
| cycle | 1000 µs |
| debug | uit |

## webpagina

* PID-instellingen, maximale snelheid en cyclustijd aanpassen en opslaan (opslaan kan enkel als de robot stilstaat)
* knoppen START, STOP en DEBUG AAN / UIT
* status: robot actief of gestopt, debug, aantal cycli sinds de start, EEPROM gevonden of niet
* de pagina vraagt elke 0,5 s de status op (`/status`) zonder te herladen

## resultaat

*(in te vullen na de test: start/stop met knop, seriële monitor en webpagina; parameters behouden na uit- en aanzetten; screenshot seriële monitor en webpagina)*
