"""Kristal Vadisi'nin modelleri: ada, adacıklar, taş platformlar, ağaçlar, kayalar, kristaller, mantar, dönen kütük,
bayrak, tabela, bulutlar, gökyüzü kubbesi ve karakterin yuvarlak gölgesi."""
import math
import os

import numpy as np

from glb import Material, Node, write_glb
from mesh import (Builder, bipyramid, box, cone, disc, icosphere, prism, ring, rot_x, rot_y, rot_z, transform)
import textures

# --- Arazinin yüksekliği: oyunun sahnesi de aynı formülü kullanır (nesneler zemine oturur) ---

PLATEAU_CENTER = (7.5, -6.5)
PLATEAU_TOP_RADIUS = 4.2
PLATEAU_BASE_RADIUS = 5.8
PLATEAU_HEIGHT = 5.0


def base_height(x, z):
    """Adanın yüzeyinin hafif dalgalanması (yayla hariç)."""
    return (0.22 * math.sin(0.55 * x + 1.3) * math.cos(0.47 * z - 0.4)
            + 0.12 * math.sin(0.9 * x + 1.4 * z + 2.0)
            + 0.08 * math.cos(1.7 * x - 1.1 * z))


def ground_height(x, z):
    """Nesnelerin oturduğu yükseklik: yaylanın üstünde +PLATEAU_HEIGHT. Yaylanın yamacı (iki yarıçap arası) kayalık
    duvardır; oraya nesne konmaz."""
    d = math.hypot(x - PLATEAU_CENTER[0], z - PLATEAU_CENTER[1])
    t = min(max((PLATEAU_BASE_RADIUS - d) / (PLATEAU_BASE_RADIUS - PLATEAU_TOP_RADIUS), 0.0), 1.0)
    return base_height(x, z) + PLATEAU_HEIGHT * t * t * (3.0 - 2.0 * t)


def plateau_rim_radius(phi):
    """Yaylanın üst kenarı (merkezine göre açıyla): düz kısmın (PLATEAU_TOP_RADIUS) içinde kalır."""
    return 3.85 + 0.17 * math.sin(3.0 * phi + 0.7) + 0.1 * math.cos(5.0 * phi + 2.1)


def island_radius(theta):
    return 15.5 + 1.0 * math.sin(3.0 * theta + 0.5) + 0.6 * math.cos(5.0 * theta + 1.0)


def islet_height(x, z):
    return 0.08 * math.sin(1.3 * x + 0.4) * math.cos(1.1 * z - 0.7) + 0.05 * math.sin(2.1 * x - 1.7 * z)


def islet_radius(theta):
    return 4.3 + 0.35 * math.sin(4.0 * theta + 0.3) + 0.25 * math.cos(3.0 * theta + 1.2)


# --- Renk paleti ---

def palette():
    return {
        "grass": Material("Çimen", "#7cc552", roughness=0.95),
        "cliff": Material("Kayalık", "#8f8a86", roughness=0.9),
        "dirt": Material("Toprak", "#a0703f", roughness=1.0),
        "under": Material("Ada Altı", "#7b6a60", roughness=1.0),
        "stone": Material("Taş", "#a3a7b0", roughness=0.85),
        "bark": Material("Kabuk", "#7a4e2d", roughness=1.0),
        "pine": Material("Çam Yaprağı", "#3e8e4c", roughness=0.9),
        "leaf": Material("Yaprak", "#6cc24a", roughness=0.9),
        "leaf2": Material("Açık Yaprak", "#8fd657", roughness=0.9),
        "bush": Material("Çalı", "#4fa83d", roughness=0.9),
        "rock": Material("Kaya", "#9a9ea8", roughness=0.85),
        "crystal": Material("Kristal", "#5ce1e6", roughness=0.12, emissive="#1aa6b8"),
        "crystal_purple": Material("Mor Kristal", "#b57bff", roughness=0.15, emissive="#6a32c8"),
        "cap": Material("Mantar Şapkası", "#e8483b", roughness=0.55),
        "dots": Material("Benekler", "#fff4e0", roughness=0.6),
        "stem": Material("Mantar Sapı", "#f3e3c3", roughness=0.8),
        "log": Material("Kütük", "#8b5a2b", roughness=0.95),
        "rings": Material("Kesik", "#d9b07a", roughness=0.9),
        "pole": Material("Direk", "#5b4636", roughness=0.8),
        "flag": Material("Bayrak", "#b9c0cc", roughness=0.7, double_sided=True),
        "board": Material("Tabela", "#d29a5c", roughness=0.9),
        "cloud": Material("Bulut", "#ffffff", roughness=1.0, emissive="#5a6470"),
        "petal_pink": Material("Pembe Taç", "#ff6b9a", roughness=0.8, double_sided=True),
        "petal_yellow": Material("Sarı Taç", "#ffd23f", roughness=0.8, double_sided=True),
        "petal_white": Material("Beyaz Taç", "#fff7ef", roughness=0.8, double_sided=True),
        "flower_center": Material("Çiçek Ortası", "#ffb400", roughness=0.8),
        "blade": Material("Ot", "#5daf3f", roughness=0.9, double_sided=True),
        # Opak çizilir: çimenin gölgedeki tonu; iç daire koyu, dış halka açık (yumuşak kenar hissi).
        "shadow": Material("Gölge", "#2a4419", roughness=1.0),
        "shadow_edge": Material("Gölge Kenarı", "#3b5c26", roughness=1.0),
    }


def _write(path, name, builder, children=None):
    write_glb(path, [Node(name, builder.primitives() if builder else [], children=children)])


# --- Ada ---

def _side_walls(b, top, layers, tip, first_material, rest_material):
    """Kapalı bir halkadan aşağı inen duvar katmanları ve sivri alt uç; yüzler dışa bakar (halka saat yönünün tersine:
    yukarıdan bakınca açı artarak). layers: her biri halkayla aynı sayıda nokta."""
    count = len(top)
    previous = top
    for index, current in enumerate(layers):
        material = first_material if index == 0 else rest_material
        for i in range(count):
            j = (i + 1) % count
            b.quad(material, previous[i], previous[j], current[j], current[i])
        previous = current
    if tip is not None:
        for i in range(count):
            j = (i + 1) % count
            b.tri(rest_material, previous[i], previous[j], tip)


def _top_surface(b, rings, center_point, material_for):
    """Kutupsal ızgaradan yukarı bakan yüzey: rings[k][i], merkezden dışa halkalar."""
    segments = len(rings[0])

    def up(a, c, d):
        n = np.cross(c - a, d - a)
        if n[1] < 0:
            c, d = d, c
        b.tri(material_for(a, c, d), a, c, d)

    for i in range(segments):
        up(center_point, rings[0][(i + 1) % segments], rings[0][i])
    for k in range(len(rings) - 1):
        for i in range(segments):
            j = (i + 1) % segments
            up(rings[k][i], rings[k + 1][i], rings[k + 1][j])
            up(rings[k][i], rings[k][j], rings[k + 1][j])


def build_island(p, rng):
    b = Builder(uv_scale=2.0)
    rings_count, segments = 15, 72
    # Üst yüzey: kutupsal ızgara; dış halka sarsılmaz (kenarın düzgün durması için). Yayla ayrı parça (aşağıda).
    rings = []
    for k in range(1, rings_count + 1):
        ring_points = []
        for i in range(segments):
            theta = 2.0 * math.pi * i / segments
            fraction = k / rings_count
            if k < rings_count:
                theta += rng.uniform(-0.25, 0.25) * 2.0 * math.pi / segments
                fraction += rng.uniform(-0.25, 0.25) / rings_count
            r = fraction * island_radius(theta)
            x, z = math.cos(theta) * r, math.sin(theta) * r
            ring_points.append(np.array([x, base_height(x, z), z]))
        rings.append(ring_points)
    _top_surface(b, rings, np.array([0.0, base_height(0.0, 0.0), 0.0]), lambda *_: p["grass"])

    # Kenar: çimenin altından toprak şerit, sonra aşağı doğru daralan kayalık. Hiçbir katman kenardan dışarı taşmaz.
    edge = rings[-1]
    band = [np.array([e[0] * 0.995, min(e[1] - 0.75, -0.55), e[2] * 0.995]) for e in edge]
    layers = [band]
    for scale, y, spread in [(0.96, -1.7, 0.03), (0.86, -3.4, 0.05), (0.7, -6.0, 0.06), (0.48, -9.2, 0.06), (0.24, -12.4, 0.05)]:
        layer = []
        for e in edge:
            factor = scale * (1.0 - rng.uniform(0.0, spread))
            layer.append(np.array([e[0] * factor, y + rng.uniform(-0.45, 0.45), e[2] * factor]))
        layers.append(layer)
    _side_walls(b, edge, layers, np.array([0.4, -15.0, -0.3]), p["dirt"], p["under"])

    _plateau(b, p, rng)
    return b


def _plateau(b, p, rng):
    """Yayla: düz, çimenli üst ve dört yanı kayalık duvar. Duvarın dibi adanın yüzeyinin biraz altına iner (arada boşluk
    kalmaz); üstü ground_height'le aynı yükseklikte (nesneler oturur)."""
    cx, cz = PLATEAU_CENTER
    segments, rings_count = 40, 5
    rings = []
    for k in range(1, rings_count + 1):
        ring_points = []
        for i in range(segments):
            phi = 2.0 * math.pi * i / segments
            fraction = k / rings_count
            if k < rings_count:
                phi += rng.uniform(-0.2, 0.2) * 2.0 * math.pi / segments
                fraction += rng.uniform(-0.15, 0.15) / rings_count
            r = fraction * plateau_rim_radius(phi)
            x, z = cx + math.cos(phi) * r, cz + math.sin(phi) * r
            ring_points.append(np.array([x, ground_height(x, z), z]))
        rings.append(ring_points)
    _top_surface(b, rings, np.array([cx, ground_height(cx, cz), cz]), lambda *_: p["grass"])

    rim = rings[-1]
    layers = []
    # (dışa genişleme, yükseklik oranı, sarsıntı): üstte ince toprak şerit, sonra genişleyerek inen kaya
    for out, height, jitter in [(0.12, 0.92, 0.0), (0.45, 0.66, 0.18), (0.85, 0.38, 0.22), (1.25, 0.14, 0.2)]:
        layer = []
        for i, e in enumerate(rim):
            phi = 2.0 * math.pi * i / segments
            r = math.hypot(e[0] - cx, e[2] - cz) + out + rng.uniform(-jitter, jitter)
            x, z = cx + math.cos(phi) * r, cz + math.sin(phi) * r
            y = base_height(x, z) + PLATEAU_HEIGHT * height + rng.uniform(-jitter, jitter)
            layer.append(np.array([x, y, z]))
        layers.append(layer)
    foot = []
    for i, e in enumerate(rim):
        phi = 2.0 * math.pi * i / segments
        r = math.hypot(e[0] - cx, e[2] - cz) + 1.5 + rng.uniform(-0.12, 0.12)
        x, z = cx + math.cos(phi) * r, cz + math.sin(phi) * r
        foot.append(np.array([x, base_height(x, z) - 0.6, z]))
    layers.append(foot)
    _side_walls(b, rim, layers, None, p["dirt"], p["cliff"])


def build_islet(p, rng):
    b = Builder(uv_scale=2.0)
    rings_count, segments = 5, 30
    rings = []
    for k in range(1, rings_count + 1):
        ring_points = []
        for i in range(segments):
            theta = 2.0 * math.pi * i / segments
            fraction = k / rings_count
            if k < rings_count:
                theta += rng.uniform(-0.2, 0.2) * 2.0 * math.pi / segments
                fraction += rng.uniform(-0.2, 0.2) / rings_count
            r = fraction * islet_radius(theta)
            x, z = math.cos(theta) * r, math.sin(theta) * r
            ring_points.append(np.array([x, islet_height(x, z), z]))
        rings.append(ring_points)
    _top_surface(b, rings, np.array([0.0, islet_height(0.0, 0.0), 0.0]), lambda *_: p["grass"])
    edge = rings[-1]
    layers = [[np.array([e[0] * 0.995, -0.55, e[2] * 0.995]) for e in edge]]
    for scale, y, spread in [(0.9, -1.6, 0.06), (0.62, -3.4, 0.08), (0.3, -5.2, 0.08)]:
        layers.append([np.array([e[0] * scale * (1.0 - rng.uniform(0.0, spread)), y + rng.uniform(-0.3, 0.3),
                                 e[2] * scale * (1.0 - rng.uniform(0.0, spread))]) for e in edge])
    _side_walls(b, edge, layers, np.array([0.1, -6.6, 0.2]), p["dirt"], p["under"])
    return b


def build_stone_platform(p, rng):
    b = Builder(uv_scale=2.0)
    n = 7
    top = ring(n, 1.32, 0.0, 0.2, 0.06, rng)
    grass_bottom = [(x * 1.03, -0.14, z * 1.03) for x, _, z in top]
    body = [(x * 0.97, -0.62, z * 0.97) for x, _, z in top]
    lower = [(x * 0.55 + rng.uniform(-0.1, 0.1), -1.15, z * 0.55 + rng.uniform(-0.1, 0.1)) for x, _, z in top]
    tip = (0.05, -1.75, -0.05)
    for i in range(n):
        j = (i + 1) % n
        b.tri(p["grass"], (0.0, 0.02, 0.0), top[j], top[i])
        b.quad(p["grass"], top[i], top[j], grass_bottom[j], grass_bottom[i])
        b.quad(p["stone"], grass_bottom[i], grass_bottom[j], body[j], body[i])
        b.quad(p["stone"], body[i], body[j], lower[j], lower[i])
        b.tri(p["stone"], lower[i], lower[j], tip)
    _flip_inward(b)
    return b


def _flip_inward(builder):
    """Kurulan parçalarda, merkezden içe bakan üçgenleri dışa çevirir (elle dizilen halkalar için)."""
    for key in builder.order:
        material, positions, normals, coords = builder.parts[key]
        pts = np.array(positions)
        center = np.array([0.0, pts[:, 1].mean() if len(pts) else 0.0, 0.0])
        for t in range(0, len(positions), 3):
            a, b2, c = pts[t], pts[t + 1], pts[t + 2]
            n = np.cross(b2 - a, c - a)
            mid = (a + b2 + c) / 3.0
            outward = mid - center
            if abs(n[1]) > 0.8 * np.linalg.norm(n):   # yatay yüzler: üst yüz yukarı, alt yüz aşağı
                outward = np.array([0.0, 1.0 if mid[1] >= center[1] else -1.0, 0.0])
            if np.dot(n, outward) < 0:
                positions[t + 1], positions[t + 2] = positions[t + 2], positions[t + 1]
                coords[t + 1], coords[t + 2] = coords[t + 2], coords[t + 1]
                nn = -np.asarray(normals[t])
                normals[t] = normals[t + 1] = normals[t + 2] = nn


# --- Bitkiler ve kayalar ---

def build_pine(p, rng):
    b = Builder()
    b.add(p["bark"], *prism(6, 0.2, 0.14, 0.0, 1.1, rng=rng))
    tiers = [(1.35, 0.75, 2.15), (1.05, 1.6, 2.95), (0.72, 2.4, 3.75)]
    for radius, y0, y1 in tiers:
        v, f = cone(7, radius, y0, y1, phase=rng.uniform(0, 1), jitter=0.08, rng=rng)
        b.add(p["pine"], v, f, transform(rotation=rot_z(rng.uniform(-0.05, 0.05)) @ rot_x(rng.uniform(-0.05, 0.05))))
    return b


def build_round_tree(p, rng):
    b = Builder()
    b.add(p["bark"], *prism(6, 0.19, 0.13, 0.0, 1.6, rng=rng))
    b.add(p["bark"], *prism(5, 0.08, 0.05, 0.0, 0.7, rng=rng), transform(rotation=rot_z(-0.8), translation=(0.05, 1.0, 0.0)))
    v, f = icosphere(1, 1.15, 0.1, rng)
    b.add(p["leaf"], v, f, transform(scale=(1.0, 0.9, 1.0), translation=(0.0, 2.35, 0.0)))
    v, f = icosphere(1, 0.75, 0.12, rng)
    b.add(p["leaf2"], v, f, transform(translation=(0.65, 1.95, 0.35)))
    v, f = icosphere(1, 0.6, 0.12, rng)
    b.add(p["leaf2"], v, f, transform(translation=(-0.55, 2.0, -0.4)))
    return b


def build_bush(p, rng):
    b = Builder()
    for (x, y, z, r) in [(0.0, 0.35, 0.0, 0.55), (0.45, 0.28, 0.2, 0.4), (-0.4, 0.25, -0.15, 0.42)]:
        v, f = icosphere(1, r, 0.12, rng)
        b.add(p["bush"], v, f, transform(scale=(1.0, 0.85, 1.0), translation=(x, y, z)))
    return b


def build_rock(p, rng, stretch=(1.25, 0.8, 1.0)):
    b = Builder()
    v, f = icosphere(1, 0.8, 0.18, rng)
    b.add(p["rock"], v, f, transform(scale=stretch, translation=(0.0, 0.35, 0.0)))
    return b


def build_flowers(p, rng):
    b = Builder()
    colors = [p["petal_pink"], p["petal_yellow"], p["petal_white"]]
    for k in range(7):
        a = rng.uniform(0, 2 * math.pi)
        r = rng.uniform(0.05, 0.55)
        x, z = math.cos(a) * r, math.sin(a) * r
        h = rng.uniform(0.22, 0.42)
        b.add(p["blade"], *box((0.035, h, 0.035), (x, h / 2.0, z)))
        petals = colors[k % 3]
        v, f = disc(5, rng.uniform(0.09, 0.13), 0.0, rng.uniform(0, 1))
        b.add(petals, v, f, transform(rotation=rot_x(rng.uniform(-0.3, 0.3)), translation=(x, h, z)))
        v, f = icosphere(0, 0.04)
        b.add(p["flower_center"], v, f, transform(translation=(x, h + 0.02, z)))
    return b


def build_grass_tuft(p, rng):
    b = Builder()
    for k in range(6):
        a = 2.0 * math.pi * k / 6 + rng.uniform(-0.3, 0.3)
        base = np.array([math.cos(a) * 0.08, 0.0, math.sin(a) * 0.08])
        side = np.array([-math.sin(a), 0.0, math.cos(a)]) * 0.05
        lean = np.array([math.cos(a), 0.0, math.sin(a)]) * rng.uniform(0.1, 0.22)
        tip = base + lean + np.array([0.0, rng.uniform(0.28, 0.45), 0.0])
        b.tri(p["blade"], base - side, base + side, tip)
    return b


# --- Oyun nesneleri ---

def build_crystal(p, material_key="crystal"):
    b = Builder()
    v, f = bipyramid(6, 0.3, 0.58, 0.42, band=0.12, phase=0.3)
    b.add(p[material_key], v, f)
    return b


def build_crystal_cluster(p, rng):
    b = Builder()
    for (x, z, s, tilt, key) in [(0.0, 0.0, 1.0, 0.0, "crystal_purple"), (0.35, 0.15, 0.6, 0.45, "crystal_purple"),
                                 (-0.3, 0.2, 0.55, -0.5, "crystal"), (0.05, -0.35, 0.5, 0.35, "crystal_purple"),
                                 (-0.2, -0.2, 0.4, -0.3, "crystal")]:
        v, f = bipyramid(6, 0.22, 0.6, 0.1, band=0.1, phase=rng.uniform(0, 1))
        axis = rot_y(rng.uniform(0, 2 * math.pi)) @ rot_z(tilt)
        b.add(p[key], v, f, transform(scale=(s, s, s), rotation=axis, translation=(x, 0.08 * s, z)))
    return b


def build_mushroom(p, rng):
    b = Builder()
    b.add(p["stem"], *prism(8, 0.36, 0.3, 0.0, 0.62, rng=rng))
    _flip_inward(b)
    # şapka: kubbe (kat kat halkalar), tepede tek nokta, altı düz; bütün yüzler dışa bakar
    rings = []
    for k, (r, y) in enumerate([(0.55, 0.5), (1.0, 0.62), (0.98, 0.82), (0.8, 1.0), (0.48, 1.13)]):
        rings.append(ring(10, r, y, 0.1 * k))
    for k in range(len(rings) - 1):
        for i in range(10):
            j = (i + 1) % 10
            b.quad(p["cap"], rings[k][i], rings[k + 1][i], rings[k + 1][j], rings[k][j])
    for i in range(10):
        j = (i + 1) % 10
        b.tri(p["cap"], rings[-1][j], rings[-1][i], (0.0, 1.18, 0.0))
        b.tri(p["stem"], rings[0][i], rings[0][j], (0.0, 0.5, 0.0))
    # benekler
    for (a, el, r) in [(0.2, 0.55, 0.14), (1.6, 0.45, 0.12), (2.9, 0.6, 0.15), (4.2, 0.5, 0.11), (5.3, 0.62, 0.13), (0.0, 1.45, 0.13)]:
        normal = np.array([math.cos(a) * math.cos(el), math.sin(el), math.sin(a) * math.cos(el)])
        position = np.array([normal[0] * 0.98, 0.6 + normal[1] * 0.58, normal[2] * 0.98])
        v, f = disc(6, r, 0.0)
        axis = np.cross([0.0, 1.0, 0.0], normal)
        angle = math.acos(max(-1.0, min(1.0, normal[1])))
        rotation = _axis_angle(axis, angle)
        b.add(p["dots"], v, f, transform(rotation=rotation, translation=position + normal * 0.02))
    return b


def _axis_angle(axis, angle):
    axis = np.asarray(axis, dtype=np.float64)
    length = np.linalg.norm(axis)
    if length < 1e-9:
        return np.eye(3)
    x, y, z = axis / length
    c, s = math.cos(angle), math.sin(angle)
    C = 1 - c
    return np.array([[c + x * x * C, x * y * C - z * s, x * z * C + y * s],
                     [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
                     [z * x * C - y * s, z * y * C + x * s, c + z * z * C]])


def build_spinner_parts(p, rng):
    stump = Builder()
    stump.add(p["log"], *prism(8, 0.62, 0.55, 0.0, 0.5, rng=rng, caps=False))
    v, f = disc(8, 0.55, 0.5)
    stump.add(p["rings"], v, f)
    v, f = disc(8, 0.3, 0.51)
    stump.add(p["log"], v, f)
    for a in (0.3, 2.2, 4.1):   # kökler
        v, f = prism(4, 0.14, 0.05, 0.0, 0.7)
        stump.add(p["log"], v, f, transform(rotation=rot_y(a) @ rot_z(1.2), translation=(math.cos(a) * 0.5, 0.12, -math.sin(a) * 0.5)))
    arm = Builder()
    v, f = prism(8, 0.3, 0.3, -4.5, 4.5, caps=False)
    arm.add(p["log"], v, f, transform(rotation=rot_z(math.pi / 2)))
    for side in (-1.0, 1.0):
        v, f = disc(8, 0.3, 0.0)
        arm.add(p["rings"], v, f, transform(rotation=rot_z(-side * math.pi / 2), translation=(side * 4.5, 0.0, 0.0)))
    # gövdeye bağlayan dikme
    arm.add(p["log"], *prism(6, 0.16, 0.16, -0.6, 0.0))
    # kütükteki dallar (hangi yöne döndüğü görülsün)
    for x in (-2.6, 1.8):
        v, f = prism(5, 0.09, 0.05, 0.0, 0.5)
        arm.add(p["log"], v, f, transform(rotation=rot_z(-0.3), translation=(x, 0.22, 0.0)))
        v, f = icosphere(1, 0.22, 0.1, rng)
        arm.add(p["leaf2"], v, f, transform(translation=(x + 0.12, 0.72, 0.0)))
    return stump, arm


def build_flag_parts(p, rng):
    pole = Builder()
    pole.add(p["stone"], *prism(6, 0.4, 0.32, 0.0, 0.22, rng=rng))
    pole.add(p["pole"], *prism(6, 0.06, 0.05, 0.2, 2.55))
    v, f = icosphere(1, 0.09)
    pole.add(p["dots"], v, f, transform(translation=(0.0, 2.6, 0.0)))
    cloth = Builder()
    # dalgalı kumaş: x boyunca şeritler
    columns, rows = 6, 2
    width, top, bottom = 1.05, 2.45, 1.75
    points = [[None] * (rows + 1) for _ in range(columns + 1)]
    for c in range(columns + 1):
        u = c / columns
        for r in range(rows + 1):
            v_ = r / rows
            y = bottom + (top - bottom) * v_ - u * 0.08
            points[c][r] = (0.06 + u * width, y, math.sin(u * math.pi * 1.6) * 0.12 * u)
    for c in range(columns):
        for r in range(rows):
            cloth.quad(p["flag"], points[c][r], points[c + 1][r], points[c + 1][r + 1], points[c][r + 1])
    return pole, cloth


def build_sign(p, rng):
    b = Builder()
    for x in (-0.75, 0.75):
        b.add(p["pole"], *box((0.14, 1.9, 0.14), (x, 0.95, 0.0)))
    b.add(p["board"], *box((2.0, 1.0, 0.1), (0.0, 1.35, 0.06)))
    b.add(p["pole"], *box((2.1, 0.1, 0.16), (0.0, 1.9, 0.06)))
    b.add(p["pole"], *box((2.1, 0.08, 0.14), (0.0, 0.83, 0.06)))
    return b


def build_cloud(p, rng, puffs):
    b = Builder()
    for (x, y, z, r) in puffs:
        v, f = icosphere(1, r, 0.08, rng)
        b.add(p["cloud"], v, f, transform(scale=(1.0, 0.72, 1.0), translation=(x, y, z)))
    return b


def build_shadow(p):
    b = Builder()
    v, f = disc(20, 0.24, 0.002)
    b.add(p["shadow"], v, f)
    n = 20
    inner, outer = ring(n, 0.24, 0.0), ring(n, 0.36, 0.0)
    v = inner + outer
    f = []
    for i in range(n):
        j = (i + 1) % n
        f.append((i, j, n + j))
        f.append((i, n + j, n + i))
    b.add(p["shadow_edge"], v, f)
    return b


def build_sky():
    b = Builder()
    sky = Material("Gökyüzü", "#000000", roughness=1.0, emissive=(1.0, 1.0, 1.0), emissive_texture=textures.png_bytes(textures.sky_gradient()))
    lat, lon = 14, 28
    points = []
    for i in range(lat + 1):
        phi = math.pi * i / lat            # 0 üst, pi alt
        row = []
        for j in range(lon + 1):
            theta = 2.0 * math.pi * j / lon
            row.append(((math.sin(phi) * math.cos(theta), math.cos(phi), math.sin(phi) * math.sin(theta)), (j / lon, i / lat)))
        points.append(row)
    for i in range(lat):
        for j in range(lon):
            (a, ua), (bb, ub) = points[i][j], points[i][j + 1]
            (c, uc), (d, ud) = points[i + 1][j + 1], points[i + 1][j]
            # içe bakan: içeriden görülecek
            b.tri(sky, a, d, c, [ua, ud, uc])
            b.tri(sky, a, c, bb, [ua, uc, ub])
    _flip_to_center(b)
    return b


def _flip_to_center(builder):
    for key in builder.order:
        material, positions, normals, coords = builder.parts[key]
        for t in range(0, len(positions), 3):
            a, b2, c = (np.asarray(positions[t + k]) for k in range(3))
            n = np.cross(b2 - a, c - a)
            mid = (a + b2 + c) / 3.0
            if np.dot(n, mid) > 0:   # dışa bakıyor: içe çevir
                positions[t + 1], positions[t + 2] = positions[t + 2], positions[t + 1]
                coords[t + 1], coords[t + 2] = coords[t + 2], coords[t + 1]
            nn = -np.asarray(mid) / max(np.linalg.norm(mid), 1e-9)
            normals[t] = normals[t + 1] = normals[t + 2] = nn


def generate(directory):
    os.makedirs(directory, exist_ok=True)
    p = palette()
    rng = np.random.default_rng(7)
    _write(os.path.join(directory, "Ada.glb"), "Ada", build_island(p, rng))
    _write(os.path.join(directory, "Adacik.glb"), "Adacık", build_islet(p, np.random.default_rng(11)))
    _write(os.path.join(directory, "TasPlatform.glb"), "Taş Platform", build_stone_platform(p, np.random.default_rng(3)))
    _write(os.path.join(directory, "Cam.glb"), "Çam", build_pine(p, np.random.default_rng(5)))
    _write(os.path.join(directory, "Agac.glb"), "Ağaç", build_round_tree(p, np.random.default_rng(6)))
    _write(os.path.join(directory, "Cali.glb"), "Çalı", build_bush(p, np.random.default_rng(8)))
    _write(os.path.join(directory, "Kaya.glb"), "Kaya", build_rock(p, np.random.default_rng(9)))
    _write(os.path.join(directory, "Cicekler.glb"), "Çiçekler", build_flowers(p, np.random.default_rng(10)))
    _write(os.path.join(directory, "Ot.glb"), "Ot", build_grass_tuft(p, np.random.default_rng(12)))
    _write(os.path.join(directory, "Kristal.glb"), "Kristal", build_crystal(p))
    _write(os.path.join(directory, "KristalKumesi.glb"), "Kristal Kümesi", build_crystal_cluster(p, np.random.default_rng(13)))
    _write(os.path.join(directory, "Mantar.glb"), "Mantar", build_mushroom(p, np.random.default_rng(14)))
    stump, arm = build_spinner_parts(p, np.random.default_rng(15))
    write_glb(os.path.join(directory, "DonenKutuk.glb"),
              [Node("Dönen Kütük", children=[Node("Gövde", stump.primitives()), Node("Kol", arm.primitives(), translation=(0.0, 0.75, 0.0))])])
    pole, cloth = build_flag_parts(p, np.random.default_rng(16))
    write_glb(os.path.join(directory, "Bayrak.glb"),
              [Node("Bayrak", children=[Node("Direk", pole.primitives()), Node("Kumaş", cloth.primitives())])])
    _write(os.path.join(directory, "Tabela.glb"), "Tabela", build_sign(p, np.random.default_rng(17)))
    _write(os.path.join(directory, "Bulut.glb"), "Bulut", build_cloud(p, np.random.default_rng(18),
           [(0, 0, 0, 1.6), (1.6, -0.2, 0.3, 1.2), (-1.5, -0.3, -0.2, 1.1), (0.4, 0.6, -0.5, 1.0), (2.8, -0.5, 0.0, 0.8)]))
    _write(os.path.join(directory, "Bulut2.glb"), "Bulut", build_cloud(p, np.random.default_rng(19),
           [(0, 0, 0, 1.2), (1.2, -0.2, 0.2, 0.9), (-1.1, -0.15, 0.1, 0.95), (0.2, 0.45, 0.0, 0.8)]))
    _write(os.path.join(directory, "Golge.glb"), "Gölge", build_shadow(p))
    _write(os.path.join(directory, "Gokyuzu.glb"), "Gökyüzü", build_sky())
