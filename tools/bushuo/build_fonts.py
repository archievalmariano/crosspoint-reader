#!/usr/bin/env python3
"""Generate two Bushuo SC subset faces using the pinned CrossPoint rasterizer."""
import argparse
import importlib
from pathlib import Path
import sys

from cpfont import HEADER, STYLE, check_font
from pack import ASSETS, FONTS, INDEX_SPECS, MAX_MANIFEST, glyph_sets, load_content, parse_json, read_asset, sha

CONVERTER = Path(__file__).resolve().parents[2] / "lib/EpdFont/scripts"


def render_subset(converter, font, chars, point_size):
    intervals = [(cp, cp) for cp in sorted(set(map(ord, chars)) | {0x20, 0xFFFD})]
    raster = converter.rasterize_font_style(str(font), point_size, intervals)
    # Revision 2 uses regular glyphs only and excludes kerning and ligature tables.
    raster = raster._replace(kern_left_classes=[], kern_right_classes=[], kern_matrix=[],
                             kern_left_class_count=0, kern_right_class_count=0, ligature_pairs=[])
    header = HEADER.pack(b"CPFONT\0\0", 4, 1, 1, bytes(19))
    toc = STYLE.pack(0, len(raster.intervals), len(raster.all_glyphs), raster.advanceY,
                     raster.ascender, raster.descender, 0, 0, 0, 0, 0, HEADER.size + STYLE.size)
    return header + toc + b"".join(converter.pack_style_sections(raster))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("font", type=Path)
    parser.add_argument("font_sha256")
    args = parser.parse_args()
    try:
        if sha(args.font.read_bytes()) != args.font_sha256:
            raise ValueError("font input does not match the pinned SHA-256")
        sys.path.insert(0, str(CONVERTER))
        converter = importlib.import_module("fontconvert_sdcard")
        if converter.CPFONT_VERSION != 4:
            raise ValueError("CrossPoint converter is not v4")
        metadata = parse_json(read_asset(args.source, "pack.json", MAX_MANIFEST), MAX_MANIFEST)
        blobs = {kind: read_asset(args.source, *ASSETS[kind]) for kind in INDEX_SPECS}
        needed = glyph_sets(load_content(blobs, metadata), metadata["title"])
        outputs = {}
        for key, (rel, size, width, height) in FONTS.items():
            data = render_subset(converter, args.font, needed[key], size)
            check_font(data, needed[key], width, height)
            outputs[rel] = data
        # Avoid silently replacing a reviewed font. Generate into a fresh source tree
        # or explicitly move the previous fonts away before a regeneration.
        (args.source / "fonts").mkdir(exist_ok=False)
        for rel, data in outputs.items():
            with (args.source / rel).open("xb") as f:
                f.write(data)
            print(f"{rel}: {len(data)} bytes, sha256 {sha(data)}")
    except (ValueError, OSError, ImportError) as exc:
        parser.exit(1, f"Font build rejected: {exc}\n")


if __name__ == "__main__":
    main()
