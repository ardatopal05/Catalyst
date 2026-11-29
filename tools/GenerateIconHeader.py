"""Bir ikon fontundan (TTF) C++ ikon başlığı üretir: her glifin adı -> UTF-8 kodu.

Kullanım (depo kökünden):
    python -I tools/GenerateIconHeader.py editor/resources/fonts/FontAwesome6-Solid.ttf editor/src/UI/IconsFontAwesome6.h

Fontun "cmap" (kod noktası -> glif) ve "post" (glif -> ad) tablolarını okur; dış kütüphane gerektirmez.
Font güncellenince yeniden çalıştırılır. Üretilen başlık: ICON_FA_CAMERA gibi UTF-8 dizgileri,
ICON_MIN_FA / ICON_MAX_FA (ImGui'ye fontu eklerken glif aralığı).
"""
import pathlib
import struct
import sys

# 'post' tablosu biçim 2'deki ilk 258 glif adı (Macintosh standart sırası).
MAC_GLYPH_NAMES = """.notdef .null nonmarkingreturn space exclam quotedbl numbersign dollar percent ampersand quotesingle
parenleft parenright asterisk plus comma hyphen period slash zero one two three four five six seven eight nine colon
semicolon less equal greater question at A B C D E F G H I J K L M N O P Q R S T U V W X Y Z bracketleft backslash
bracketright asciicircum underscore grave a b c d e f g h i j k l m n o p q r s t u v w x y z braceleft bar braceright
asciitilde Adieresis Aring Ccedilla Eacute Ntilde Odieresis Udieresis aacute agrave acircumflex adieresis atilde aring
ccedilla eacute egrave ecircumflex edieresis iacute igrave icircumflex idieresis ntilde oacute ograve ocircumflex
odieresis otilde uacute ugrave ucircumflex udieresis dagger degree cent sterling section bullet paragraph germandbls
registered copyright trademark acute dieresis notequal AE Oslash infinity plusminus lessequal greaterequal yen mu
partialdiff summation product pi integral ordfeminine ordmasculine Omega ae oslash questiondown exclamdown logicalnot
radical florin approxequal Delta guillemotleft guillemotright ellipsis nonbreakingspace Agrave Atilde Otilde OE oe
endash emdash quotedblleft quotedblright quoteleft quoteright divide lozenge ydieresis Ydieresis fraction currency
guilsinglleft guilsinglright fi fl daggerdbl periodcentered quotesinglbase quotedblbase perthousand Acircumflex
Ecircumflex Aacute Edieresis Egrave Iacute Icircumflex Idieresis Igrave Oacute Ocircumflex apple Ograve Uacute
Ucircumflex Ugrave dotlessi circumflex tilde macron breve dotaccent ring cedilla hungarumlaut ogonek caron Lslash
lslash Scaron scaron Zcaron zcaron brokenbar Eth eth Yacute yacute Thorn thorn minus multiply onesuperior twosuperior
threesuperior onehalf onequarter threequarters franc Gbreve gbreve Idotaccent Scedilla scedilla Cacute cacute Ccaron
ccaron dcroat""".split()


def read_tables(data):
    count = struct.unpack_from(">H", data, 4)[0]
    tables = {}
    for i in range(count):
        tag, _, offset, length = struct.unpack_from(">4sIII", data, 12 + i * 16)
        tables[tag.decode("latin-1")] = (offset, length)
    return tables


def read_cmap(data, offset):
    _, count = struct.unpack_from(">HH", data, offset)
    best = None
    for i in range(count):
        platform, encoding, sub = struct.unpack_from(">HHI", data, offset + 4 + i * 8)
        fmt = struct.unpack_from(">H", data, offset + sub)[0]
        if platform in (0, 3) and fmt in (4, 12) and (best is None or fmt > best[1]):
            best = (offset + sub, fmt)
    if best is None:
        raise SystemExit("cmap: desteklenen alt tablo (biçim 4/12) yok")
    base, fmt = best
    glyph_to_code = {}
    if fmt == 12:
        groups = struct.unpack_from(">I", data, base + 12)[0]
        for g in range(groups):
            start, end, glyph = struct.unpack_from(">III", data, base + 16 + g * 12)
            for code in range(start, end + 1):
                glyph_to_code.setdefault(glyph + code - start, []).append(code)
    else:
        segments = struct.unpack_from(">H", data, base + 6)[0] // 2
        ends = base + 14
        starts = ends + segments * 2 + 2
        deltas = starts + segments * 2
        range_offsets = deltas + segments * 2
        for s in range(segments):
            end = struct.unpack_from(">H", data, ends + s * 2)[0]
            start = struct.unpack_from(">H", data, starts + s * 2)[0]
            delta = struct.unpack_from(">h", data, deltas + s * 2)[0]
            range_offset = struct.unpack_from(">H", data, range_offsets + s * 2)[0]
            for code in range(start, end + 1):
                if code == 0xFFFF:
                    continue
                if range_offset == 0:
                    glyph = (code + delta) & 0xFFFF
                else:
                    address = range_offsets + s * 2 + range_offset + (code - start) * 2
                    glyph = struct.unpack_from(">H", data, address)[0]
                    if glyph:
                        glyph = (glyph + delta) & 0xFFFF
                if glyph:
                    glyph_to_code.setdefault(glyph, []).append(code)
    return glyph_to_code


def read_post_names(data, offset):
    version = struct.unpack_from(">I", data, offset)[0]
    if version != 0x00020000:
        raise SystemExit("post: glif adları yok (biçim 2 değil)")
    count = struct.unpack_from(">H", data, offset + 32)[0]
    indices = struct.unpack_from(">%dH" % count, data, offset + 34)
    cursor = offset + 34 + count * 2
    extra = []
    while len(extra) < max((i - 258 for i in indices), default=-1) + 1:
        length = data[cursor]
        extra.append(data[cursor + 1:cursor + 1 + length].decode("latin-1"))
        cursor += 1 + length
    return [MAC_GLYPH_NAMES[i] if i < 258 else extra[i - 258] for i in indices]


def main():
    source, output = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    data = source.read_bytes()
    tables = read_tables(data)
    glyph_to_code = read_cmap(data, tables["cmap"][0])
    names = read_post_names(data, tables["post"][0])

    icons = {}
    for glyph, codes in glyph_to_code.items():
        # Bir glif birden çok koda bağlı olabilir (ör. "plus": U+002B ve U+F067): özel kullanım alanındaki (ikon) kod seçilir.
        private = [code for code in codes if code >= 0xE000]
        if not private or glyph >= len(names):
            continue
        code = min(private)
        name = names[glyph].upper().replace("-", "_")
        if not name or name.startswith("UNI") or not name.replace("_", "").isalnum():
            continue
        icons.setdefault(name, code)
    if not icons:
        raise SystemExit("ikon bulunamadı")

    lines = [
        "#pragma once",
        "// Bu dosya tools/GenerateIconHeader.py tarafından %s'den üretildi; elle düzenlemeyin." % source.name,
        "// Kullanım: ImGui::Text(ICON_FA_CAMERA \" Kamera\"); font, editör açılırken ICON_MIN_FA..ICON_MAX_FA aralığıyla yüklenir.",
        "",
        "#define ICON_MIN_FA 0x%04X" % min(icons.values()),
        "#define ICON_MAX_FA 0x%04X" % max(icons.values()),
    ]
    for name in sorted(icons):
        utf8 = "".join("\\x%02x" % b for b in chr(icons[name]).encode("utf-8"))
        lines.append('#define ICON_FA_%s "%s"\t// U+%04X' % (name, utf8, icons[name]))
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("%d ikon -> %s" % (len(icons), output))


if __name__ == "__main__":
    main()
