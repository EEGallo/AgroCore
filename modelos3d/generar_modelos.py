"""Genera piñón y cremallera para el portón (motor 28BYJ-48) en STL.

Uso:  python generar_modelos.py      (requiere numpy, trimesh, manifold3d, shapely, mapbox_earcut)

Recorrido del portón = 2 vueltas del eje (PASOS_RECORRIDO en riego_esp32.ino)
  -> 2 * pi * (MODULO * DIENTES) = 113 mm con los valores por defecto.
Si cambias MODULO o DIENTES, ajusta PASOS_RECORRIDO en el .ino:
  PASOS_RECORRIDO = PASOS_POR_VUELTA * RECORRIDO_MM / (pi * MODULO * DIENTES)
"""
import math
import numpy as np
import shapely.geometry as sg
from shapely.ops import unary_union
from shapely import affinity
import trimesh

# ---------------- parámetros (mm) ----------------
MODULO = 1.5            # tamaño del diente
DIENTES = 12            # dientes del piñón
ANGULO = math.radians(20)
ANCHO = 6.0             # grosor de los dientes (el eje del motor tiene ~6 mm útiles)
HOLGURA_PINON = 0.10    # juego (backlash) restado al diente del piñón
HOLGURA_CREM = 0.20     # juego restado al diente de la cremallera

# agujero en D del eje 28BYJ-48 (5 mm de diámetro, 3 mm entre planos) + tolerancia de impresión
EJE_D = 5.0 + 0.15
EJE_PLANOS = 3.0 + 0.15

N_DIENTES_CREM = 28     # 28 * 4.712 = 131.9 mm (cubre los 113 mm de recorrido + el piñón)
BASE_ALTO = 3.0         # grosor de la base de la cremallera
ALETA_ANCHO = 16.0      # ancho de la aleta con los agujeros para tornillos
TORNILLO_D = 2.7        # agujero para tornillo M2.5 / autorroscante
CABEZA_D = 4.8          # avellanado
# -------------------------------------------------

R = MODULO * DIENTES / 2           # radio primitivo
ADD = MODULO                       # addendum
DED = 1.25 * MODULO                # dedendum
PASO = math.pi * MODULO


def inv(a):
    return math.tan(a) - a


def pinon():
    rb = R * math.cos(ANGULO)
    ra, rr = R + ADD, R - DED
    # semiángulo del diente en la base, menos el juego
    th_b = math.pi / (2 * DIENTES) + inv(ANGULO) - (HOLGURA_PINON / 2) / R
    pts = []
    for k in range(DIENTES):
        phi = 2 * math.pi * k / DIENTES
        rs = np.linspace(max(rb, rr), ra, 12)
        flanco = [(r, th_b - inv(math.acos(rb / r))) for r in rs]
        izq = [(rr, th_b)] + ([(rb, th_b)] if rr < rb else []) + flanco[1:]
        izq = [(r, phi - t) for r, t in [(rr, th_b)] + flanco]
        der = [(r, phi + t) for r, t in reversed([(rr, th_b)] + flanco)]
        tramo = izq + der
        pts += [(r * math.cos(a), r * math.sin(a)) for r, a in tramo]
        # arco de raíz hasta el siguiente diente
        a0 = phi + th_b
        a1 = 2 * math.pi * (k + 1) / DIENTES - th_b
        for a in np.linspace(a0, a1, 4)[1:-1]:
            pts.append((rr * math.cos(a), rr * math.sin(a)))
    contorno = sg.Polygon(pts).buffer(0)
    d = sg.Point(0, 0).buffer(EJE_D / 2, 64).intersection(
        sg.box(-EJE_PLANOS / 2, -EJE_D, EJE_PLANOS / 2, EJE_D))
    perfil = contorno.difference(d)
    return trimesh.creation.extrude_polygon(perfil, ANCHO)


def cremallera():
    largo = N_DIENTES_CREM * PASO
    t = PASO / 2 - HOLGURA_CREM          # grosor del diente en la línea primitiva
    yp = DED                             # altura de la línea primitiva sobre la raíz
    tg = math.tan(ANGULO)
    mitad_raiz = t / 2 + yp * tg
    mitad_punta = t / 2 - ADD * tg
    formas = [sg.box(0, -BASE_ALTO, largo, 0.01)]
    for k in range(N_DIENTES_CREM):
        cx = (k + 0.5) * PASO
        formas.append(sg.Polygon([(cx - mitad_raiz, 0), (cx + mitad_raiz, 0),
                                  (cx + mitad_punta, DED + ADD), (cx - mitad_punta, DED + ADD)]))
    perfil = unary_union(formas)
    cuerpo = trimesh.creation.extrude_polygon(perfil, ANCHO)       # extruye en +z
    cuerpo.apply_translation([0, 0, -ANCHO / 2])
    aleta = trimesh.creation.box([largo, BASE_ALTO, ALETA_ANCHO])
    aleta.apply_translation([largo / 2, -BASE_ALTO / 2, 0])
    sol = trimesh.boolean.union([cuerpo, aleta], engine="manifold")
    # agujeros avellanados (se restan): 3 por lado
    for x in (10, largo / 2, largo - 10):
        for z in (-5.5, 5.5):
            cil = trimesh.creation.cylinder(TORNILLO_D / 2, BASE_ALTO * 3, sections=32)
            cil.apply_transform(trimesh.transformations.rotation_matrix(math.pi / 2, [1, 0, 0]))
            cil.apply_translation([x, 0, z])
            # avellanado a 45 grados: base (radio CABEZA_D/2) en la cara superior de la aleta, punta hacia abajo
            alto = CABEZA_D / 2
            cono = trimesh.creation.cone(CABEZA_D / 2, alto, sections=32)
            cono.apply_transform(trimesh.transformations.rotation_matrix(math.pi / 2, [1, 0, 0]))
            cono.apply_translation([x, 0.01, z])
            sol = trimesh.boolean.difference([sol, cil, cono], engine="manifold")
    return sol


def interferencia(pin, crem):
    """Volumen de choque entre piñón y cremallera a varios ángulos (debe ser ~0)."""
    peor = 0.0
    for deg in range(0, 360 // DIENTES * 2, 3):
        a = math.radians(deg)
        p = pin.copy()
        p.apply_translation([0, 0, -ANCHO / 2])
        p.apply_transform(trimesh.transformations.rotation_matrix(a, [0, 0, 1]))
        p.apply_translation([14 * PASO - R * a, DED + R, 0])   # rueda sin deslizar sobre la línea primitiva
        c = crem.copy()
        v = trimesh.boolean.intersection([p, c], engine="manifold").volume
        peor = max(peor, v)
    return peor


if __name__ == "__main__":
    import os
    aqui = os.path.dirname(os.path.abspath(__file__))
    pin = pinon()
    crem = cremallera()
    # interferencia en la posición de montaje (centrados en z)
    choque = interferencia(pin, crem)
    # orientación de impresión: la cremallera boca abajo sobre su aleta (y -> z)
    imp = crem.copy()
    imp.apply_transform(trimesh.transformations.rotation_matrix(math.pi / 2, [1, 0, 0]))
    imp.apply_translation(-imp.bounds[0])
    pin.apply_translation(-pin.bounds[0])
    pin.export(os.path.join(aqui, "pinon_28BYJ48.stl"))
    imp.export(os.path.join(aqui, "cremallera.stl"))
    print(f"Piñón: {pin.extents.round(2)} mm  cerrado={pin.is_watertight}  vol={pin.volume:.0f} mm3")
    print(f"Cremallera: {imp.extents.round(2)} mm  cerrado={imp.is_watertight}  vol={imp.volume:.0f} mm3")
    print(f"Recorrido por 2 vueltas: {2 * 2 * math.pi * R:.1f} mm")
    print(f"Choque máx. piñón/cremallera: {choque:.3f} mm3")
