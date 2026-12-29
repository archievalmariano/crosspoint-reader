"""Check the exact bitmap glyphs in the regular-only CrossPoint v4 subset."""
import struct
import unicodedata

HEADER = struct.Struct("<8sHHB19s")
STYLE = struct.Struct("<B3xIIBhhHHBBBI4x")
INTERVAL = struct.Struct("<III")
GLYPH = struct.Struct("<BBHhhH2xI")


def check_font(data, needed, width_limit, height_limit):
    """Reject malformed tables and missing, empty or unusable required glyphs."""
    if len(data) < HEADER.size + STYLE.size:
        raise ValueError("truncated cpfont header")
    if HEADER.unpack_from(data) != (b"CPFONT\0\0", 4, 1, 1, bytes(19)):
        raise ValueError("expected cpfont v4, two-bit, one regular style")
    (style, intervals, glyphs, line_height, asc, desc, left, right, left_classes,
     right_classes, ligatures, offset) = STYLE.unpack_from(data, HEADER.size)
    if (style or any((left, right, left_classes, right_classes, ligatures))
            or offset != HEADER.size + STYLE.size or not 0 < intervals <= 4096
            or not 0 < glyphs <= 65536 or not 0 < asc <= line_height
            or not -line_height <= desc <= 0):
        raise ValueError("invalid regular-only cpfont style")
    glyph_start = offset + intervals * INTERVAL.size
    bitmap_start = glyph_start + glyphs * GLYPH.size
    if bitmap_start > len(data):
        raise ValueError("truncated cpfont tables")
    codepoints = []
    previous_last = -1
    for i in range(intervals):
        first, last, slot = INTERVAL.unpack_from(data, offset + i * INTERVAL.size)
        if (not previous_last < first <= last <= 0x10FFFF or first <= 0xDFFF and last >= 0xD800
                or slot != len(codepoints) or len(codepoints) + last - first + 1 > glyphs):
            raise ValueError("invalid cpfont interval")
        codepoints.extend(range(first, last + 1))
        previous_last = last
    if len(codepoints) != glyphs:
        raise ValueError("cpfont interval/glyph count mismatch")
    visible = set()
    bitmap_offset = 0
    for i, cp in enumerate(codepoints):
        w, h, advance, _x, _y, length, pos = GLYPH.unpack_from(data, glyph_start + i * GLYPH.size)
        if (w > width_limit or h > height_limit or bool(w) != bool(h)
                or length != (w * h + 3) // 4 or pos != bitmap_offset
                or bitmap_start + pos + length > len(data)):
            raise ValueError(f"invalid cpfont bitmap extent at U+{cp:04X}")
        bitmap = data[bitmap_start + pos:bitmap_start + pos + length]
        if length and w * h % 4 and bitmap[-1] & ((1 << ((4 - w * h % 4) * 2)) - 1):
            raise ValueError(f"nonzero cpfont padding at U+{cp:04X}")
        if (cp == 0x20 and advance and not length
                or any(bitmap) and (advance or unicodedata.category(chr(cp)) == "Mn")):
            visible.add(cp)
        bitmap_offset += length
    if bitmap_start + bitmap_offset != len(data):
        raise ValueError("unexpected trailing cpfont data")
    missing = sorted(set(map(ord, needed)) - visible)
    if missing:
        raise ValueError("missing usable glyphs: " + " ".join(f"U+{cp:04X}" for cp in missing))
    return glyphs
