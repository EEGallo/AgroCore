# AgroCore — finca-nito

Proyecto de automatización de la Finca Abuelo Nito.

## Riego automático con ESP32

El ESP32 mide la humedad de la tierra con un sensor capacitivo y enciende dos bombas de agua, por turnos, a través de un driver L298N cuando la tierra está seca. También muestra una página web para ver la humedad y manejar las bombas y el portón desde el celular.

El código está en [`riego_esp32/riego_esp32.ino`](riego_esp32/riego_esp32.ino).

### Materiales

- ESP32 (probado con ESP32-D0WD-V3, módulo WROOM)
- Sensor de humedad capacitivo v1.2
- Driver de motores L298N
- 2 bombas de agua de 5–12V
- Microservo SG90 de 9 g (portón)
- Fuente para las bombas (pila de 9V para pruebas; para uso continuo, una fuente de pared o un portapilas)
- Cable USB que **pase datos** (no solo carga)

### Conexiones

Hay **dos circuitos**: el de control (ESP32, sensor y entradas del L298N) y el de potencia (pila y bombas). Solo comparten el GND.

#### Circuito de control

| Componente | Pin del componente | Pin del ESP32 |
|---|---|---|
| Sensor de humedad | VCC | **VIN (5V)** |
| Sensor de humedad | GND | GND |
| Sensor de humedad | AOUT | **GPIO32** |
| L298N | IN1 (bomba 1) | **GPIO16** |
| L298N | IN2 | **GPIO26** (el programa lo deja siempre en LOW) |
| L298N | IN3 (bomba 2) | **GPIO17** |
| L298N | IN4 | **GPIO25** (el programa lo deja siempre en LOW) |
| L298N | GND (tornillo del medio) | GND |

IN2 e IN4 también pueden ir directo a GND; se usan GPIO26 y GPIO25 porque la placa tiene pocos pines GND.

#### Circuito de potencia

| L298N | Va a |
|---|---|
| +12V (VS) | (+) de la pila |
| GND (tornillo del medio) | (−) de la pila **y** GND del ESP32 |
| 5V | sin conectar |
| ENA y ENB | jumpers puestos (sin ellos las bombas no arrancan) |
| OUT1 y OUT2 | bomba 1 |
| OUT3 y OUT4 | bomba 2 |

- El LED rojo del L298N prende cuando le llega la pila.
- Si una bomba gira pero no tira agua, invertir sus dos cables.
- El L298N pierde unos 2 V: con una pila de 9V las bombas reciben unos 7 V.
- Conectar la pila al final y tocar la placa: si algo se calienta, desconectar la pila enseguida.

#### Portón (microservo SG90 de 9 g)

El servo tiene un cable de 3 hilos:

| Cable del servo | Pin del ESP32 |
|---|---|
| Naranja o amarillo (señal) | **GPIO18** |
| Rojo (+5V) | VIN (5V) |
| Marrón o negro (GND) | GND |

El servo se alimenta con 5V: no usar el pin 3V3 ni la pila de 9V. Si la placa se reinicia cuando el servo se mueve, poner un capacitor de 470 µF o más entre 5V y GND, cerca del servo.

### ⚠️ Errores que ya cometimos (para no repetirlos)

- **El (+) de la pila nunca va a ningún pin del ESP32.** Va solo al tornillo +12V del L298N. Lo único que se comparte es el GND.
- **Nunca conectar nada a los pines CMD, CLK, SD0, SD1, SD2 o SD3.** Son los de la memoria flash y están al lado de un GND. Con un cable ahí la placa no arranca (`invalid header` en el Monitor Serie); así se dañó nuestro primer ESP32.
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
- **Por debajo de 35%** empieza un ciclo de riego; **por encima de 60%** lo corta.
- Las bombas riegan **por turnos, nunca las dos juntas**, para no agotar la pila: bomba 1, un segundo de espera y bomba 2.
- **Seguridad:** cada bomba riega como máximo 15 segundos por ciclo.
- Después de cada riego espera `PAUSA_MS` antes de volver a regar. Está en 10 segundos para pruebas; con plantas de verdad conviene 1 minuto o más.
- Si el WiFi se corta, el riego automático sigue funcionando.

Todos estos valores se ajustan al principio de `riego_esp32.ino`.

### Uso desde el celular

1. Conectar el celular a la misma red WiFi.
2. Abrir **http://riego.local**. Si no funciona (pasa en algunos Android), usar la IP que asigna la red: aparece en el Monitor Serie y en la lista de dispositivos conectados del router o del hotspot.

La página muestra la humedad, el estado de la bomba y el modo, con botones para:

- **Regar (10 s c/u)**: bomba 1 y después bomba 2
- **Solo bomba 1** y **Solo bomba 2**: prenden únicamente esa bomba durante 10 segundos
- **Parar**
- **Cambiar modo** AUTO / MANUAL (en MANUAL solo riega con los botones)

Lo que se pide con un botón corre su tiempo completo aunque el sensor marque húmedo.

Sin WiFi, las bombas y el portón también se manejan desde el Monitor Serie: `r` regar, `1` o `2` una sola bomba, `p` parar, `m` cambiar modo, `a` abrir, `c` cerrar, `d` detener.

La página no tiene contraseña: cualquiera conectado a la red puede usarla.

### Panel y mapa de la finca

La página principal (http://riego.local) muestra el panel **AgroCore**: el mapa de la finca a la izquierda y los paneles de riego y portón a la derecha, pensado para un monitor 16:9.

- El mapa está en `mapa/` (`index.html` y `parcelas.js`, con las 34 parcelas). También se abre solo en http://riego.local/mapa.
- Las parcelas con sensor se pintan de azul cuando la humedad llega al 60%. Hoy el sensor está vinculado a la **Parcela 1 – Pinot Noir**. Para sumar sensores, agregar una línea en la lista `sensores[]` del código: `{parcela, pin}`.
- Las parcelas sin sensor se marcan a mano tocándolas.
- El portón se dibuja en el mapa y se mueve con el motor. Su ubicación se cambia en `PORTON`, en `mapa/index.html`.
- **Después de modificar algo en `mapa/`, correr `python3 mapa/generar_header.py`** antes de cargar el programa: genera `riego_esp32/mapa_web.h`, que es la copia del mapa que sirve el ESP32.

#### Demostración en internet

El panel real solo se abre dentro de la red WiFi del ESP32. Para mostrarlo sin la placa hay una copia de demostración en `panel/index.html`, publicada en https://eegallo.github.io/AgroCore/panel/

- Se ve igual que el panel del ESP32, con las dos bombas, el portón y el mapa.
- **Los datos son simulados**: un programa dentro de la página imita al ESP32 con los mismos tiempos y umbrales. Los botones no mueven nada real.
- Es una copia: si se cambia el panel en `riego_esp32.ino`, hay que repetir el cambio en `panel/index.html`.

### Portón

En la página web hay una tarjeta **Portón** con botones **Abrir**, **Cerrar** y **Detener**, el estado y una barra con cuánto está abierto.

- El servo gira **85 grados** entre cerrado y abierto, y tarda unos 2 segundos para que el portón no pegue un latigazo.
- Al encender, el ESP32 lleva el portón a **cerrado**.
- Los ángulos (`ANGULO_CERRADO`, `ANGULO_ABIERTO`) y el tiempo (`RECORRIDO_MS`) se ajustan al principio del código. Si el portón abre para el lado contrario, intercambiar los dos ángulos.
- Al llegar, se corta la señal y el servo queda suelto, así no zumba ni se calienta.

### Si la placa se reinicia cuando arranca la bomba

El motor mete ruido eléctrico. Se soluciona con:

- un diodo **1N4007** en paralelo con la bomba (la raya hacia el +);
- un capacitor de **100 µF** entre 5V y GND del ESP32.
