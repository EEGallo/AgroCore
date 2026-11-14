// Riego automático: ESP32 + sensor de humedad capacitivo + relé + bomba + WiFi
// Sensor AOUT -> GPIO32 (ADC1)   Relé IN -> GPIO16
// Desde el celular: abrir http://riego.local  (o la IP que muestra el Monitor Serie)

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>

// --- CONFIGURAR WiFi ---
#include "secrets.h"  // copiar secrets.h.example como secrets.h
const char* WIFI_SSID = WIFI_SSID_VALOR;
const char* WIFI_PASS = WIFI_PASS_VALOR;

// --- IP fija en la red local ---
IPAddress IP_FIJA(192, 168, 1, 157);
IPAddress GATEWAY(192, 168, 1, 1);     // IP del router
IPAddress SUBRED(255, 255, 255, 0);
IPAddress DNS(192, 168, 1, 1);

const int PIN_SENSOR = 32;
const int PIN_RELE   = 16;
const bool RELE_ACTIVO_BAJO = false;   // la mayoría de módulos relé se activan con LOW

// --- CALIBRAR: ver valores en el Monitor Serie ---
const int VALOR_SECO   = 3200;  // lectura con sensor al aire
const int VALOR_MOJADO = 1280;  // lectura con sensor en un vaso de agua

const int UMBRAL_ENCENDER = 35; // % humedad: por debajo, riega
const int UMBRAL_APAGAR   = 60; // % humedad: por encima, deja de regar

const unsigned long RIEGO_MAX_MS = 30UL * 1000;  // seguridad: máx 30 s seguidos
const unsigned long PAUSA_MS     = 10UL * 1000;  // espera tras riego para que el agua se absorba
const unsigned long MANUAL_MS    = 10UL * 1000;  // duración de un riego manual desde el celular

WebServer server(80);

bool bombaEncendida = false;
bool modoAuto = true;
unsigned long inicioRiego = 0;
unsigned long finRiego = 0;
unsigned long duracionRiego = RIEGO_MAX_MS;
unsigned long ultimaLectura = 0;
int humedad = 0;
int adcCrudo = 0;

void setBomba(bool on, unsigned long duracion = RIEGO_MAX_MS) {
  bombaEncendida = on;
  digitalWrite(PIN_RELE, (on ^ RELE_ACTIVO_BAJO) ? HIGH : LOW);
  if (on) { inicioRiego = millis(); duracionRiego = duracion; }
  else    { finRiego = millis(); }
}

void leerHumedad() {
  long suma = 0;
  for (int i = 0; i < 10; i++) { suma += analogRead(PIN_SENSOR); delay(5); }
  adcCrudo = suma / 10;
  humedad = constrain(map(adcCrudo, VALOR_SECO, VALOR_MOJADO, 0, 100), 0, 100);
  Serial.printf("ADC=%d  humedad=%d%%  bomba=%s  modo=%s\n", adcCrudo, humedad,
                bombaEncendida ? "ON" : "OFF", modoAuto ? "AUTO" : "MANUAL");
}

// ---------- Página web ----------
const char PAGINA[] PROGMEM = R"HTML(
<!doctype html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Riego</title>
<style>
 body{font-family:sans-serif;background:#eef5ee;margin:0;padding:16px;text-align:center;color:#223}
 .card{background:#fff;border-radius:16px;padding:20px;max-width:360px;margin:auto;box-shadow:0 2px 8px #0002}
 .big{font-size:64px;font-weight:bold;margin:8px 0}
 .bar{height:16px;background:#ddd;border-radius:8px;overflow:hidden}
 .fill{height:100%;background:#3a8;transition:width .5s}
 button{font-size:18px;padding:12px;margin:6px;border:0;border-radius:10px;width:45%;color:#fff}
 .on{background:#28a}.off{background:#c44}.mode{background:#777;width:94%}
 .st{margin:12px 0;font-size:18px}
</style></head><body><div class="card">
 <h2>💧 Riego</h2>
 <div class="big" id="h">--%</div>
 <div class="bar"><div class="fill" id="f" style="width:0"></div></div>
 <div class="st">Bomba: <b id="b">--</b> · Modo: <b id="m">--</b></div>
 <button class="on" onclick="cmd('regar')">Regar 10 s</button>
 <button class="off" onclick="cmd('parar')">Parar</button>
 <button class="mode" onclick="cmd('modo')">Cambiar modo auto/manual</button>
 <p style="color:#888;font-size:13px">ADC: <span id="a">--</span></p>
</div><script>
async function act(){
 try{const r=await fetch('/estado');const d=await r.json();
  h.textContent=d.humedad+'%';f.style.width=d.humedad+'%';
  b.textContent=d.bomba?'ENCENDIDA':'apagada';m.textContent=d.auto?'AUTO':'MANUAL';a.textContent=d.adc;
 }catch(e){h.textContent='sin conexión';}
}
async function cmd(c){await fetch('/'+c,{method:'POST'});act();}
act();setInterval(act,2000);
</script></body></html>
)HTML";

void enviarEstado() {
  char json[96];
  snprintf(json, sizeof(json), "{\"humedad\":%d,\"adc\":%d,\"bomba\":%s,\"auto\":%s}",
           humedad, adcCrudo, bombaEncendida ? "true" : "false", modoAuto ? "true" : "false");
  server.send(200, "application/json", json);
}

void conectarWiFi() {
  WiFi.mode(WIFI_STA);
  if (!WiFi.config(IP_FIJA, GATEWAY, SUBRED, DNS)) Serial.println("No se pudo configurar la IP fija");
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Conectando a WiFi");
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\nConectado. Abrí http://%s o http://riego.local\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("\nSin WiFi: el riego automático sigue funcionando igual.");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELE, OUTPUT);
  setBomba(false);
  finRiego = 0;
  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  conectarWiFi();
  MDNS.begin("riego");

  server.on("/", [] { server.send_P(200, "text/html", PAGINA); });
  server.on("/estado", enviarEstado);
  server.on("/regar", HTTP_POST, [] { setBomba(true, MANUAL_MS); enviarEstado(); });
  server.on("/parar", HTTP_POST, [] { setBomba(false); enviarEstado(); });
  server.on("/modo",  HTTP_POST, [] { modoAuto = !modoAuto; enviarEstado(); });
  server.begin();
}

void loop() {
  server.handleClient();

  // Reconectar si se cae el WiFi
  static unsigned long ultimoIntento = 0;
  if (WiFi.status() != WL_CONNECTED && millis() - ultimoIntento > 30000) {
    ultimoIntento = millis();
    WiFi.reconnect();
  }

  unsigned long ahora = millis();
  if (ahora - ultimaLectura < 1000) return;
  ultimaLectura = ahora;
  leerHumedad();

  if (bombaEncendida) {
    // El límite de tiempo aplica siempre, también en riego manual
    bool mojado = modoAuto && humedad >= UMBRAL_APAGAR;
    if (mojado || ahora - inicioRiego >= duracionRiego) setBomba(false);
  } else if (modoAuto && humedad < UMBRAL_ENCENDER &&
             (finRiego == 0 || ahora - finRiego >= PAUSA_MS)) {
    setBomba(true);
  }
}
