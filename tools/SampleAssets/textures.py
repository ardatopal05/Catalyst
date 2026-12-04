"""Kristal Vadisi'nin resimleri: arazi dokuları (tekrarlanabilir), gökyüzü renk geçişi ve arayüz ikonları."""
import io
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


def png_bytes(image):
    out = io.BytesIO()
    image.save(out, "PNG", optimize=True)
    return out.getvalue()


def save(image, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    image.save(path, "PNG", optimize=True)


# --- Gürültü (kenarları birbirine uyan: texture tekrarlandığında dikiş görünmez) ---

def fractal_noise(size, beta, seed):
    rng = np.random.default_rng(seed)
    white = rng.standard_normal((size, size))
    fx = np.fft.fftfreq(size)[:, None]
    fy = np.fft.fftfreq(size)[None, :]
    f = np.sqrt(fx * fx + fy * fy)
    f[0, 0] = 1.0
    spectrum = np.fft.fft2(white) / f ** beta
    spectrum[0, 0] = 0.0
    noise = np.real(np.fft.ifft2(spectrum))
    noise -= noise.min()
    return noise / max(noise.max(), 1e-9)


def normal_map(height, strength):
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * strength
    n = np.stack([-dx, dy, np.ones_like(height)], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return Image.fromarray(((n * 0.5 + 0.5) * 255).astype(np.uint8), "RGB")


def to_rgb(array):
    return Image.fromarray((np.clip(array, 0, 1) * 255).astype(np.uint8), "RGB")


def grass_textures(size=512):
    blotch = fractal_noise(size, 1.6, 1)
    detail = fractal_noise(size, 0.6, 2)
    blades = fractal_noise(size, 0.15, 3)
    value = 0.86 + 0.1 * (blotch - 0.5) + 0.08 * (detail - 0.5) + 0.06 * (blades - 0.5)
    warm = (blotch - 0.5) * 0.08     # sarımsı / mavimsi lekeler
    rgb = np.stack([value + warm, value + warm * 0.3, value - warm * 0.6], axis=-1)
    height = 0.6 * detail + 0.4 * blades
    return to_rgb(rgb), normal_map(height, 2.5)


def rock_textures(size=512):
    base = fractal_noise(size, 1.4, 4)
    detail = fractal_noise(size, 0.7, 5)
    y = np.linspace(0, 1, size, endpoint=False)[:, None]
    strata = 0.5 + 0.5 * np.sin((y * 6.0 + base * 1.2) * 2.0 * math.pi)     # katmanlar
    cracks = np.abs(fractal_noise(size, 1.1, 6) - 0.5) < 0.012
    value = 0.8 + 0.1 * (base - 0.5) + 0.08 * (strata - 0.5) + 0.07 * (detail - 0.5)
    value = np.where(cracks, value * 0.72, value)
    rgb = np.stack([value * 1.02, value, value * 0.98], axis=-1)
    height = 0.5 * strata + 0.5 * detail - cracks * 0.4
    return to_rgb(rgb), normal_map(height, 3.0)


def dirt_textures(size=256):
    base = fractal_noise(size, 1.2, 7)
    pebbles = fractal_noise(size, 0.2, 8)
    value = 0.84 + 0.12 * (base - 0.5) + 0.1 * (pebbles > 0.72) - 0.05 * (pebbles < 0.25)
    rgb = np.stack([value, value * 0.98, value * 0.95], axis=-1)
    return to_rgb(rgb)


def sky_gradient(height=256):
    stops = [(0.0, "#2f6fd6"), (0.3, "#5aa2ec"), (0.46, "#a9d6f6"), (0.5, "#f3f0e6"), (0.56, "#cfe2f2"),
             (0.75, "#9dbbe3"), (1.0, "#7896cc")]

    def rgb(h):
        h = h.lstrip("#")
        return np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)])
    column = np.zeros((height, 3))
    for i in range(height):
        v = i / (height - 1)
        for (a, ca), (b, cb) in zip(stops, stops[1:]):
            if a <= v <= b:
                t = (v - a) / (b - a)
                t = t * t * (3 - 2 * t)
                column[i] = rgb(ca) * (1 - t) + rgb(cb) * t
                break
    return to_rgb(np.repeat(column[:, None, :], 4, axis=1))


# --- Arayüz: 4 kat büyük çizilip küçültülür (yumuşak kenarlar) ---

SS = 4


def canvas(w, h):
    return Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))


def finish(image, w, h):
    return image.resize((w, h), Image.LANCZOS)


def S(points):
    return [(x * SS, y * SS) for x, y in points]


def outlined_polygon(draw, points, fill, outline, width):
    draw.polygon(S(points), fill=outline)
    # içe doğru küçültülmüş çokgen: merkeze göre
    cx = sum(p[0] for p in points) / len(points)
    cy = sum(p[1] for p in points) / len(points)
    inner = []
    for x, y in points:
        dx, dy = x - cx, y - cy
        d = math.hypot(dx, dy)
        k = max(d - width, 0) / d if d > 0 else 0
        inner.append((cx + dx * k, cy + dy * k))
    draw.polygon(S(inner), fill=fill)


def crystal_icon(size=128):
    img = canvas(size, size)
    d = ImageDraw.Draw(img)
    s = size / 128.0
    top, mid_y, bottom = 8 * s, 52 * s, 122 * s
    left, right, cx = 26 * s, 102 * s, 64 * s
    inner_l, inner_r = 48 * s, 80 * s
    outline = [(cx, top), (right, mid_y - 14 * s), (right, mid_y + 10 * s), (cx, bottom), (left, mid_y + 10 * s), (left, mid_y - 14 * s)]
    d.polygon(S(outline), fill=(13, 52, 74, 255))
    o = 5 * s   # dış çizgi kalınlığı
    t = (cx, top + o * 1.6)
    r1, r2 = (right - o, mid_y - 13 * s), (right - o, mid_y + 9 * s)
    b = (cx, bottom - o * 1.8)
    l1, l2 = (left + o, mid_y + 9 * s), (left + o, mid_y - 13 * s)
    m1, m2 = (inner_l, mid_y - 4 * s), (inner_r, mid_y - 4 * s)
    facets = [
        ([t, m2, m1], (178, 250, 255)),
        ([t, r1, m2], (110, 226, 240)),
        ([t, m1, l2], (140, 238, 248)),
        ([l2, m1, (inner_l, mid_y + 12 * s), l1], (70, 196, 222)),
        ([m1, m2, (inner_r, mid_y + 12 * s), (inner_l, mid_y + 12 * s)], (96, 214, 236)),
        ([m2, r1, r2, (inner_r, mid_y + 12 * s)], (44, 160, 200)),
        ([l1, (inner_l, mid_y + 12 * s), b], (36, 146, 190)),
        ([(inner_l, mid_y + 12 * s), (inner_r, mid_y + 12 * s), b], (58, 178, 214)),
        ([(inner_r, mid_y + 12 * s), r2, b], (26, 118, 168)),
    ]
    for points, color in facets:
        d.polygon(S(points), fill=color + (255,))
    # parıltı
    sx, sy = 44 * s, 34 * s
    for a, length in [(0, 12), (90, 12), (45, 6), (135, 6)]:
        dx, dy = math.cos(math.radians(a)) * length * s, math.sin(math.radians(a)) * length * s
        d.line(S([(sx - dx, sy - dy), (sx + dx, sy + dy)]), fill=(255, 255, 255, 235), width=int(3 * s * SS))
    return finish(img, size, size)


def heart_shape(size, inset):
    s = size / 128.0
    points = []
    for i in range(200):
        t = 2 * math.pi * i / 200
        x = 16 * math.sin(t) ** 3
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        k = (3.55 - inset / 16.0)
        points.append((64 * s + x * k * s, 60 * s - y * k * s))
    return points


def heart_icon(size=128, empty=False):
    img = canvas(size, size)
    d = ImageDraw.Draw(img)
    if empty:
        d.polygon(S(heart_shape(size, 0)), fill=(18, 22, 38, 210))
        d.polygon(S(heart_shape(size, 18)), fill=(70, 78, 102, 200))
    else:
        d.polygon(S(heart_shape(size, 0)), fill=(80, 10, 28, 255))
        d.polygon(S(heart_shape(size, 16)), fill=(255, 77, 94, 255))
        s = size / 128.0
        d.ellipse(S([(36 * s, 30 * s), (56 * s, 48 * s)]), fill=(255, 190, 196, 255))
    return finish(img, size, size)


def star_points(cx, cy, outer, inner, rotation=-90):
    points = []
    for i in range(10):
        r = outer if i % 2 == 0 else inner
        a = math.radians(rotation + i * 36)
        points.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    return points


def star_icon(size=256, empty=False):
    img = canvas(size, size)
    d = ImageDraw.Draw(img)
    s = size / 256.0
    c = (128 * s, 136 * s)
    if empty:
        d.polygon(S(star_points(*c, 118 * s, 52 * s)), fill=(20, 24, 40, 220))
        d.polygon(S(star_points(*c, 98 * s, 43 * s)), fill=(64, 72, 98, 230))
    else:
        d.polygon(S(star_points(*c, 118 * s, 52 * s)), fill=(110, 62, 0, 255))
        d.polygon(S(star_points(*c, 100 * s, 44 * s)), fill=(255, 196, 46, 255))
        d.polygon(S(star_points(c[0] - 6 * s, c[1] - 8 * s, 62 * s, 27 * s)), fill=(255, 230, 130, 255))
    return finish(img, size, size)


def clock_icon(size=128):
    img = canvas(size, size)
    d = ImageDraw.Draw(img)
    s = size / 128.0
    d.rounded_rectangle(S([(52 * s, 4 * s), (76 * s, 22 * s)]), radius=5 * s * SS, fill=(90, 44, 10, 255))
    d.rounded_rectangle(S([(56 * s, 8 * s), (72 * s, 20 * s)]), radius=3 * s * SS, fill=(255, 160, 60, 255))
    d.ellipse(S([(8 * s, 16 * s), (120 * s, 128 * s)]), fill=(90, 44, 10, 255))
    d.ellipse(S([(14 * s, 22 * s), (114 * s, 122 * s)]), fill=(255, 160, 60, 255))
    d.ellipse(S([(24 * s, 32 * s), (104 * s, 112 * s)]), fill=(255, 250, 240, 255))
    for i in range(12):
        a = math.radians(i * 30)
        r0, r1 = (30 if i % 3 == 0 else 33) * s, 37 * s
        d.line(S([(64 * s + math.cos(a) * r0, 72 * s + math.sin(a) * r0), (64 * s + math.cos(a) * r1, 72 * s + math.sin(a) * r1)]),
               fill=(120, 90, 70, 255), width=int(3 * s * SS))
    d.line(S([(64 * s, 72 * s), (64 * s, 46 * s)]), fill=(40, 30, 30, 255), width=int(7 * s * SS))
    d.line(S([(64 * s, 72 * s), (84 * s, 80 * s)]), fill=(40, 30, 30, 255), width=int(6 * s * SS))
    d.ellipse(S([(58 * s, 66 * s), (70 * s, 78 * s)]), fill=(230, 80, 40, 255))
    return finish(img, size, size)


def speaker_icon(size=96):
    img = canvas(size, size)
    d = ImageDraw.Draw(img)
    s = size / 96.0
    d.polygon(S([(14 * s, 36 * s), (30 * s, 36 * s), (52 * s, 16 * s), (52 * s, 80 * s), (30 * s, 60 * s), (14 * s, 60 * s)]), fill=(255, 255, 255, 255))
    for r in (18, 30):
        d.arc(S([(48 * s - r * s, 48 * s - r * s), (48 * s + r * s, 48 * s + r * s)]), -45, 45, fill=(255, 255, 255, 255), width=int(6 * s * SS))
    return finish(img, size, size)


def music_icon(size=96):
    img = canvas(size, size)
    d = ImageDraw.Draw(img)
    s = size / 96.0
    d.ellipse(S([(14 * s, 62 * s), (40 * s, 84 * s)]), fill=(255, 255, 255, 255))
    d.ellipse(S([(52 * s, 54 * s), (78 * s, 76 * s)]), fill=(255, 255, 255, 255))
    d.rectangle(S([(34 * s, 18 * s), (40 * s, 74 * s)]), fill=(255, 255, 255, 255))
    d.rectangle(S([(72 * s, 10 * s), (78 * s, 66 * s)]), fill=(255, 255, 255, 255))
    d.polygon(S([(34 * s, 18 * s), (78 * s, 8 * s), (78 * s, 22 * s), (34 * s, 32 * s)]), fill=(255, 255, 255, 255))
    return finish(img, size, size)


def rays(size=512, count=14):
    img = Image.new("L", (size * 2, size * 2), 0)
    d = ImageDraw.Draw(img)
    c = size
    for i in range(count):
        a0 = math.radians(i * 360 / count)
        a1 = math.radians(i * 360 / count + 360 / count * 0.45)
        d.polygon([(c, c), (c + math.cos(a0) * size * 1.5, c + math.sin(a0) * size * 1.5),
                   (c + math.cos(a1) * size * 1.5, c + math.sin(a1) * size * 1.5)], fill=255)
    img = img.resize((size, size), Image.LANCZOS)
    y, x = np.mgrid[0:size, 0:size]
    r = np.hypot(x - size / 2, y - size / 2) / (size / 2)
    falloff = np.clip(1.0 - r, 0, 1) ** 1.3
    alpha = (np.asarray(img, dtype=np.float64) / 255.0) * falloff
    rgba = np.zeros((size, size, 4), dtype=np.uint8)
    rgba[..., :3] = 255
    rgba[..., 3] = (alpha * 255).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA")


def glow(size=256):
    y, x = np.mgrid[0:size, 0:size]
    r = np.hypot(x - size / 2 + 0.5, y - size / 2 + 0.5) / (size / 2)
    alpha = np.clip(1.0 - r, 0, 1) ** 2.2
    rgba = np.zeros((size, size, 4), dtype=np.uint8)
    rgba[..., :3] = 255
    rgba[..., 3] = (alpha * 255).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA")


def soft_shadow(width, height, radius, blur):
    """Yuvarlak köşeli dikdörtgenin bulanık gölgesi; kenarlarda blur kadar boşluk."""
    img = Image.new("L", (width, height), 0)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([(blur, blur), (width - blur, height - blur)], radius=radius, fill=255)
    img = img.filter(ImageFilter.GaussianBlur(blur / 2.2))
    rgba = np.zeros((height, width, 4), dtype=np.uint8)
    rgba[..., 3] = np.asarray(img)
    return Image.fromarray(rgba, "RGBA")


def side_gradient(width=512, height=4):
    x = np.linspace(0, 1, width)
    alpha = np.clip(1.0 - x, 0, 1) ** 1.6
    rgba = np.zeros((height, width, 4), dtype=np.uint8)
    rgba[..., 3] = (alpha * 255).astype(np.uint8)[None, :]
    return Image.fromarray(rgba, "RGBA")


def vignette(size=512):
    y, x = np.mgrid[0:size, 0:size]
    r = np.hypot((x - size / 2) / (size / 2), (y - size / 2) / (size / 2))
    alpha = np.clip((r - 0.35) / 0.95, 0, 1) ** 1.5
    rgba = np.zeros((size, size, 4), dtype=np.uint8)
    rgba[..., 3] = (alpha * 255).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA")


def generate(textures_dir, ui_dir):
    grass, grass_n = grass_textures()
    rock, rock_n = rock_textures()
    save(grass, os.path.join(textures_dir, "Cimen.png"))
    save(grass_n, os.path.join(textures_dir, "Cimen_normal.png"))
    save(rock, os.path.join(textures_dir, "Kaya.png"))
    save(rock_n, os.path.join(textures_dir, "Kaya_normal.png"))
    save(dirt_textures(), os.path.join(textures_dir, "Toprak.png"))
    save(crystal_icon(128), os.path.join(ui_dir, "Kristal.png"))
    save(crystal_icon(256), os.path.join(ui_dir, "KristalBuyuk.png"))
    save(heart_icon(128), os.path.join(ui_dir, "Kalp.png"))
    save(heart_icon(128, empty=True), os.path.join(ui_dir, "KalpBos.png"))
    save(star_icon(256), os.path.join(ui_dir, "Yildiz.png"))
    save(star_icon(256, empty=True), os.path.join(ui_dir, "YildizBos.png"))
    save(clock_icon(128), os.path.join(ui_dir, "Saat.png"))
    save(speaker_icon(96), os.path.join(ui_dir, "Ses.png"))
    save(music_icon(96), os.path.join(ui_dir, "Muzik.png"))
    save(rays(512), os.path.join(ui_dir, "Isinlar.png"))
    save(glow(256), os.path.join(ui_dir, "Parilti.png"))
    save(soft_shadow(320, 128, 40, 24), os.path.join(ui_dir, "GolgeSerit.png"))
    save(soft_shadow(384, 384, 56, 40), os.path.join(ui_dir, "GolgeKart.png"))
    save(side_gradient(), os.path.join(ui_dir, "Gecis.png"))
    save(vignette(), os.path.join(ui_dir, "Vinyet.png"))
