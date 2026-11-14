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
#include "mapa_web.h"      // mapa de la finca (se genera con mapa/generar_header.py)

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
const int UMBRAL_HUMEDO   = 60; // % humedad: desde acá la parcela se pinta como regada en el mapa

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
<title>AgroCore · Finca Abuelo Nito</title>
<style>
 :root{--bg:#eef3ef;--card:#fff;--fg:#1d2a24;--muted:#5b6b63;--line:#d5e0da;--verde:#3a8f55;--agua:#2f7fc1;--porton:#c9802c;--rojo:#c4473a}
 *{box-sizing:border-box}
 html,body{height:100%;margin:0}
 body{font-family:system-ui,"Segoe UI",sans-serif;background:var(--bg);color:var(--fg);display:flex;flex-direction:column}
 header{display:flex;align-items:center;gap:14px;padding:10px 20px;background:var(--card);border-bottom:1px solid var(--line)}
 .marca{display:flex;align-items:center;gap:12px}
 .marca b{font-size:24px;letter-spacing:.5px}.marca b span{color:var(--verde)}
 .marca small{display:block;font-size:12px;color:var(--muted);letter-spacing:.08em;text-transform:uppercase}
 #conn{margin-left:auto;font-size:13px;color:var(--muted)}
 main{flex:1;min-height:0;display:grid;gap:16px;padding:16px;grid-template-columns:minmax(0,2.4fr) minmax(300px,1fr);grid-template-rows:minmax(0,1fr) minmax(0,1fr);grid-template-areas:"mapa riego" "mapa porton"}
 .card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px 18px;display:flex;flex-direction:column;gap:10px;min-height:0}
 .card h2{margin:0;font-size:16px;letter-spacing:.04em;text-transform:uppercase;color:var(--muted);font-weight:600}
 #c-mapa{grid-area:mapa;padding:12px}#c-riego{grid-area:riego}#c-porton{grid-area:porton}
 #c-mapa .top{display:flex;justify-content:space-between;align-items:center;padding:0 6px}
 #c-mapa a{font-size:13px;color:var(--agua)}
 iframe{flex:1;width:100%;border:0;border-radius:10px;min-height:0}
 .big{font-size:56px;font-weight:700;line-height:1}
 .bar{height:14px;background:var(--line);border-radius:7px;overflow:hidden}
 .fill{height:100%;background:var(--verde);transition:width .5s}
 .st{font-size:15px}
 .btns{display:flex;flex-wrap:wrap;gap:8px;margin-top:auto}
 button{flex:1 1 40%;font-size:16px;padding:11px;border:0;border-radius:10px;color:#fff;cursor:pointer}
 button:focus-visible{outline:3px solid var(--fg);outline-offset:2px}
 .on{background:var(--agua)}.off{background:var(--rojo)}.mode{background:#6b7780;flex-basis:100%}.gate{background:var(--porton)}
 .muted{color:var(--muted);font-size:13px}
 @media (max-width:900px){main{grid-template-columns:1fr;grid-template-rows:auto;grid-template-areas:"riego" "porton" "mapa"}#c-mapa{height:75vh}}
</style></head><body>
<header>
 <div class="marca">
  <svg width="44" height="44" viewBox="0 0 64 64" aria-hidden="true">
   <circle cx="32" cy="32" r="30" fill="#3a8f55"/>
   <path d="M32 50V26" stroke="#fff" stroke-width="3" stroke-linecap="round"/>
   <path d="M32 34c-10 0-14-8-14-14 8 0 14 4 14 14z" fill="#cde8d4"/>
   <path d="M32 30c0-10 6-15 14-15 0 8-4 15-14 15z" fill="#fff"/>
   <path d="M44 38c0 0-6 7-6 11a6 6 0 0 0 12 0c0-4-6-11-6-11z" fill="#7cc0f0"/>
   <path d="M14 50h36" stroke="#fff" stroke-width="3" stroke-linecap="round"/>
  </svg>
  <div><b>Agro<span>Core</span></b><small>Finca Abuelo Nito</small></div>
 </div>
 <div id="conn">conectando…</div>
</header>
<main>
 <section class="card" id="c-mapa">
  <div class="top"><h2>Mapa de la finca</h2><a href="/mapa" target="_blank">Pantalla completa ↗</a></div>
  <iframe src="/mapa?embed=1" title="Mapa de la finca"></iframe>
 </section>
 <section class="card" id="c-riego">
  <h2>💧 Riego · Parcela 1 Pinot Noir</h2>
  <div class="big" id="h">--%</div>
  <div class="bar"><div class="fill" id="f" style="width:0"></div></div>
  <div class="st">Bomba: <b id="b">--</b> · Modo: <b id="m">--</b></div>
  <div class="muted">ADC: <span id="a">--</span></div>
  <div class="btns">
   <button class="on" onclick="cmd('regar')">Regar 10 s</button>
   <button class="off" onclick="cmd('parar')">Parar</button>
   <button class="mode" onclick="cmd('modo')">Cambiar modo auto/manual</button>
  </div>
 </section>
 <section class="card" id="c-porton">
  <h2>🚪 Portón</h2>
  <div class="big" id="pe" style="font-size:36px">--</div>
  <div class="bar"><div class="fill" id="pf" style="width:0;background:var(--porton)"></div></div>
  <div class="muted"><span id="pp">0</span>% abierto</div>
  <div class="btns">
   <button class="gate" onclick="cmd('abrir')">Abrir</button>
   <button class="gate" onclick="cmd('cerrar')">Cerrar</button>
   <button class="off mode" onclick="cmd('detener')">Detener</button>
  </div>
 </section>
</main>
<script>
async function act(){
 try{const r=await fetch('/estado');const d=await r.json();
  h.textContent=d.humedad+'%';f.style.width=d.humedad+'%';
  b.textContent=d.bomba?'ENCENDIDA':'apagada';m.textContent=d.auto?'AUTO':'MANUAL';a.textContent=d.adc;
  pe.textContent=d.porton.toUpperCase();pf.style.width=d.abierto+'%';pp.textContent=d.abierto;
  conn.textContent='● en línea · '+new Date().toLocaleTimeString();conn.style.color='var(--verde)';
 }catch(e){conn.textContent='● sin conexión';conn.style.color='var(--rojo)';}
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
  server.sendHeader("Access-Control-Allow-Origin", "*");  // lo usa también el mapa abierto como archivo
  server.send(200, "application/json", json);
}

// --- PARCELAS (mapa en mapa/index.html) ---
// El ESP32 guarda en memoria qué parcelas (1..34) están regadas.
// GET  /parcelas                      -> {"regadas":[1,5,12]}
// POST /parcelas/marcar?id=N&regada=1 -> marca (regada=0 desmarca)
// POST /parcelas/limpiar              -> desmarca todas
// Se pierde al reiniciar. Falta asociarlo a válvulas reales cuando existan.
const int CANT_PARCELAS = 34;
uint64_t parcelasRegadas = 0;   // bit (id-1) = 1 si está regada

// Sensores de humedad vinculados a parcelas del mapa.
// Para sumar un sensor: agregar una línea {id de parcela, pin ADC1 (32-39)}.
// Las parcelas con sensor se pintan solas; las demás se marcan a mano en el mapa.
struct SensorParcela { int parcela; int pin; int humedad; };
SensorParcela sensores[] = {
  {1, PIN_SENSOR, 0},   // Parcela 1 - Pinot Noir
};
const int CANT_SENSORES = sizeof(sensores) / sizeof(sensores[0]);

void actualizarParcelasConSensor() {
  for (int i = 0; i < CANT_SENSORES; i++) {
    // el sensor principal ya se lee en leerHumedad(); los demás se leen acá
    int h = humedad;
    if (sensores[i].pin != PIN_SENSOR) {
      long suma = 0;
      for (int k = 0; k < 10; k++) suma += analogRead(sensores[i].pin);
      h = constrain(map(suma / 10, VALOR_SECO, VALOR_MOJADO, 0, 100), 0, 100);
    }
    sensores[i].humedad = h;
    uint64_t bit = 1ULL << (sensores[i].parcela - 1);
    if (h >= UMBRAL_HUMEDO) parcelasRegadas |= bit;
    else                    parcelasRegadas &= ~bit;
  }
}

bool tieneSensor(int id) {
  for (int i = 0; i < CANT_SENSORES; i++) if (sensores[i].parcela == id) return true;
  return false;
}

void enviarParcelas() {
  String json = "{\"regadas\":[";
  bool primero = true;
  for (int id = 1; id <= CANT_PARCELAS; id++) {
    if (parcelasRegadas & (1ULL << (id - 1))) {
      if (!primero) json += ',';
      json += id;
      primero = false;
    }
  }
  json += "],\"sensores\":[";
  for (int i = 0; i < CANT_SENSORES; i++) {
    if (i) json += ',';
    json += "{\"id\":" + String(sensores[i].parcela) + ",\"humedad\":" + String(sensores[i].humedad) + "}";
  }
  json += "],\"umbral\":" + String(UMBRAL_HUMEDO) + "}";
  server.sendHeader("Access-Control-Allow-Origin", "*");  // el mapa puede abrirse desde otro origen
  server.send(200, "application/json", json);
}

void marcarParcela() {
  int id = server.arg("id").toInt();
  if (id < 1 || id > CANT_PARCELAS) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(400, "application/json", "{\"error\":\"id invalido\"}");
    return;
  }
  if (tieneSensor(id)) { enviarParcelas(); return; }  // la decide el sensor
  if (server.arg("regada") == "0") parcelasRegadas &= ~(1ULL << (id - 1));
  else                             parcelasRegadas |=  (1ULL << (id - 1));
  enviarParcelas();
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
  server.on("/mapa", [] { server.send_P(200, "text/html", MAPA_HTML); });
  server.on("/parcelas.js", [] { server.send_P(200, "application/javascript", MAPA_PARCELAS_JS); });
  server.on("/parcelas", HTTP_GET, enviarParcelas);
  server.on("/parcelas/marcar", HTTP_POST, marcarParcela);
  server.on("/parcelas/limpiar", HTTP_POST, [] { parcelasRegadas = 0; enviarParcelas(); });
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
  actualizarParcelasConSensor();

  if (bombaEncendida) {
    // El límite de tiempo aplica siempre, también en riego manual
    bool mojado = modoAuto && humedad >= UMBRAL_APAGAR;
    if (mojado || ahora - inicioRiego >= duracionRiego) setBomba(false);
  } else if (modoAuto && humedad < UMBRAL_ENCENDER &&
             (finRiego == 0 || ahora - finRiego >= PAUSA_MS)) {
    setBomba(true);
  }
}
