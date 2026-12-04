"""Küçük bir glTF 2.0 ikili (.glb) yazıcısı: örnek oyunun düşük poligonlu modelleri için.

Her mesh bir ya da birkaç parçadan (primitive) oluşur; her parçanın kendi materyali vardır. Normaller düz (her üçgenin
köşeleri ayrı) verilir: düşük poligonlu görünüm. Renkler sRGB verilir, dosyaya glTF'in istediği linear değerle yazılır.
"""
import json
import struct

import numpy as np


def srgb_to_linear(c):
    c = np.asarray(c, dtype=np.float64)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def hex_color(text, alpha=1.0):
    text = text.lstrip("#")
    return (int(text[0:2], 16) / 255.0, int(text[2:4], 16) / 255.0, int(text[4:6], 16) / 255.0, alpha)


class Material:
    def __init__(self, name, color, roughness=0.85, metallic=0.0, emissive=(0.0, 0.0, 0.0), double_sided=False,
                 base_texture=None, emissive_texture=None):
        self.name = name
        self.color = hex_color(color) if isinstance(color, str) else tuple(color)
        self.roughness = roughness
        self.metallic = metallic
        self.emissive = hex_color(emissive)[:3] if isinstance(emissive, str) else tuple(emissive)
        self.double_sided = double_sided
        self.base_texture = base_texture          # PNG baytları (gömülür)
        self.emissive_texture = emissive_texture


class Primitive:
    """Bir parça: konumlar (N,3), normaller (N,3), UV'ler (N,2), indeksler (M,) ve materyal."""

    def __init__(self, positions, normals, uvs, indices, material):
        self.positions = np.asarray(positions, dtype=np.float32).reshape(-1, 3)
        self.normals = np.asarray(normals, dtype=np.float32).reshape(-1, 3)
        self.uvs = np.asarray(uvs, dtype=np.float32).reshape(-1, 2)
        self.indices = np.asarray(indices, dtype=np.uint32).reshape(-1)
        self.material = material


class Node:
    def __init__(self, name, primitives=None, translation=None, rotation=None, scale=None, children=None):
        self.name = name
        self.primitives = primitives or []
        self.translation = translation
        self.rotation = rotation        # quaternion (x, y, z, w)
        self.scale = scale
        self.children = children or []


def write_glb(path, roots, generator="Catalyst SampleAssets"):
    materials = []
    material_index = {}
    images = []
    buffer = bytearray()
    buffer_views = []
    accessors = []
    meshes = []
    nodes = []

    def align():
        while len(buffer) % 4:
            buffer.append(0)

    def add_view(data, target=None):
        align()
        offset = len(buffer)
        buffer.extend(data)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target:
            view["target"] = target
        buffer_views.append(view)
        return len(buffer_views) - 1

    def add_accessor(array, kind, component, target, minmax=False):
        view = add_view(array.tobytes(), target)
        accessor = {"bufferView": view, "componentType": component, "count": int(array.shape[0]), "type": kind}
        if minmax:
            accessor["min"] = [float(v) for v in array.min(axis=0)]
            accessor["max"] = [float(v) for v in array.max(axis=0)]
        accessors.append(accessor)
        return len(accessors) - 1

    def add_image(png):
        view = add_view(png)
        images.append({"bufferView": view, "mimeType": "image/png"})
        return len(images) - 1

    textures = []

    def material_of(m):
        if id(m) in material_index:
            return material_index[id(m)]
        linear = srgb_to_linear(m.color[:3])
        entry = {
            "name": m.name,
            "pbrMetallicRoughness": {
                "baseColorFactor": [float(linear[0]), float(linear[1]), float(linear[2]), float(m.color[3])],
                "metallicFactor": float(m.metallic),
                "roughnessFactor": float(m.roughness),
            },
        }
        emissive = srgb_to_linear(m.emissive)
        if any(v > 0 for v in emissive):
            entry["emissiveFactor"] = [float(v) for v in emissive]
        if m.double_sided:
            entry["doubleSided"] = True
        if m.base_texture is not None:
            textures.append({"source": add_image(m.base_texture)})
            entry["pbrMetallicRoughness"]["baseColorTexture"] = {"index": len(textures) - 1}
        if m.emissive_texture is not None:
            textures.append({"source": add_image(m.emissive_texture)})
            entry["emissiveTexture"] = {"index": len(textures) - 1}
            if "emissiveFactor" not in entry:
                entry["emissiveFactor"] = [1.0, 1.0, 1.0]
        materials.append(entry)
        material_index[id(m)] = len(materials) - 1
        return material_index[id(m)]

    def add_node(node):
        entry = {"name": node.name}
        if node.primitives:
            prims = []
            for p in node.primitives:
                prims.append({
                    "attributes": {
                        "POSITION": add_accessor(p.positions, "VEC3", 5126, 34962, minmax=True),
                        "NORMAL": add_accessor(p.normals, "VEC3", 5126, 34962),
                        "TEXCOORD_0": add_accessor(p.uvs, "VEC2", 5126, 34962),
                    },
                    "indices": add_accessor(p.indices.reshape(-1, 1), "SCALAR", 5125, 34963),
                    "material": material_of(p.material),
                })
            meshes.append({"name": node.name, "primitives": prims})
            entry["mesh"] = len(meshes) - 1
        if node.translation is not None:
            entry["translation"] = [float(v) for v in node.translation]
        if node.rotation is not None:
            entry["rotation"] = [float(v) for v in node.rotation]
        if node.scale is not None:
            entry["scale"] = [float(v) for v in node.scale]
        nodes.append(entry)
        index = len(nodes) - 1
        if node.children:
            entry["children"] = [add_node(child) for child in node.children]
        return index

    root_indices = [add_node(root) for root in roots]
    align()
    document = {
        "asset": {"version": "2.0", "generator": generator},
        "scene": 0,
        "scenes": [{"nodes": root_indices}],
        "nodes": nodes,
        "meshes": meshes,
        "materials": materials,
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(buffer)}],
    }
    if images:
        document["images"] = images
        document["textures"] = textures
        document["samplers"] = [{}]
        for t in textures:
            t["sampler"] = 0
    text = json.dumps(document, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    while len(text) % 4:
        text += b" "
    total = 12 + 8 + len(text) + 8 + len(buffer)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(text), 0x4E4F534A))
        f.write(text)
        f.write(struct.pack("<II", len(buffer), 0x004E4942))
        f.write(bytes(buffer))
