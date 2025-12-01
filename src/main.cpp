#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h> // Librería estable

// --- ¡EDITAR ESTO CON TU WIFI! ---
const char* ssid = "Mega-2.4G-03B1";
const char* password = "PfRmx6bPzx";

// --- Configuración de Pines ---
#define SENSOR_PIN   11  // Pin ANALÓGICO (ADC2) para el YL-69
#define RELAY_PIN    13  // Pin DIGITAL para el relé (bomba de agua)

// --- Calibración del Sensor YL-69 (TIERRA) ---
// Tienes que ajustar esto:
// 1. Mide el valor con el sensor AL AIRE (seco)
// 2. Mide el valor con el sensor en un VASO CON AGUA (húmedo)
int VALOR_SECO = 3400;   // Valor ADC cuando está seco
int VALOR_HUMEDO = 1300; // Valor ADC cuando está 100% mojado

// --- Lógica de Control ---
float humedadUmbralOn = 30.0;  // Encender bomba si la humedad baja de 30%
float humedadUmbralOff = 50.0; // Apagar bomba si la humedad sube de 50%
bool autoMode = true;
bool relayState = false;

// --- Variables Globales para Lecturas ---
float lastHumidity = 0.0;
bool sensorError = false;

// --- Inicialización de Objetos ---
WebServer server(80); 

// --- Variables de tiempo ---
static unsigned long last_read_time = 0;
const unsigned long read_interval = 5000; // 5 segundos

// --- Esta función construye la página web con los datos ---
String getHtmlPage() {
  String humidityStr = sensorError ? "Error" : String(lastHumidity, 1);
  String relayStatusStr = relayState ? "BOMBA ENCENDIDA" : "BOMBA APAGADA";
  String relayStatusClass = relayState ? "on" : "off";
  String modeStr = autoMode ? "Modo: Auto" : "Modo: Manual";
  String modeBtnClass = autoMode ? "active" : "";
  String manualBtnDisplay = autoMode ? "none" : "inline-block";

  String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Control de Riego ESP32</title>
  <meta http-equiv="refresh" content="10"> <!-- Refresca la página cada 10 seg -->
  <style>
    body { font-family: Arial, sans-serif; text-align: center; background: #282a36; color: #f8f8f2; padding: 20px; }
    h1 { color: #50fa7b; }
    .card { background: #44475a; border-radius: 12px; padding: 25px; box-shadow: 0 4px 8px rgba(0,0,0,0.3); max-width: 400px; margin: 20px auto; }
    .sensor-value { font-size: 50px; font-weight: bold; margin: 10px 0; }
    .humidity { color: #8be9fd; }
    a.button { text-decoration: none; font-size: 18px; padding: 12px 20px; border: none; border-radius: 8px; cursor: pointer; margin: 5px; background: #6272a4; color: #f8f8f2; display: inline-block; }
    a.button.active { background: #50fa7b; color: #282a36; }
    #relayStatus { font-size: 20px; font-weight: bold; padding: 15px; border-radius: 8px; margin-top: 15px; }
    #relayStatus.on { background: #50fa7b; color: #282a36; }
    #relayStatus.off { background: #ff5555; color: white; }
  </style>
</head>
<body>
  <h1>Control de Riego Automatico</h1>
  <div class="card">
    <h2>Humedad de la Tierra</h2>
    <div class="sensor-value humidity">{{HUMIDITY}} %</div>
  </div>
  
  <div class="card">
    <h2>Control de la Bomba</h2>
    <div id="relayStatus" class="{{RELAY_CLASS}}">{{RELAY_STATE}}</div>
    <a href="/toggle_mode" class="button {{MODE_CLASS}}">{{MODE_STR}}</a>
    <a href="/toggle_relay" class="button" style="display: {{MANUAL_BTN_DISPLAY}}">Forzar Encendido/Apagado</a>
  </div>
</body>
</html>
)rawliteral";

  // Reemplazar los marcadores de posición con valores reales
  html.replace("{{HUMIDITY}}", humidityStr);
  html.replace("{{RELAY_STATE}}", relayStatusStr);
  html.replace("{{RELAY_CLASS}}", relayStatusClass);
  html.replace("{{MODE_STR}}", modeStr);
  html.replace("{{MODE_CLASS}}", modeBtnClass);
  html.replace("{{MANUAL_BTN_DISPLAY}}", manualBtnDisplay);

  return html;
}

// --- Funciones que manejan las peticiones del navegador ---
void handleRoot() {
  Serial.println("Petición a la raíz. Sirviendo página.");
  server.send(200, "text/html", getHtmlPage());
}

void handleToggleMode() {
  autoMode = !autoMode;
  Serial.printf("Cambiando modo. Auto: %d\n", autoMode);
  server.sendHeader("Location", "/");
  server.send(302);
}

void handleToggleRelay() {
  if (!autoMode) { // Solo funciona en modo manual
    relayState = !relayState;
    digitalWrite(RELAY_PIN, relayState ? HIGH : LOW);
    Serial.printf("Cambiando relay manual. Relay: %d\n", relayState);
  }
  server.sendHeader("Location", "/");
  server.send(302);
}

// --- Lógica del Sensor (se ejecuta en el loop) ---
void readSensor() {
  // Leer el valor analógico del YL-69
  int valorADC = analogRead(SENSOR_PIN);
  
  if (valorADC < 100) { // Valor muy bajo, probablemente no está conectado
    Serial.println("Error al leer del sensor YL-69! (Valor bajo)");
    sensorError = true;
    return;
  }

  sensorError = false;
  
  // Mapear el valor. Nota: El YL-69 da valores INVERSOS (seco = alto, húmedo = bajo)
  // Usamos map() para invertir y convertir a 0-100%
  long humedad_long = map(valorADC, VALOR_SECO, VALOR_HUMEDO, 0, 100);
  lastHumidity = (float)humedad_long;
  
  // Limitar el valor entre 0 y 100
  lastHumidity = constrain(lastHumidity, 0.0, 100.0);
  
  Serial.printf("Lectura: ADC=%d -> Humedad=%.1f %%\n", valorADC, lastHumidity);

  // Lógica de control automático (para RIEGO)
  if (autoMode) {
    if (lastHumidity <= humedadUmbralOn) { // Si está MUY SECO
      relayState = true; // Encender bomba
    } else if (lastHumidity >= humedadUmbralOff) { // Si ya está HÚMEDO
      relayState = false; // Apagar bomba
    }
    digitalWrite(RELAY_PIN, relayState ? HIGH : LOW);
  }
}

// --- SETUP ---
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("Iniciando Controlador de Riego (YL-69)...");

    // Inicializar pines
    // NOTA: no se usa pinMode para analogRead
    pinMode(RELAY_PIN, OUTPUT);
    digitalWrite(RELAY_PIN, LOW); // Asegurarse que empiece apagado

    // Conectar a WiFi
    Serial.printf("Conectando a %s ", ssid);
    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println(" CONECTADO!");
    Serial.print("Dirección IP: http://");
    Serial.println(WiFi.localIP());

    // --- Definir las rutas del servidor ---
    server.on("/", HTTP_GET, handleRoot);
    server.on("/toggle_mode", HTTP_GET, handleToggleMode);
    server.on("/toggle_relay", HTTP_GET, handleToggleRelay);

    // Iniciar servidor
    server.begin();
    Serial.println("Servidor web iniciado. Abre la IP en un navegador.");
}

// --- LOOP ---
void loop() {
    server.handleClient(); // Atender peticiones del navegador

    // Bucle no bloqueante para leer el sensor
    if (millis() - last_read_time >= read_interval) {
        last_read_time = millis();
        readSensor(); // Leer sensor
    }
}

