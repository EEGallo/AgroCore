# AgroCore — finca-nito

Proyecto de automatización de la Finca Abuelo Nito.

## Riego automático con ESP32

El ESP32 mide la humedad de la tierra con un sensor capacitivo y enciende una bomba de agua a través de un relé cuando la tierra está seca. También muestra una página web para ver la humedad y manejar la bomba desde el celular.

El código está en [`riego_esp32/riego_esp32.ino`](riego_esp32/riego_esp32.ino).

### Materiales

- ESP32 (probado con ESP32-D0WD-V3, módulo WROOM)
- Sensor de humedad capacitivo v1.2
- Módulo relé de 5V
- Bomba de agua de 5–12V
- Fuente para la bomba (pila de 9V para pruebas; para uso continuo, una fuente de pared o un portapilas)
- Cable USB que **pase datos** (no solo carga)

### Conexiones

Hay **dos circuitos separados**: el de control (ESP32, sensor y relé) y el de potencia (pila y bomba).

#### Circuito de control

| Componente | Pin del componente | Pin del ESP32 |
|---|---|---|
| Sensor de humedad | VCC | **VIN (5V)** |
| Sensor de humedad | GND | GND |
| Sensor de humedad | AOUT | **GPIO32** |
| Módulo relé | VCC | VIN (5V) |
| Módulo relé | GND | GND |
| Módulo relé | IN | **GPIO16** |

#### Circuito de potencia

```
                    ┌──────────────────────────┐
   ESP32            │      MÓDULO RELÉ 5V      │
 ┌────────┐         │                          │
 │  VIN 5V├─────────┤ VCC                  NO ├───────┐
 │   GND  ├─────────┤ GND                 COM ├───┐   │
 │ GPIO16 ├─────────┤ IN                   NC │   │   │  (NC no se usa)
 └────────┘         └──────────────────────────┘   │   │
                                                   │   │
                         ┌───────────┐             │   │
                         │  PILA 9V  │             │   │
                         │  (+)  (−) │             │   │
                         └───┬────┬──┘             │   │
                             │    │                │   │
                             └────┼────────────────┘   │
                                  │   (+) pila → COM   │
                                  │                    │
                                  │   ┌─────────┐      │
                                  │   │  BOMBA  │      │
                                  └───┤(−)   (+)├──────┘
                                      └─────────┘
```

- (+) de la pila → **COM** del relé
- **NO** del relé → (+) de la bomba
- (−) de la bomba → (−) de la pila

Se usa **NO** (normalmente abierto): si el ESP32 se apaga o se reinicia, la bomba queda apagada.

#### Portón corredizo (motor paso a paso 28BYJ-48 + ULN2003)

El motor se enchufa al conector blanco del módulo ULN2003.

| Módulo ULN2003 | Pin del ESP32 |
|---|---|
| IN1 | **GPIO18** |
| IN2 | **GPIO19** |
| IN3 | **GPIO21** |
| IN4 | **GPIO22** |
| + (5V) | VIN (5V) |
| − (GND) | GND |

El motor consume unos 240 mA. Si la placa se reinicia cuando arranca, alimentar el ULN2003 con una fuente de 5V aparte, uniendo su GND con el GND del ESP32. No usar la pila de 9V.

### ⚠️ Errores que ya cometimos (para no repetirlos)

- **La pila nunca va al VCC del relé ni a ningún pin del ESP32.** Solo alimenta la bomba, pasando por COM/NO del relé.
- **Revisá la polaridad del sensor.** Con VCC y GND invertidos el sensor no mide nada (marca ~0).
- **El sensor necesita 5V.** Los sensores con chip NE555 no funcionan con 3.3V: dan una lectura cercana a 0. Los que tienen TLC555 sí andan con 3.3V.
- **El sensor se mete en el agua solo hasta la línea blanca.** Los componentes de arriba no pueden mojarse.
- **El sensor va en un pin ADC1** (GPIO32–39). Los pines ADC2 no funcionan con el WiFi encendido.

### Cargar el programa

1. Instalar el soporte de ESP32 en Arduino IDE ("esp32 by Espressif") o con `arduino-cli core install esp32:esp32`.
2. Instalar la librería **WiFiManager** (de tzapu) desde el gestor de librerías, o con `arduino-cli lib install WiFiManager`.
3. Copiar `riego_esp32/secrets.h.example` como `riego_esp32/secrets.h` y poner la clave de la red de configuración `Riego-Config` (mínimo 8 caracteres). Este archivo no se sube a git.
4. Elegir la placa **ESP32 Dev Module**. Si la placa se reinicia con el error `partition table error`, usar **Flash Mode: DIO** y **Flash Frequency: 40 MHz**. Con `arduino-cli`:
   ```
   arduino-cli compile --fqbn "esp32:esp32:esp32:FlashMode=dio,FlashFreq=40" -u -p /dev/ttyUSB0 riego_esp32
   ```
5. Abrir el Monitor Serie a **115200** baudios.

### Configurar o cambiar la red WiFi

No hace falta volver a cargar el programa para cambiar de red:

1. Si el ESP32 no encuentra la red guardada, crea su propia red WiFi **`Riego-Config`**.
2. Conectarse a `Riego-Config` desde el celular (con la clave de `secrets.h`). Se abre sola una página; si no, entrar a **http://192.168.4.1**.
3. Tocar **Configure WiFi**, elegir la red nueva (puede ser el hotspot de un celular) y escribir la clave.
4. El ESP32 guarda la red y se conecta solo cada vez que arranca.

Para cambiar de red a propósito: **mantener apretado el botón BOOT de la placa 5 segundos**. Borra la red guardada y vuelve a crear `Riego-Config`.

Mientras `Riego-Config` está abierta, el riego automático sigue funcionando.

La red WiFi tiene que ser de **2.4 GHz**. Si se usa el hotspot de un celular, desactivar la opción que lo apaga cuando no se usa.

### Calibrar el sensor

En el Monitor Serie se ve el valor `ADC=`:

1. Con el sensor seco, al aire → anotar el valor en `VALOR_SECO`.
2. Con el sensor en un vaso de agua (hasta la línea) → anotar el valor en `VALOR_MOJADO`.

Valores medidos con nuestro sensor a 5V: seco ≈ 3200, mojado ≈ 1280.

### Cómo funciona

- Lee la humedad cada segundo (promedio de 10 lecturas).
- **Por debajo de 35%** enciende la bomba; **por encima de 60%** la apaga.
- **Seguridad:** la bomba nunca riega más de 30 segundos seguidos.
- Después de cada riego espera `PAUSA_MS` antes de volver a regar. Está en 10 segundos para pruebas; con plantas de verdad conviene 1 minuto o más.
- Si el WiFi se corta, el riego automático sigue funcionando.

Todos estos valores se ajustan al principio de `riego_esp32.ino`.

### Uso desde el celular

1. Conectar el celular a la misma red WiFi.
2. Abrir **http://riego.local**. Si no funciona (pasa en algunos Android), usar la IP que asigna la red: aparece en el Monitor Serie y en la lista de dispositivos conectados del router o del hotspot.

La página muestra la humedad, el estado de la bomba y el modo, con botones para:

- **Regar 10 s**
- **Parar**
- **Cambiar modo** AUTO / MANUAL (en MANUAL solo riega con el botón)

La página no tiene contraseña: cualquiera conectado a la red puede usarla.

### Panel y mapa de la finca

La página principal (http://riego.local) muestra el panel **AgroCore**: el mapa de la finca a la izquierda y los paneles de riego y portón a la derecha, pensado para un monitor 16:9.

- El mapa está en `mapa/` (`index.html` y `parcelas.js`, con las 34 parcelas). También se abre solo en http://riego.local/mapa.
- Las parcelas con sensor se pintan de azul cuando la humedad llega al 60%. Hoy el sensor está vinculado a la **Parcela 1 – Pinot Noir**. Para sumar sensores, agregar una línea en la lista `sensores[]` del código: `{parcela, pin}`.
- Las parcelas sin sensor se marcan a mano tocándolas.
- El portón se dibuja en el mapa y se mueve con el motor. Su ubicación se cambia en `PORTON`, en `mapa/index.html`.
- **Después de modificar algo en `mapa/`, correr `python3 mapa/generar_header.py`** antes de cargar el programa: genera `riego_esp32/mapa_web.h`, que es la copia del mapa que sirve el ESP32.

### Portón

En la página web hay una tarjeta **Portón** con botones **Abrir**, **Cerrar** y **Detener**, el estado y una barra con cuánto está abierto.

- Al encender, el ESP32 **supone que el portón está cerrado** (no hay sensores de fin de recorrido). Si se corta la luz a mitad de camino, cerrarlo a mano antes de encender.
- El recorrido completo es `PASOS_RECORRIDO` (2 vueltas, unos 12 segundos). Se ajusta al principio del código según el largo del portón.
- Con el motor quieto se corta la corriente de las bobinas para que no se caliente.
- Requiere la librería **AccelStepper** (`arduino-cli lib install AccelStepper`).

### Si la placa se reinicia cuando arranca la bomba

El motor mete ruido eléctrico. Se soluciona con:

- un diodo **1N4007** en paralelo con la bomba (la raya hacia el +);
- un capacitor de **100 µF** entre 5V y GND del ESP32.
