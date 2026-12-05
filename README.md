# Station météo connectée ESP32

Projet de démonstration : une station météo à base d'ESP32 qui mesure la température, l'humidité et la luminosité, les affiche sur un écran OLED et les envoie en temps réel à un tableau de bord web par MQTT. Le tableau de bord peut aussi renvoyer des commandes à la station.

**Tableau de bord en ligne :** https://blerito.github.io/esp32-station-meteo/

## Fonctionnalités

| Côté ESP32 | Côté web |
|---|---|
| Température et humidité (DHT22) | Mesures en direct, tendance ↗ ↘ |
| Luminosité en lux (photorésistance) | Graphique des 5 dernières minutes |
| Écran OLED 128×64, 3 pages (bouton) | Indicateurs de connexion (serveur, station) |
| LED RGB : vert = OK, rouge = alerte, jaune = hors ligne | Réglage du seuil d'alerte à distance |
| Buzzer d'alerte (coupable à distance) | Mode silencieux du buzzer |
| Envoi JSON toutes les 2 s par MQTT | Données simulées si la station est éteinte |
| Message « hors ligne » automatique (Last Will) | Adapté mobile |

## Matériel et câblage

| Composant | Broche ESP32 |
|---|---|
| DHT22 (données) | GPIO 15 |
| Module photorésistance (AO) | GPIO 34 |
| Écran OLED SSD1306 (I2C) | SDA GPIO 21, SCL GPIO 22 |
| Bouton « Page » | GPIO 4 (pull-up interne) |
| LED RGB (via 220 Ω) | R GPIO 25, G GPIO 26, B GPIO 27 |
| Buzzer | GPIO 13 |

## Essayer en simulation (sans matériel)

1. Ouvrez https://wokwi.com/projects/new/esp32.
2. Copiez `sketch.ino` et `diagram.json` dans les onglets du même nom.
3. Dans **Library Manager**, ajoutez les bibliothèques listées dans `libraries.txt`.
4. Lancez la simulation, puis ouvrez le tableau de bord : les mesures arrivent en quelques secondes.
5. Cliquez sur le capteur DHT22 dans Wokwi pour changer la température : au-delà du seuil, la LED passe au rouge et le buzzer sonne.

## Messages MQTT

Serveur public de test : `broker.hivemq.com` (port 1883 pour l'ESP32, WebSocket sécurisé 8884 pour le navigateur).

- `blerito/station-meteo/demo/mesures` : `{"temperature":24.5,"humidite":48,"lux":412,"seuil":30,"alerte":false,"silencieux":false,"uptime":125}`
- `blerito/station-meteo/demo/commandes` : `{"seuil":28.5,"silencieux":true}`
- `blerito/station-meteo/demo/etat` : `en-ligne` ou `hors-ligne` (message retenu)

Pour un vrai déploiement : serveur MQTT privé avec identifiants et TLS, et réseau Wi-Fi configuré dans `sketch.ino`.

---
Réalisé par [Blerito](https://blerito.github.io/portfolio/).
