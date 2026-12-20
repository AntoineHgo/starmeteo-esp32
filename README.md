# starmeteo-esp32
Relais POCSAG local pour stations météo La Crosse Star Météo (WD-xxxx) orphelines depuis l'arrêt du réseau e*Message — ESP32-C6 + RFM69

## Câblage (ESP32-C6-DevKitC-1 ↔ RFM69CW 433 MHz)

| RFM69CW | GPIO C6 |
|---|---|
| NSS | 18 |
| MOSI | 19 |
| MISO | 20 |
| SCK | 21 |
| RESET | 22 |
| DIO0 | 23 |
| DIO1 | 2 (optionnel) |

Bouton BOOT (GPIO9) : « Force refresh ». LED RGB (GPIO8) : état. Détails et contraintes :
[specs/hardware.md](specs/hardware.md).

## Licence

GPL-3.0, voir [LICENSE](LICENSE). Le protocole et les valeurs de registres proviennent de
[CelebWeather](https://github.com/obones/CelebWeather) (GPL-3.0).
