// ARCHIVO GENERADO por mapa/generar_header.py — no editar a mano
#pragma once
#include <pgmspace.h>

const char MAPA_HTML[] PROGMEM = R"MAPA(<!doctype html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Finca Abuelo NITO</title>
<style>
  :root { --bg:#f6f4ee; --fg:#222; --seca:#d9c9a3; --regada:#4f9de0; --hilera:#3d6b2e; --borde:#555; }
  body { margin:0; font-family:system-ui,sans-serif; background:var(--bg); color:var(--fg); }
  header { padding:10px 16px; display:flex; gap:16px; align-items:center; flex-wrap:wrap; }
  h1 { font-size:18px; margin:0; }
  .leyenda span { display:inline-block; width:14px; height:14px; vertical-align:middle; margin:0 4px 0 10px; border:1px solid var(--borde); }
  #estado { font-size:13px; opacity:.7; }
  svg { width:100%; height:auto; display:block; }
  .parcela { stroke:var(--borde); stroke-width:1.5; cursor:pointer; }
  .parcela:hover { stroke:#000; stroke-width:3; }
  .num { font-size:16px; font-weight:700; pointer-events:none; text-anchor:middle; }
  .nom { font-size:11px; pointer-events:none; text-anchor:middle; }
  .camino { fill:none; stroke:#bbb; stroke-width:10; stroke-dasharray:2 6; }
  table { border-collapse:collapse; margin:16px; font-size:14px; }
  td, th { border:1px solid #ccc; padding:4px 10px; }
  tr.regada td { background:#d6e9fa; }
  .hum { font-size:14px; font-weight:700; pointer-events:none; text-anchor:middle; fill:#fff; paint-order:stroke; stroke:#1b3d5c; stroke-width:3px; }
  .poste { fill:#5b4a36; stroke:#2e2418; stroke-width:1.5; }
  .arco { fill:none; stroke:#8a8f94; stroke-width:2; stroke-dasharray:4 5; }
  .hoja { fill:#c9802c; stroke:#7a4a12; stroke-width:2; }
  #hoja { cursor:pointer; transition:transform 1.9s linear; }   /* 1,9 s: lo que tarda el servo */
  .hoja-barra { stroke:#fff; stroke-width:2; pointer-events:none; }
  .porton-txt { font-size:15px; font-weight:700; fill:#7a4a12; }
  .porton-sub { font-size:12px; fill:#555; }
  .sensor { fill:#6a4fb3; stroke:#fff; stroke-width:2; pointer-events:none; }
</style>
</head>
<body>
<header>
  <h1>Finca Abuelo NITO</h1>
  <div class="leyenda"><span style="background:var(--regada)"></span>Regada (humedad ≥ 60%)<span style="background:var(--seca)"></span>Sin regar<span style="background:#6a4fb3;border-radius:50%"></span>Con sensor</div>
  <div id="estado">Sin conexión con el ESP32 · tocar una parcela sin sensor cambia su estado</div>
</header>

<svg id="mapa" viewBox="0 0 1600 850">
  <defs id="defs"></defs>
  <!-- caminos internos (referencia) -->
  <polyline class="camino" points="160,600 1165,160"/>
  <polyline class="camino" points="420,600 1250,285"/>
  <polyline class="camino" points="780,710 1200,690 1560,685"/>
  <g id="capa"></g>
  <!-- PORTÓN: gira sobre el poste izquierdo. Para moverlo, cambiar PORTON en el script. -->
  <g id="porton"></g>
  <g transform="translate(290,330)" stroke="#333" fill="#333" font-size="16">
    <line x1="0" y1="-40" x2="0" y2="40"/><line x1="-45" y1="0" x2="45" y2="0"/>
    <text x="-5" y="-50">N</text>
  </g>
</svg>

<table id="tabla"><thead><tr><th>#</th><th>Variedad</th><th>Estado</th><th>Humedad</th></tr></thead><tbody></tbody></table>

<script src="parcelas.js"></script>
<script>
// --- Configuración de integración con el ESP32 ---
// El ESP32 debería responder GET /parcelas con: {"regadas":[1,5,12]}
// Si no responde, el mapa queda en modo manual.
// Servido por el ESP32 (http://riego.local/mapa) usa su mismo origen; abierto como archivo usa la IP.
const ESP32_URL = location.protocol.startsWith("http") ? "" : "http://riego.local";
const INTERVALO_MS = 3000;
// Modo demostración (?demo=1): no hay ESP32. El panel de demostración (panel/index.html)
// le manda el estado simulado con postMessage y recibe los toques sobre el portón.
const DEMO = new URLSearchParams(location.search).has("demo");
const ORIGEN = location.origin === "null" ? "*" : location.origin;

const NS = "http://www.w3.org/2000/svg";
const regadas = new Set();
const sensores = new Map();
// Portón de una hoja que gira: la bisagra está en (x,y), `largo` es el largo de la hoja
// y `angulo` cuánto gira al abrirse del todo (negativo = hacia arriba en el plano).
const PORTON = { x: 165, y: 785, largo: 100, angulo: -85 };
let portonAbierto = 0, portonEstado = "";   // id de parcela -> humedad %
let umbral = 60;
const el = (tag, attrs) => { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); return e; };

function centro(p) {
  const x = p.reduce((s, q) => s + q[0], 0) / p.length, y = p.reduce((s, q) => s + q[1], 0) / p.length;
  return [x, y];
}

function dibujar() {
  const defs = document.getElementById("defs"), capa = document.getElementById("capa");
  for (const p of PARCELAS) {
    const pts = p.puntos.map(q => q.join(",")).join(" ");
    // recorte para que las hileras queden dentro de la parcela
    const clip = el("clipPath", { id: "c" + p.id });
    clip.appendChild(el("polygon", { points: pts }));
    defs.appendChild(clip);

    const g = el("g", { "data-id": p.id });
    const poly = el("polygon", { points: pts, class: "parcela" });
    g.appendChild(poly);

    // hileras de vid (orientación N-S, cada 8 px)
    const xs = p.puntos.map(q => q[0]), ys = p.puntos.map(q => q[1]);
    const hil = el("g", { "clip-path": `url(#c${p.id})`, stroke: "var(--hilera)", "stroke-width": 1.2, "pointer-events": "none" });
    for (let x = Math.min(...xs) + 4; x < Math.max(...xs); x += 8)
      hil.appendChild(el("line", { x1: x, y1: Math.min(...ys), x2: x, y2: Math.max(...ys), "stroke-dasharray": "3 2" }));
    g.appendChild(hil);

    const [cx, cy] = centro(p.puntos);
    const grande = Math.max(...xs) - Math.min(...xs) > 90;
    const t = el("text", { x: cx, y: cy, class: "num" }); t.textContent = p.id; g.appendChild(t);
    if (grande) { const n = el("text", { x: cx, y: cy + 16, class: "nom" }); n.textContent = p.nombre; g.appendChild(n); }

    const h = el("text", { x: cx, y: cy - 22, class: "hum" }); g.appendChild(h);
    const dot = el("circle", { cx: cx + 22, cy: cy - 6, r: 7, class: "sensor", visibility: "hidden" }); g.appendChild(dot);
    const titulo = el("title", {}); titulo.textContent = `${p.id} - ${p.nombre}`; g.appendChild(titulo);
    g.addEventListener("click", () => {
      if (sensores.has(p.id)) return;   // la pinta el sensor, no se marca a mano
      const nueva = !regadas.has(p.id);
      nueva ? regadas.add(p.id) : regadas.delete(p.id); pintar();
      fetch(`${ESP32_URL}/parcelas/marcar?id=${p.id}&regada=${nueva ? 1 : 0}`, { method: "POST" }).catch(() => {});
    });
    capa.appendChild(g);
  }
  const tb = document.querySelector("#tabla tbody");
  for (const p of PARCELAS) tb.insertAdjacentHTML("beforeend", `<tr data-id="${p.id}"><td>${p.id}</td><td>${p.nombre}</td><td></td><td></td></tr>`);
}

function dibujarPorton() {
  const g = document.getElementById("porton"), P = PORTON;
  // recorrido de la punta de la hoja, de cerrado a abierto
  const rad = P.angulo * Math.PI / 180;
  const fx = P.x + P.largo * Math.cos(rad), fy = P.y + P.largo * Math.sin(rad);
  g.appendChild(el("path", { d: `M ${P.x + P.largo} ${P.y} A ${P.largo} ${P.largo} 0 0 ${P.angulo < 0 ? 0 : 1} ${fx} ${fy}`, class: "arco" }));
  const hoja = el("g", { id: "hoja" });
  hoja.appendChild(el("rect", { x: P.x, y: P.y - 7, width: P.largo, height: 14, rx: 3, class: "hoja" }));
  for (let i = 1; i < 5; i++) {
    const x = P.x + (P.largo / 5) * i;
    hoja.appendChild(el("line", { x1: x, y1: P.y - 5, x2: x, y2: P.y + 5, class: "hoja-barra" }));
  }
  const t = el("title", {}); t.textContent = "Portón: tocar para abrir o cerrar"; hoja.appendChild(t);
  hoja.style.transformOrigin = `${P.x}px ${P.y}px`;   // gira sobre la bisagra
  hoja.addEventListener("click", () => {
    const accion = portonAbierto > 50 || portonEstado === "abriendo" ? "cerrar" : "abrir";
    if (DEMO) { parent.postMessage({ agrocore: "cmd", accion }, ORIGEN); return; }
    fetch(`${ESP32_URL}/${accion}`, { method: "POST" }).then(consultarEsp32).catch(() => {});
  });
  g.appendChild(hoja);
  // postes: el de la bisagra y el del cierre
  g.appendChild(el("rect", { x: P.x - 8, y: P.y - 8, width: 16, height: 16, rx: 2, class: "poste" }));
  g.appendChild(el("rect", { x: P.x + P.largo + 1, y: P.y - 8, width: 16, height: 16, rx: 2, class: "poste" }));
  const txt = el("text", { x: P.x - 8, y: P.y + 28, class: "porton-txt", id: "porton-txt" }); txt.textContent = "PORTÓN";
  const sub = el("text", { x: P.x - 8, y: P.y + 44, class: "porton-sub", id: "porton-sub" });
  g.appendChild(txt); g.appendChild(sub);
}

function pintarPorton() {
  const giro = PORTON.angulo * portonAbierto / 100;
  document.getElementById("hoja").style.transform = `rotate(${giro}deg)`;
  document.getElementById("porton-sub").textContent = portonEstado
    ? `${portonEstado} · ${portonAbierto}% abierto` : "sin datos";
}

function pintar() {
  for (const g of document.querySelectorAll("#capa > g")) {
    const on = regadas.has(+g.dataset.id);
    g.querySelector("polygon").style.fill = on ? "var(--regada)" : "var(--seca)";
    const id = +g.dataset.id, con = sensores.has(id);
    g.querySelector(".hum").textContent = con ? sensores.get(id) + "%" : "";
    g.querySelector(".sensor").setAttribute("visibility", con ? "visible" : "hidden");
  }
  for (const tr of document.querySelectorAll("#tabla tbody tr")) {
    const on = regadas.has(+tr.dataset.id);
    tr.classList.toggle("regada", on);
    tr.cells[2].textContent = on ? "Regada" : "Sin regar";
    const id = +tr.dataset.id;
    tr.cells[3].textContent = sensores.has(id) ? sensores.get(id) + "% (sensor)" : "—";
  }
}

async function consultarEsp32() {
  try {
    const r = await fetch(ESP32_URL + "/parcelas", { signal: AbortSignal.timeout(2000) });
    const d = await r.json();
    regadas.clear(); (d.regadas || []).forEach(id => regadas.add(+id));
    sensores.clear(); (d.sensores || []).forEach(x => sensores.set(+x.id, +x.humedad));
    if (d.umbral) umbral = d.umbral;
    try {
      const e = await (await fetch(ESP32_URL + "/estado", { signal: AbortSignal.timeout(2000) })).json();
      portonAbierto = +e.abierto || 0; portonEstado = e.porton || "";
      pintarPorton();
    } catch {}
    document.getElementById("estado").textContent = "Conectado al ESP32 · " + new Date().toLocaleTimeString();
    pintar();
  } catch { /* sin ESP32: modo manual */ }
}

// Dentro del panel de AgroCore (?embed=1): solo el mapa, ocupando todo el espacio
if (new URLSearchParams(location.search).has("embed")) {
  document.getElementById("tabla").hidden = true;
  document.querySelector("h1").hidden = true;
  document.getElementById("estado").hidden = true;
  document.body.style.cssText = "height:100vh;display:flex;flex-direction:column;background:#fff";
  const m = document.getElementById("mapa");
  m.style.cssText = "flex:1;min-height:0;height:100%;width:100%";
  m.setAttribute("viewBox", "40 110 1540 720");   // recorta el margen vacío alrededor de las parcelas
}
dibujar(); dibujarPorton(); pintar(); pintarPorton();
if (DEMO) {
  document.getElementById("estado").textContent = "Demostración · datos simulados";
  document.getElementById("hoja").style.transition = "transform .3s linear";   // el panel manda la posición seguido
  addEventListener("message", e => {
    if ((ORIGEN !== "*" && e.origin !== ORIGEN) || !e.data || e.data.agrocore !== "estado") return;
    sensores.clear();
    (e.data.sensores || []).forEach(x => {
      sensores.set(+x.id, +x.humedad);
      +x.humedad >= umbral ? regadas.add(+x.id) : regadas.delete(+x.id);
    });
    portonAbierto = +e.data.abierto || 0; portonEstado = e.data.porton || "";
    pintar(); pintarPorton();
  });
} else {
  consultarEsp32(); setInterval(consultarEsp32, INTERVALO_MS);
}
</script>
</body>
</html>
)MAPA";

const char MAPA_PARCELAS_JS[] PROGMEM = R"MAPA(// Parcelas de la Finca Abuelo NITO. Coordenadas en píxeles del plano (viewBox 0 0 1600 900),
// calcadas de la foto del mapa en papel. No son coordenadas reales.
window.PARCELAS = [
  {id:1,  nombre:"Pinot Noir",         puntos:[[680,353],[1165,140],[1250,268],[700,472]]},
  {id:2,  nombre:"Bonarda",            puntos:[[720,466],[1030,398],[1090,495],[1010,530],[800,640],[760,642]]},
  {id:3,  nombre:"Bonarda",            puntos:[[1035,395],[1250,280],[1255,410],[1090,495]]},
  {id:4,  nombre:"Sirah",              puntos:[[1095,500],[1230,440],[1260,520],[1135,585]]},
  {id:5,  nombre:"Cabernet Franc",     puntos:[[1240,430],[1340,385],[1395,470],[1275,510]]},
  {id:6,  nombre:"Tempranillo",        puntos:[[1140,590],[1265,535],[1325,680],[1190,686]]},
  {id:7,  nombre:"Malbec Cot",         puntos:[[1275,530],[1440,470],[1500,580],[1320,630]]},
  {id:8,  nombre:"Semillon",           puntos:[[1325,638],[1370,620],[1400,682],[1335,686]]},
  {id:9,  nombre:"Sauvignon",          puntos:[[1370,620],[1420,600],[1450,682],[1400,682]]},
  {id:10, nombre:"Flame",              puntos:[[1305,695],[1420,695],[1440,780],[1345,780]]},
  {id:11, nombre:"Malbec",             puntos:[[1015,535],[1095,500],[1185,680],[1045,710]]},
  {id:12, nombre:"Malbec",             puntos:[[835,640],[1005,540],[1040,712],[845,697]]},
  {id:13, nombre:"Chandler",           puntos:[[790,650],[830,640],[840,697],[795,698]]},
  {id:14, nombre:"Elegant Lady",       puntos:[[870,720],[910,722],[910,775],[870,770]]},
  {id:15, nombre:"Setember snow",      puntos:[[910,722],[950,724],[950,778],[910,775]]},
  {id:16, nombre:"Caldessi 2020",      puntos:[[950,724],[990,726],[990,780],[950,778]]},
  {id:17, nombre:"Robado",             puntos:[[430,700],[720,704],[720,716],[430,713]]},
  {id:18, nombre:"Orange red",         puntos:[[530,718],[640,719],[640,731],[530,730]]},
  {id:19, nombre:"Feltala / Felicita (a confirmar)", puntos:[[705,623],[745,618],[752,693],[712,695]]},
  {id:20, nombre:"Rich Lady",          puntos:[[655,630],[705,623],[712,695],[662,695]]},
  {id:21, nombre:"Venus",              puntos:[[605,638],[655,630],[662,695],[610,695]]},
  {id:22, nombre:"Cal red",            puntos:[[560,645],[605,638],[610,695],[562,695]]},
  {id:23, nombre:"Black amber",        puntos:[[472,660],[560,645],[562,695],[474,695]]},
  {id:24, nombre:"Chardonay",          puntos:[[425,598],[705,478],[712,600],[430,662]]},
  {id:25, nombre:"Chardonay",          puntos:[[400,475],[680,353],[700,472],[420,590]]},
  {id:26, nombre:"Cabernet Sauvignon", puntos:[[165,585],[390,482],[415,630],[230,628]]},
  {id:27, nombre:"Chandler",           puntos:[[235,665],[270,655],[325,690],[320,708],[262,702]]},
  {id:28, nombre:"Aspirant Bouchet",   puntos:[[70,580],[160,580],[160,598],[70,598]]},
  {id:29, nombre:"Ancellota",          puntos:[[125,622],[160,606],[232,640],[215,657]]},
  {id:30, nombre:"Merlot",             puntos:[[1450,785],[1555,780],[1560,830],[1460,805]]},
  {id:31, nombre:"Pinot Grillo",       puntos:[[1420,600],[1505,580],[1530,680],[1450,682]]},
  {id:32, nombre:"Chenin",             puntos:[[1425,695],[1555,690],[1560,770],[1445,780]]},
  {id:33, nombre:"Ancellota",          puntos:[[100,603],[125,603],[125,625],[100,625]]},
  {id:34, nombre:"Membrillo",          puntos:[[58,614],[95,614],[95,636],[58,636]]},
];
)MAPA";
