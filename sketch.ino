/*
  Station météo connectée - ESP32
  --------------------------------
  - Mesure la température et l'humidité (DHT22) et la luminosité (photorésistance)
  - Affiche les mesures sur un écran OLED 128x64 (3 pages, bouton pour changer)
  - Alerte locale (LED RGB + buzzer) quand la température dépasse un seuil
  - Envoie les mesures en JSON par MQTT toutes les 2 secondes
  - Reçoit des commandes à distance (nouveau seuil, mode silencieux) depuis le tableau de bord web

  Simulation : https://wokwi.com (Wi-Fi « Wokwi-GUEST »)
  Auteur : Blerito
*/

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <DHTesp.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>

// ---------- Réglages ----------
const char* WIFI_SSID     = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";
const char* MQTT_BROKER   = "broker.hivemq.com";
const uint16_t MQTT_PORT  = 1883;
const char* TOPIC_DATA    = "blerito/station-meteo/demo/mesures";
const char* TOPIC_CMD     = "blerito/station-meteo/demo/commandes";
const char* TOPIC_STATUS  = "blerito/station-meteo/demo/etat";

const unsigned long PERIODE_MESURE_MS = 2000;

// ---------- Broches ----------
const int PIN_DHT    = 15;
const int PIN_LDR    = 34;   // sortie analogique du module photorésistance
const int PIN_BOUTON = 4;
const int PIN_LED_R  = 25;
const int PIN_LED_G  = 26;
const int PIN_LED_B  = 27;
const int PIN_BUZZER = 13;

// ---------- Objets ----------
DHTesp dht;
Adafruit_SSD1306 ecran(128, 64, &Wire, -1);
WiFiClient clientWifi;
PubSubClient mqtt(clientWifi);

// ---------- État ----------
struct Mesure {
  float temperature = NAN;
  float humidite = NAN;
  float lux = 0;
};
Mesure derniere;
float seuilAlerte = 30.0;     // °C, modifiable à distance
bool silencieux = false;      // coupe le buzzer
bool alerteActive = false;
int page = 0;                 // 0 = résumé, 1 = détails, 2 = réseau
unsigned long dernierEnvoi = 0;
unsigned long dernierAppui = 0;
unsigned long derniereTentativeMqtt = 0;
uint32_t messagesEnvoyes = 0;

// Conversion de la tension du module photorésistance en lux (modèle du capteur Wokwi)
float lireLux() {
  const float GAMMA = 0.7;
  const float RL10 = 50;
  int brut = analogRead(PIN_LDR);
  float tension = brut / 4095.0 * 3.3;
  if (tension >= 3.29) return 0;
  float resistance = 2000 * tension / (1 - tension / 3.3);
  return pow(RL10 * 1e3 * pow(10, GAMMA) / resistance, 1 / GAMMA);
}

void couleurLed(bool r, bool g, bool b) {
  digitalWrite(PIN_LED_R, r);
  digitalWrite(PIN_LED_G, g);
  digitalWrite(PIN_LED_B, b);
}

// ---------- Wi-Fi et MQTT ----------
void connecterWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 6);
  ecran.clearDisplay();
  ecran.setCursor(0, 0);
  ecran.setTextSize(1);
  ecran.println("Connexion Wi-Fi...");
  ecran.display();
  unsigned long debut = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - debut < 15000) {
    delay(250);
  }
  Serial.printf("Wi-Fi : %s\n", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "echec");
}

void recevoirCommande(char* topic, byte* contenu, unsigned int longueur) {
  JsonDocument doc;
  if (deserializeJson(doc, contenu, longueur)) {
    Serial.println("Commande ignoree : JSON invalide");
    return;
  }
  if (doc["seuil"].is<float>()) {
    float s = doc["seuil"];
    if (s >= -20 && s <= 60) seuilAlerte = s;
  }
  if (doc["silencieux"].is<bool>()) silencieux = doc["silencieux"];
  Serial.printf("Commande recue : seuil=%.1f silencieux=%d\n", seuilAlerte, silencieux);
}

void maintenirMqtt() {
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) return;
  if (millis() - derniereTentativeMqtt < 3000) return;
  derniereTentativeMqtt = millis();
  String id = "station-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  // Message « hors ligne » envoyé par le serveur si la station se déconnecte
  if (mqtt.connect(id.c_str(), TOPIC_STATUS, 0, true, "hors-ligne")) {
    mqtt.publish(TOPIC_STATUS, "en-ligne", true);
    mqtt.subscribe(TOPIC_CMD);
    Serial.println("MQTT connecte");
  }
}

void publierMesure() {
  JsonDocument doc;
  doc["temperature"] = round(derniere.temperature * 10) / 10.0;
  doc["humidite"] = round(derniere.humidite * 10) / 10.0;
  doc["lux"] = round(derniere.lux);
  doc["seuil"] = seuilAlerte;
  doc["alerte"] = alerteActive;
  doc["silencieux"] = silencieux;
  doc["uptime"] = millis() / 1000;
  char tampon[200];
  size_t n = serializeJson(doc, tampon);
  if (mqtt.publish(TOPIC_DATA, tampon, n)) messagesEnvoyes++;
  Serial.println(tampon);
}

// ---------- Affichage ----------
void afficher() {
  ecran.clearDisplay();
  ecran.setTextColor(SSD1306_WHITE);
  ecran.setTextSize(1);
  ecran.setCursor(0, 0);
  const char* titres[] = {"STATION METEO", "DETAILS", "RESEAU"};
  ecran.print(titres[page]);
  ecran.setCursor(104, 0);
  ecran.print(mqtt.connected() ? "ON" : "--");
  ecran.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  if (isnan(derniere.temperature)) {
    ecran.setCursor(0, 28);
    ecran.print("Capteur DHT22 absent");
  } else if (page == 0) {
    ecran.setTextSize(2);
    ecran.setCursor(0, 16);
    ecran.printf("%.1f", derniere.temperature);
    ecran.setTextSize(1);
    ecran.print(" C");
    ecran.setTextSize(2);
    ecran.setCursor(0, 36);
    ecran.printf("%.0f", derniere.humidite);
    ecran.setTextSize(1);
    ecran.print(" %HR");
    ecran.setCursor(0, 56);
    ecran.printf("%.0f lux", derniere.lux);
    if (alerteActive) {
      ecran.fillRoundRect(80, 16, 48, 18, 3, SSD1306_WHITE);
      ecran.setTextColor(SSD1306_BLACK);
      ecran.setCursor(86, 21);
      ecran.print("ALERTE");
      ecran.setTextColor(SSD1306_WHITE);
    }
  } else if (page == 1) {
    ecran.setCursor(0, 16);
    ecran.printf("Temperature: %.1f C\n", derniere.temperature);
    ecran.printf("Humidite   : %.1f %%\n", derniere.humidite);
    ecran.printf("Lumiere    : %.0f lux\n", derniere.lux);
    ecran.printf("Seuil      : %.1f C\n", seuilAlerte);
    ecran.printf("Buzzer     : %s", silencieux ? "coupe" : "actif");
  } else {
    ecran.setCursor(0, 16);
    ecran.printf("Wi-Fi : %s\n", WiFi.status() == WL_CONNECTED ? "connecte" : "deconnecte");
    ecran.printf("IP    : %s\n", WiFi.localIP().toString().c_str());
    ecran.printf("MQTT  : %s\n", mqtt.connected() ? "connecte" : "en attente");
    ecran.printf("Envois: %lu\n", (unsigned long)messagesEnvoyes);
    ecran.printf("Uptime: %lu s", millis() / 1000);
  }
  ecran.display();
}

// ---------- Programme principal ----------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOUTON, INPUT_PULLUP);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  couleurLed(false, false, true);  // bleu : démarrage

  dht.setup(PIN_DHT, DHTesp::DHT22);
  if (!ecran.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("Ecran OLED introuvable");
  }
  connecterWifi();
  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setKeepAlive(90);       // tolère un simulateur plus lent que le temps réel
  mqtt.setBufferSize(512);
  mqtt.setCallback(recevoirCommande);
}

void loop() {
  maintenirMqtt();
  mqtt.loop();

  // Bouton : page suivante (anti-rebond 250 ms)
  if (digitalRead(PIN_BOUTON) == LOW && millis() - dernierAppui > 250) {
    dernierAppui = millis();
    page = (page + 1) % 3;
    afficher();
  }

  if (millis() - dernierEnvoi >= PERIODE_MESURE_MS) {
    dernierEnvoi = millis();
    TempAndHumidity th = dht.getTempAndHumidity();
    if (dht.getStatus() == DHTesp::ERROR_NONE) {
      derniere.temperature = th.temperature;
      derniere.humidite = th.humidity;
    }
    derniere.lux = lireLux();
    alerteActive = !isnan(derniere.temperature) && derniere.temperature >= seuilAlerte;

    // LED : rouge = alerte, vert = tout va bien, jaune = hors ligne
    if (alerteActive) couleurLed(true, false, false);
    else if (mqtt.connected()) couleurLed(false, true, false);
    else couleurLed(true, true, false);

    if (alerteActive && !silencieux) tone(PIN_BUZZER, 2000, 150);

    if (mqtt.connected()) publierMesure();
    afficher();
  }
}
