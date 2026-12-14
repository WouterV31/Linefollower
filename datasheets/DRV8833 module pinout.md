# DRV8833-module pinout

Pinout van het **breakoutbord** (de module), niet van de chip zelf. Voor de chip: zie [DRV8833.pdf](DRV8833.pdf).

![pinout DRV8833-module](DRV8833%20module%20pinout.jpg)

*Bron afbeelding: [components101.com – DRV8833 Motor Driver Module](https://components101.com/node/2317).*

## pinnen

De pinnamen zijn die van het opschrift op de module (en van het symbool `DRV8833_MY` in het [elektrisch schema](../technische%20tekeningen/elektronisch/)).

| pin module | pin chip | functie | aansluiting in deze robot |
|---|---|---|---|
| VCC | VM | voedingsspanning motoren (2,7 – 10,8 V) | batterij + (2S Li-ion, na de schakelaar) |
| GND | GND | massa | GND (gemeenschappelijk met ESP32 en buck converter) |
| IN1 | AIN1 | ingang kanaal A | GPIO13 (PWM) |
| IN2 | AIN2 | ingang kanaal A | GND (robot rijdt enkel vooruit) |
| IN3 | BIN1 | ingang kanaal B | GPIO4 (PWM) |
| IN4 | BIN2 | ingang kanaal B | GND (robot rijdt enkel vooruit) |
| OUT1 | AOUT1 | uitgang kanaal A | linkermotor |
| OUT2 | AOUT2 | uitgang kanaal A | linkermotor |
| OUT3 | BOUT1 | uitgang kanaal B | rechtermotor |
| OUT4 | BOUT2 | uitgang kanaal B | rechtermotor |
| EEP | nSLEEP | enable: hoog = actief, laag = slaapstand (alle uitgangen uit) | aan 3,3 V, zodat de driver altijd actief is |
| ULT | nFAULT | foutmelding (open drain): wordt laag bij overstroom, oververhitting of te lage voedingsspanning | ongebruikt, of aan een vrije GPIO (met `INPUT_PULLUP`) om fouten te detecteren |

## aansturing per kanaal

Volgens de datasheet van de DRV8833 (kanaal A: IN1/IN2 → OUT1/OUT2, kanaal B: IN3/IN4 → OUT3/OUT4):

| IN1 | IN2 | OUT1 | OUT2 | motor |
|---|---|---|---|---|
| 0 | 0 | open | open | vrijloop (coast) |
| 1 | 0 | hoog | laag | vooruit |
| 0 | 1 | laag | hoog | achteruit |
| 1 | 1 | laag | laag | remmen |

Snelheid regelen: PWM op één ingang, de andere ingang laag (zo werkt de code in de [proof of concept H-brug](../code/proof%20of%20concepts/hbridge/)).

## aandachtspunten

* De logica-ingangen (IN1 – IN4, EEP) werken met de 3,3 V van de ESP32.
* Per kanaal max. 1,5 A continu (2 A piek) volgens de datasheet van de chip.
* Bij een open uitgang (vrijloop of slaapstand) meet een multimeter op OUT een willekeurige spanning (bv. de helft van VCC): dat is geen fout.
