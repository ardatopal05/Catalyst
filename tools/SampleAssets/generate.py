"""Kristal Vadisi örnek oyununun üretilen asset'leri: modeller, dokular, arayüz resimleri, sesler ve müzik.

    python tools/SampleAssets/generate.py <projenin Assets klasörü>

Hepsi koddan üretilir (rastgelelik sabit tohumlu: her çalıştırmada aynı dosyalar). Sahne, prefab'lar, materyaller ve
ayarlar editörde kurulur (geliştirme: editörün `--self-test=sample-build` modu).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import audio      # noqa: E402
import models     # noqa: E402
import textures   # noqa: E402


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 1
    assets = os.path.abspath(sys.argv[1])
    models.generate(os.path.join(assets, "Models"))
    textures.generate(os.path.join(assets, "Textures"), os.path.join(assets, "UI"))
    audio.generate(os.path.join(assets, "Sounds"), os.path.join(assets, "Music"))
    print("Asset'ler üretildi:", assets)
    return 0


if __name__ == "__main__":
    sys.exit(main())
