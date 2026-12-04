"""Düşük poligonlu mesh kurucusu: düz normalli üçgenler, malzemeye göre parçalar, kutu izdüşümüyle UV."""
import math

import numpy as np

from glb import Primitive


def normalize(v):
    length = np.linalg.norm(v)
    return v / length if length > 1e-12 else v


class Builder:
    """Üçgenleri materyallerine göre toplar. Üçgenler dışarıdan bakınca saat yönünün tersine (CCW) verilir."""

    def __init__(self, uv_scale=2.0):
        self.parts = {}
        self.order = []
        self.uv_scale = uv_scale

    def _part(self, material):
        key = id(material)
        if key not in self.parts:
            self.parts[key] = (material, [], [], [])
            self.order.append(key)
        return self.parts[key]

    def tri(self, material, a, b, c, uvs=None):
        a, b, c = (np.asarray(p, dtype=np.float64) for p in (a, b, c))
        n = normalize(np.cross(b - a, c - a))
        if not np.any(n):
            return
        _, positions, normals, coords = self._part(material)
        positions.extend([a, b, c])
        normals.extend([n, n, n])
        if uvs is None:
            uvs = [self.box_uv(p, n) for p in (a, b, c)]
        coords.extend(uvs)

    def quad(self, material, a, b, c, d):
        self.tri(material, a, b, c)
        self.tri(material, a, c, d)

    def box_uv(self, p, n):
        ax = np.abs(n)
        s = self.uv_scale
        if ax[1] >= ax[0] and ax[1] >= ax[2]:
            return (p[0] / s, p[2] / s)
        if ax[0] >= ax[2]:
            return (p[2] / s, -p[1] / s)
        return (p[0] / s, -p[1] / s)

    def add(self, material, vertices, faces, transform=None):
        v = np.asarray(vertices, dtype=np.float64)
        if transform is not None:
            v = transform(v)
        for f in faces:
            for i in range(1, len(f) - 1):
                self.tri(material, v[f[0]], v[f[i]], v[f[i + 1]])

    def primitives(self):
        result = []
        for key in self.order:
            material, positions, normals, coords = self.parts[key]
            count = len(positions)
            result.append(Primitive(np.array(positions), np.array(normals), np.array(coords), np.arange(count), material))
        return result


# --- Dönüşümler (köşe dizileri üzerinde) ---

def rot_y(angle):
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_x(angle):
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_z(angle):
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def transform(scale=(1, 1, 1), rotation=None, translation=(0, 0, 0)):
    scale = np.asarray(scale, dtype=np.float64)
    translation = np.asarray(translation, dtype=np.float64)

    def apply(v):
        out = v * scale
        if rotation is not None:
            out = out @ rotation.T
        return out + translation
    return apply


# --- Şekiller: (köşeler, yüzler); yüzler CCW, dışa bakan ---

def ring(n, radius, y, phase=0.0, jitter=0.0, rng=None):
    points = []
    for i in range(n):
        a = phase + 2.0 * math.pi * i / n
        r = radius * (1.0 + (rng.uniform(-jitter, jitter) if rng is not None and jitter else 0.0))
        points.append((math.cos(a) * r, y, math.sin(a) * r))
    return points


def loft(rings, cap_bottom=True, cap_top=True):
    """Aynı köşe sayılı halkaları (alttan üste) birleştirir. Halkalar XZ'de saat yönünün tersine (yukarıdan bakınca) dizili."""
    n = len(rings[0])
    vertices = [p for r in rings for p in r]
    faces = []
    for k in range(len(rings) - 1):
        for i in range(n):
            j = (i + 1) % n
            a, b = k * n + i, k * n + j
            c, d = (k + 1) * n + j, (k + 1) * n + i
            faces.append((a, d, c, b))
    if cap_bottom:
        faces.append(tuple(range(n)))
    if cap_top:
        top = (len(rings) - 1) * n
        faces.append(tuple(top + i for i in reversed(range(n))))
    return vertices, faces


def _fix_winding(vertices, faces):
    """Yüzleri, mesh'in merkezinden dışa bakacak şekilde çevirir (kapalı ve yıldız biçimli şekillerde doğru)."""
    v = np.asarray(vertices, dtype=np.float64)
    center = v.mean(axis=0)
    fixed = []
    for f in faces:
        a, b, c = v[f[0]], v[f[1]], v[f[2]]
        n = np.cross(b - a, c - a)
        mid = v[list(f)].mean(axis=0)
        fixed.append(tuple(f) if np.dot(n, mid - center) >= 0 else tuple(reversed(f)))
    return fixed


def prism(n, r0, r1, y0, y1, phase=0.0, jitter=0.0, rng=None, caps=True):
    rings = [ring(n, r0, y0, phase, jitter, rng), ring(n, r1, y1, phase, jitter, rng)]
    v, f = loft(rings, caps, caps)
    return v, _fix_winding(v, f)


def cone(n, radius, y0, y1, phase=0.0, jitter=0.0, rng=None):
    base = ring(n, radius, y0, phase, jitter, rng)
    vertices = base + [(0.0, y1, 0.0)]
    faces = [(i, n, (i + 1) % n) for i in range(n)]
    faces.append(tuple(range(n)))
    return vertices, _fix_winding(vertices, faces)


def bipyramid(n, radius, top, bottom, band=0.0, phase=0.0):
    rings = []
    if band > 0:
        rings = [ring(n, radius, -band, phase), ring(n, radius, band, phase)]
    else:
        rings = [ring(n, radius, 0.0, phase)]
    vertices = [p for r in rings for p in r]
    faces = []
    if band > 0:
        for i in range(n):
            j = (i + 1) % n
            faces.append((i, j, n + j, n + i))
    upper = len(rings) - 1
    t = len(vertices)
    vertices.append((0.0, top, 0.0))
    b = len(vertices)
    vertices.append((0.0, -bottom, 0.0))
    for i in range(n):
        j = (i + 1) % n
        faces.append((upper * n + i, upper * n + j, t))
        faces.append((i, b, j))
    return vertices, _fix_winding(vertices, faces)


def icosphere(subdivisions=1, radius=1.0, noise=0.0, rng=None):
    t = (1.0 + math.sqrt(5.0)) / 2.0
    vertices = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t),
                (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    vertices = [tuple(normalize(np.array(v, dtype=np.float64))) for v in vertices]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6),
             (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10),
             (8, 6, 7), (9, 8, 1)]
    for _ in range(subdivisions):
        cache = {}

        def middle(i, j):
            key = (min(i, j), max(i, j))
            if key not in cache:
                m = normalize((np.array(vertices[i]) + np.array(vertices[j])) / 2.0)
                vertices.append(tuple(m))
                cache[key] = len(vertices) - 1
            return cache[key]
        new_faces = []
        for a, b, c in faces:
            ab, bc, ca = middle(a, b), middle(b, c), middle(c, a)
            new_faces += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        faces = new_faces
    out = []
    for v in vertices:
        r = radius * (1.0 + (rng.uniform(-noise, noise) if rng is not None and noise else 0.0))
        out.append(tuple(np.array(v) * r))
    return out, _fix_winding(out, faces)


def box(size, center=(0, 0, 0)):
    sx, sy, sz = (s / 2.0 for s in size)
    cx, cy, cz = center
    v = [(cx + x * sx, cy + y * sy, cz + z * sz) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
    faces = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return v, _fix_winding(v, faces)


def disc(n, radius, y=0.0, phase=0.0):
    """Yukarı bakan düz daire."""
    vertices = [(0.0, y, 0.0)] + ring(n, radius, y, phase)
    faces = [(0, i % n + 1, (i + 1) % n + 1)[::-1] for i in range(n)]
    return vertices, faces
