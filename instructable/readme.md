# Instructable

Een instructable is een stappenplan - zonder verdere uitleg - hoe je vertrekkend van de bill of materials en gebruik makend van de technische tekeningen de robot kan nabouwen. Ook de nodige stappen om de microcontroller te compileren en te uploaden staan beschreven.

Benodigdheden: [bill of materials](../bill%20of%20materials/readme.md) · [elektrisch schema](../technische%20tekeningen/elektronisch/readme.md) · [mechanische tekeningen](../technische%20tekeningen/mechanisch/readme.md) · [datasheets](../datasheets/readme.md)

### stap 1: voorbereiding
1. Bestel alle componenten uit de bill of materials.
2. Leg het gereedschap klaar: soldeerbout, soldeertin, draad, kniptang, striptang, schroevendraaier, multimeter, USB-C-datakabel, lader voor 18650-cellen.
3. Laad de twee 18650-cellen volledig op (buiten de robot).
4. Download of clone deze GitHub-repository.

### stap 2: mechanisch
5. Maak het chassis volgens de mechanische tekeningen.
6. Monteer de twee N20-motoren op het chassis.
7. Monteer de wielen op de motorassen.
8. Monteer de ball caster.
9. Monteer de batterijhouder.
10. Monteer de QTR-8A vooraan, met de sensoren ongeveer 3 mm boven de ondergrond.

### stap 3: solderen
11. Soldeer pinheaders op de ESP32-S3 SuperMini, de DRV8833-module, de QTR-8A en de EEPROM-module.
12. Soldeer op de QTR-8A de jumper **3.3V BYPASS** dicht.

### stap 4: voeding
13. Batterijhouder (+) → schakelaar.
14. Schakelaar → IN+ van de buck converter.
15. Batterijhouder (−) → IN− van de buck converter.
16. Plaats de cellen, zet de schakelaar aan en meet 3,3 V op OUT+ van de buck converter.
17. Zet de schakelaar uit en haal de cellen eruit.
18. OUT+ buck converter → 3V3 van de ESP32. **Niet** op 5V en **niet** op de B+/B−-pads van de ESP32.
19. OUT− buck converter → GND van de ESP32.
20. Power-led: 3V3 → 220 Ω → led → GND.

### stap 5: DRV8833-module en motoren
Pinout van de module: [DRV8833 module pinout](../datasheets/DRV8833%20module%20pinout.md).

21. VCC → schakelaar (batterijspanning, niet de 3,3 V).
22. GND → GND.
23. EEP → 3V3.
24. ULT: niet aansluiten.
25. IN1 → GPIO13.
26. IN3 → GPIO4.
27. IN2 → GND.
28. IN4 → GND.
29. OUT1 en OUT2 → linkermotor.
30. OUT3 en OUT4 → rechtermotor.

### stap 6: QTR-8A
31. VCC → 3V3.
32. GND → GND.
33. LEDON (IR) → GPIO12.
34. Sensoruitgangen:

| QTR-8A | ESP32-S3 |
|---|---|
| D1 | GPIO8 |
| D2 | GPIO9 |
| D3 | GPIO10 |
| D4 | GPIO7 |
| D5 | GPIO6 |
| D6 | GPIO5 |
| D7 | GPIO2 |
| D8 | GPIO1 |

35. Per sensoruitgang D1 … D8 een weerstand van 100 kΩ naar GND (volgens het elektrisch schema).

### stap 7: EEPROM-module (AT24C256)
36. VCC → 3V3.
37. GND → GND.
38. SDA → RX (GPIO44).
39. SCL → TX (GPIO43).
40. WP → GND.

### stap 8: start/stop-knop
41. Eén kant → GPIO11.
42. Andere kant → GND.

### stap 9: controle
43. Controleer elke verbinding met het elektrisch schema en de tabellen hierboven.
44. Controleer dat er geen soldeerresten tussen naburige pinnen zitten (vooral GPIO13 naast 3V3).
45. Meet zonder cellen: geen kortsluiting tussen 3V3 en GND, en geen kortsluiting tussen batterij + en GND.
46. Plaats de cellen in de batterijhouder.

### stap 10: software installeren
47. Installeer Arduino IDE 2.
48. Bestand → Voorkeuren → *Additional boards manager URLs*: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
49. Boards Manager → installeer **esp32** van Espressif Systems.

### stap 11: compileren en uploaden
50. Kopieer in `code/finaal/Finaal_test/` het bestand `secrets_example.h` naar `secrets.h`.
51. Vul in `secrets.h` een eigen wifi-naam en een wachtwoord van minstens 8 tekens in.
52. Open `code/finaal/Finaal_test/Finaal_test.ino` in Arduino IDE.
53. Tools:
    * Board: **ESP32S3 Dev Module**
    * USB CDC On Boot: **Enabled**
    * Port: de poort van de ESP32
54. Zet de schakelaar uit en verbind de ESP32 via USB-C met de computer.
55. Geen poort zichtbaar: houd BOOT ingedrukt, druk op RESET en laat beide los.
56. Klik op Verify.
57. Klik op Upload.
58. Druk op RESET.

> Upload de proof of concept H-brug niet op de afgewerkte robot: die stuurt ook IN2 en IN4, en die hangen hier aan GND.

### stap 12: testen
59. Open de Serial Monitor op 115200 baud en typ `get`: controleer dat de EEPROM gevonden is.
60. Typ `sensors` met de sensoren boven wit: kolom "uit" moet hoger zijn dan kolom "aan".
61. Verbind met het wifi-netwerk uit `secrets.h` en surf naar `192.168.4.1`.
62. Druk op de start/stop-knop en controleer dat de status op de webpagina wisselt.

### stap 13: kalibreren en rijden
63. Trek de USB-kabel uit en zet de schakelaar aan.
64. Houd alle sensoren boven wit en typ `white` (of kalibreer wit op de webpagina).
65. Houd alle sensoren boven zwart en typ `black` (of kalibreer zwart op de webpagina).
66. Stel Kp, Ki, Kd, speed en cycle in (zie de [gebruiksaanwijzing](../gebruiksaanwijzing/readme.md)).
67. Plaats de robot op de lijn.
68. Druk op de start/stop-knop.
