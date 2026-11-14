// Riego automático: ESP32 + sensor de humedad capacitivo + relé + bomba + WiFi
// Sensor AOUT -> GPIO32 (ADC1)   Relé IN -> GPIO16
// Portón: motor 28BYJ-48 con driver ULN2003 -> IN1=GPIO18 IN2=GPIO19 IN3=GPIO21 IN4=GPIO22
// Desde el celular: abrir http://riego.local  (o la IP que muestra el Monitor Serie)
//
// WiFi: si no encuentra la red guardada, crea la red "Riego-Config".
// Conectate a ella con el celular y elegí la nueva red. Mantener el botón BOOT
// apretado 5 segundos borra la red guardada y vuelve a abrir "Riego-Config".

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <WiFiManager.h>   // librería "WiFiManager" de tzapu
#include <AccelStepper.h>  // librería "AccelStepper"

#include "secrets.h"  // copiar secrets.h.example como secrets.h
const char* PORTAL_NOMBRE = "Riego-Config";
const char* PORTAL_CLAVE  = PORTAL_CLAVE_VALOR;  // mínimo 8 caracteres

const int PIN_BOTON_BOOT = 0;                     // botón BOOT de la placa
const unsigned long BOTON_RESET_MS = 5000;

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

// --- PORTÓN (motor paso a paso 28BYJ-48 + ULN2003) ---
const int PIN_IN1 = 18, PIN_IN2 = 19, PIN_IN3 = 21, PIN_IN4 = 22;
const long PASOS_POR_VUELTA = 4096;               // 28BYJ-48 en medio paso
const long PASOS_RECORRIDO  = 2 * PASOS_POR_VUELTA; // largo del portón: 2 vueltas
const float VELOCIDAD_MAX   = 300;                // pasos/seg (más de ~1000 pierde pasos)
const float ACELERACION     = 200;                // pasos/seg²
// Al encender se asume que el portón está CERRADO (posición 0)

// AccelStepper usa el orden IN1, IN3, IN2, IN4 para el ULN2003
AccelStepper porton(AccelStepper::HALF4WIRE, PIN_IN1, PIN_IN3, PIN_IN2, PIN_IN4);
bool motorActivo = false;

void moverPorton(long destino) {
  porton.enableOutputs();
  porton.moveTo(destino);
  motorActivo = true;
}

void pararPorton() {
  porton.stop();   // frena con desaceleración
}

void atenderPorton() {
  if (!motorActivo) return;
  porton.run();
  if (porton.distanceToGo() == 0) {
    porton.disableOutputs();   // apaga las bobinas para que el motor no caliente
    motorActivo = false;
  }
}

const char* estadoPorton() {
  if (porton.distanceToGo() > 0) return "abriendo";
  if (porton.distanceToGo() < 0) return "cerrando";
  if (porton.currentPosition() <= 0) return "cerrado";
  if (porton.currentPosition() >= PASOS_RECORRIDO) return "abierto";
  return "detenido";
}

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
  for (int i = 0; i < 10; i++) { suma += analogRead(PIN_SENSOR); }
  adcCrudo = suma / 10;
  humedad = constrain(map(adcCrudo, VALOR_SECO, VALOR_MOJADO, 0, 100), 0, 100);
  Serial.printf("ADC=%d  humedad=%d%%  bomba=%s  modo=%s  porton=%s pos=%ld\n", adcCrudo, humedad,
                bombaEncendida ? "ON" : "OFF", modoAuto ? "AUTO" : "MANUAL",
                estadoPorton(), porton.currentPosition());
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
</div>
<div class="card" style="margin-top:16px">
 <h2>🚪 Portón</h2>
 <div class="st">Estado: <b id="pe">--</b></div>
 <div class="bar"><div class="fill" id="pf" style="width:0;background:#a73"></div></div>
 <button class="on" onclick="cmd('abrir')">Abrir</button>
 <button class="on" onclick="cmd('cerrar')">Cerrar</button>
 <button class="off mode" onclick="cmd('detener')">Detener</button>
</div><script>
async function act(){
 try{const r=await fetch('/estado');const d=await r.json();
  h.textContent=d.humedad+'%';f.style.width=d.humedad+'%';
  b.textContent=d.bomba?'ENCENDIDA':'apagada';m.textContent=d.auto?'AUTO':'MANUAL';a.textContent=d.adc;
  pe.textContent=d.porton.toUpperCase();pf.style.width=d.abierto+'%';
 }catch(e){h.textContent='sin conexión';}
}
async function cmd(c){await fetch('/'+c,{method:'POST'});act();}
act();setInterval(act,2000);
</script></body></html>
)HTML";

void enviarEstado() {
  char json[160];
  long abierto = constrain(porton.currentPosition() * 100 / PASOS_RECORRIDO, 0, 100);
  snprintf(json, sizeof(json),
           "{\"humedad\":%d,\"adc\":%d,\"bomba\":%s,\"auto\":%s,\"porton\":\"%s\",\"abierto\":%ld}",
           humedad, adcCrudo, bombaEncendida ? "true" : "false", modoAuto ? "true" : "false",
           estadoPorton(), abierto);
  server.send(200, "application/json", json);
}

WiFiManager wm;
bool servidorIniciado = false;

void iniciarServidor() {
  Serial.printf("Conectado a %s. Abrí http://%s o http://riego.local\n",
                WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  MDNS.begin("riego");
  server.on("/", [] { server.send_P(200, "text/html", PAGINA); });
  server.on("/estado", enviarEstado);
  server.on("/regar", HTTP_POST, [] { setBomba(true, MANUAL_MS); enviarEstado(); });
  server.on("/parar", HTTP_POST, [] { setBomba(false); enviarEstado(); });
  server.on("/modo",  HTTP_POST, [] { modoAuto = !modoAuto; enviarEstado(); });
  server.on("/abrir",   HTTP_POST, [] { moverPorton(PASOS_RECORRIDO); enviarEstado(); });
  server.on("/cerrar",  HTTP_POST, [] { moverPorton(0); enviarEstado(); });
  server.on("/detener", HTTP_POST, [] { pararPorton(); enviarEstado(); });
  server.begin();
  servidorIniciado = true;
}

void conectarWiFi() {
  WiFi.mode(WIFI_STA);
  wm.setConfigPortalBlocking(false);  // el riego sigue funcionando con el portal abierto
  wm.setConnectTimeout(20);
  if (wm.autoConnect(PORTAL_NOMBRE, PORTAL_CLAVE)) {
    iniciarServidor();
  } else {
    Serial.printf("Sin red guardada: conectate a la red WiFi \"%s\" para configurarla.\n", PORTAL_NOMBRE);
  }
}

// Mantener BOOT apretado 5 s borra la red guardada y reinicia
void revisarBotonReset() {
  static unsigned long apretadoDesde = 0;
  if (digitalRead(PIN_BOTON_BOOT) == LOW) {
    if (apretadoDesde == 0) apretadoDesde = millis();
    if (millis() - apretadoDesde >= BOTON_RESET_MS) {
      Serial.println("Borrando red WiFi guardada...");
      setBomba(false);
      wm.resetSettings();
      delay(500);
      ESP.restart();
    }
  } else {
    apretadoDesde = 0;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELE, OUTPUT);
  setBomba(false);
  finRiego = 0;
  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  pinMode(PIN_BOTON_BOOT, INPUT_PULLUP);
  porton.setMaxSpeed(VELOCIDAD_MAX);
  porton.setAcceleration(ACELERACION);
  porton.setCurrentPosition(0);   // se asume cerrado al encender
  porton.disableOutputs();
  conectarWiFi();
}

void loop() {
  revisarBotonReset();
  atenderPorton();

  // Comandos por USB (Monitor Serie): a = abrir, c = cerrar, d = detener
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'a') { Serial.println(">> Abrir portón");   moverPorton(PASOS_RECORRIDO); }
    if (c == 'c') { Serial.println(">> Cerrar portón");  moverPorton(0); }
    if (c == 'd') { Serial.println(">> Detener portón"); pararPorton(); }
  }

  if (servidorIniciado) {
    server.handleClient();
    // Reconectar si se cae el WiFi
    static unsigned long ultimoIntento = 0;
    if (WiFi.status() != WL_CONNECTED && millis() - ultimoIntento > 30000) {
      ultimoIntento = millis();
      WiFi.reconnect();
    }
  } else {
    wm.process();  // atiende el portal "Riego-Config"
    if (WiFi.status() == WL_CONNECTED) iniciarServidor();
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
