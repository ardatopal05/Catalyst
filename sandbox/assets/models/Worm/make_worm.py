"""Worm.gltf'i üretir: kemik zincirli (skin) ve animasyonlu küçük bir test modeli (testler, editör self-test'i, örnekler).

    python make_worm.py            -> aynı klasöre Worm.gltf

Model: +Y boyunca 2 birim boyunda, 12 kenarlı bir tüp; Armature/Bone0..Bone3 zinciri (her biri 0.5 yukarıda). Her köşe
en yakın iki kemiğe ağırlıklı (doğrusal geçiş). Animasyonlar:
    Wave   (2 sn, LINEAR döndürme, Z ekseni): kemikler faz farkıyla sağa sola sallanır
    Bend   (1 sn, LINEAR döndürme, X ekseni): öne eğilip geri gelir
    Bounce (1 sn, CUBICSPLINE öteleme): Bone0 0.3 yukarı zıplayıp iner
Buffer dosyaya gömülüdür (data URI); dış dosya yok.
"""
import base64
import json
import math
import pathlib
import struct

HEIGHT = 2.0
RADIUS = 0.15
SIDES = 12
RINGS = 21              # 0.1 aralıkla
BONES = 4
BONE_LENGTH = HEIGHT / BONES


def quat_axis(axis, degrees):
    half = math.radians(degrees) * 0.5
    s = math.sin(half)
    return [axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half)]


class Buffer:
    def __init__(self):
        self.data = bytearray()
        self.views = []
        self.accessors = []

    def add(self, fmt, values, component, kind, count, minmax=False, target=None):
        while len(self.data) % 4:
            self.data.append(0)
        offset = len(self.data)
        self.data += struct.pack("<" + fmt * len(values), *values)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(self.data) - offset}
        if target:
            view["target"] = target
        self.views.append(view)
        accessor = {"bufferView": len(self.views) - 1, "componentType": component, "count": count, "type": kind}
        if minmax:
            size = len(values) // count
            accessor["min"] = [min(values[i::size]) for i in range(size)]
            accessor["max"] = [max(values[i::size]) for i in range(size)]
        self.accessors.append(accessor)
        return len(self.accessors) - 1


def main():
    positions, normals, joints, weights, indices = [], [], [], [], []
    for ring in range(RINGS):
        y = HEIGHT * ring / (RINGS - 1)
        bone = min(y / BONE_LENGTH, BONES - 1)
        lower = min(int(bone), BONES - 1)
        upper = min(lower + 1, BONES - 1)
        t = bone - lower if upper != lower else 0.0
        for side in range(SIDES):
            angle = 2.0 * math.pi * side / SIDES
            x, z = math.cos(angle), math.sin(angle)
            positions += [x * RADIUS, y, z * RADIUS]
            normals += [x, 0.0, z]
            joints += [lower, upper, 0, 0]
            weights += [1.0 - t, t, 0.0, 0.0]
    for ring in range(RINGS - 1):
        for side in range(SIDES):
            a = ring * SIDES + side
            b = ring * SIDES + (side + 1) % SIDES
            c = a + SIDES
            d = b + SIDES
            indices += [a, c, b, b, c, d]   # dışarıdan bakınca saat yönünün tersi
    vertex_count = RINGS * SIDES

    buffer = Buffer()
    position = buffer.add("f", positions, 5126, "VEC3", vertex_count, minmax=True, target=34962)
    normal = buffer.add("f", normals, 5126, "VEC3", vertex_count, target=34962)
    joint = buffer.add("B", joints, 5121, "VEC4", vertex_count, target=34962)
    weight = buffer.add("f", weights, 5126, "VEC4", vertex_count, target=34962)
    index = buffer.add("H", indices, 5123, "SCALAR", len(indices), target=34963)

    # Ters bağlama matrisleri: kemiklerin bağlama anındaki dünya konumu (0, i*0.5, 0) -> öteleme (0, -i*0.5, 0), sütun öncelikli
    inverse_bind = []
    for i in range(BONES):
        inverse_bind += [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -i * BONE_LENGTH, 0, 1]
    ibm = buffer.add("f", inverse_bind, 5126, "MAT4", BONES)

    animations = []

    def sampler(times, values, kind, interpolation="LINEAR"):
        input_accessor = buffer.add("f", times, 5126, "SCALAR", len(times), minmax=True)
        output_accessor = buffer.add("f", values, 5126, kind, len(values) // (4 if kind == "VEC4" else 3))
        return {"input": input_accessor, "output": output_accessor, "interpolation": interpolation}

    # Wave: Bone1..3, Z ekseninde +-20 derece, faz farkıyla
    times = [i * 0.25 for i in range(9)]
    samplers, channels = [], []
    for bone in range(1, BONES):
        values = []
        for t in times:
            values += quat_axis((0, 0, 1), 20.0 * math.sin(2.0 * math.pi * (t / 2.0) - bone * 0.8))
        samplers.append(sampler(times, values, "VEC4"))
        channels.append({"sampler": len(samplers) - 1, "target": {"node": 1 + bone, "path": "rotation"}})
    animations.append({"name": "Wave", "samplers": samplers, "channels": channels})

    # Bend: Bone1..3, X ekseninde 0 -> 30 -> 0 derece
    times = [0.0, 0.5, 1.0]
    samplers, channels = [], []
    for bone in range(1, BONES):
        values = quat_axis((1, 0, 0), 0) + quat_axis((1, 0, 0), 30) + quat_axis((1, 0, 0), 0)
        samplers.append(sampler(times, values, "VEC4"))
        channels.append({"sampler": len(samplers) - 1, "target": {"node": 1 + bone, "path": "rotation"}})
    animations.append({"name": "Bend", "samplers": samplers, "channels": channels})

    # Bounce: Bone0 öteleme, CUBICSPLINE (her anahtar: giriş teğeti, değer, çıkış teğeti), teğetler 0
    times = [0.0, 0.5, 1.0]
    values = []
    for height in (0.0, 0.3, 0.0):
        values += [0, 0, 0] + [0, height, 0] + [0, 0, 0]
    animations.append({"name": "Bounce", "samplers": [sampler(times, values, "VEC3", "CUBICSPLINE")],
                       "channels": [{"sampler": 0, "target": {"node": 1, "path": "translation"}}]})

    nodes = [{"name": "Armature", "children": [1]}]
    for i in range(BONES):
        node = {"name": f"Bone{i}", "translation": [0, 0 if i == 0 else BONE_LENGTH, 0]}
        if i + 1 < BONES:
            node["children"] = [2 + i]
        nodes.append(node)
    nodes.append({"name": "Body", "mesh": 0, "skin": 0})

    gltf = {
        "asset": {"version": "2.0", "generator": "Catalyst make_worm.py"},
        "scene": 0,
        "scenes": [{"name": "Worm", "nodes": [0, len(nodes) - 1]}],
        "nodes": nodes,
        "skins": [{"name": "Rig", "joints": [1 + i for i in range(BONES)], "inverseBindMatrices": ibm, "skeleton": 1}],
        "meshes": [{"name": "WormBody", "primitives": [{"attributes": {"POSITION": position, "NORMAL": normal, "JOINTS_0": joint,
                                                                       "WEIGHTS_0": weight}, "indices": index, "material": 0}]}],
        "materials": [{"name": "WormSkin", "pbrMetallicRoughness": {"baseColorFactor": [0.35, 0.75, 0.3, 1.0], "metallicFactor": 0.0,
                                                                     "roughnessFactor": 0.6}}],
        "animations": animations,
        "accessors": buffer.accessors,
        "bufferViews": buffer.views,
        "buffers": [{"byteLength": len(buffer.data),
                     "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(buffer.data)).decode("ascii")}],
    }
    out = pathlib.Path(__file__).with_name("Worm.gltf")
    out.write_text(json.dumps(gltf, separators=(",", ":")), encoding="utf-8")
    print(f"{out} ({out.stat().st_size} bayt, {vertex_count} köşe, {len(indices) // 3} üçgen)")


if __name__ == "__main__":
    main()
