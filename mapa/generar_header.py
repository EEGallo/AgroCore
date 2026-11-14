#!/usr/bin/env python3
"""Genera riego_esp32/mapa_web.h con el mapa embebido para que lo sirva el ESP32.
Correr después de modificar index.html o parcelas.js:  python3 mapa/generar_header.py"""
from pathlib import Path

aqui = Path(__file__).resolve().parent
html = (aqui / "index.html").read_text(encoding="utf-8")
js = (aqui / "parcelas.js").read_text(encoding="utf-8")
for texto in (html, js):
    assert ")MAPA\"" not in texto, "el contenido no puede tener )MAPA\""

salida = aqui.parent / "riego_esp32" / "mapa_web.h"
salida.write_text(
    "// ARCHIVO GENERADO por mapa/generar_header.py — no editar a mano\n"
    "#pragma once\n#include <pgmspace.h>\n\n"
    f'const char MAPA_HTML[] PROGMEM = R"MAPA({html})MAPA";\n\n'
    f'const char MAPA_PARCELAS_JS[] PROGMEM = R"MAPA({js})MAPA";\n',
    encoding="utf-8",
)
print("Generado", salida)
