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

Détails et contraintes : [specs/hardware.md](specs/hardware.md).

## État du projet

**Le relais n'émet rien pour l'instant.** Il récupère les prévisions et déroule ses envois « à blanc »,
amplificateurs coupés. La réception par la station n'est pas encore validée. La fréquence (466 MHz) n'est
pas libre en France, voir [specs/regulatory.md](specs/regulatory.md). Avancement :
[specs/status.md](specs/status.md).

## Installation

Il faut [PlatformIO](https://platformio.org) et un réseau Wi-Fi 2,4 GHz.

1. Brancher la carte par son port marqué USB, puis `pio run -e esp32c6 -t upload`.
2. Ouvrir la console série avec `pio device monitor`. Elle affiche le mot de passe du réseau de réglage.
3. Avec un téléphone, rejoindre le réseau Wi-Fi « StarMeteo ». Si la page ne s'ouvre pas seule, aller à
   http://192.168.4.1. Le réseau reste ouvert 10 minutes.
4. Indiquer le Wi-Fi, la latitude, la longitude et le département. La clé
   [Météo-France Vigilance](https://portail-api.meteofrance.fr/web/fr/api/DonneesPubliquesVigilance)
   est facultative et gratuite : elle sert à l'avis de tempête (vent ou orages, orange ou rouge).

La page d'état est ensuite à l'adresse http://starmeteo.local.

## Utilisation

- **Envois** : chaque jour à 00:01, 06:01, 12:01 et 18:01, quand la station écoute.
- **Bouton BOOT** : un appui court lance un envoi immédiat, un appui de 5 secondes rouvre les réglages.
- **LED** : bleue = réglages à faire ou en cours, orange = pas de Wi-Fi ou données de plus de 3 heures,
  rouge = erreur radio, éteinte = tout va bien.

Le mot de passe Wi-Fi et la clé sont enregistrés dans la mémoire de la carte, sans chiffrement.

## Données météo

Prévisions : [Open-Meteo.com](https://open-meteo.com) (CC BY 4.0). Vigilance :
[Météo-France](https://vigilance.meteofrance.fr).

## Licence

GPL-3.0, voir [LICENSE](LICENSE). Le protocole et les valeurs de registres proviennent de
[CelebWeather](https://github.com/obones/CelebWeather) (GPL-3.0).
