"""The 不说 strings in english.yaml, as the header that the host tests compile."""

import json
from pathlib import Path
import runpy

ROOT = Path(__file__).resolve().parents[2]


def strings():
    parse = runpy.run_path(str(ROOT / "scripts/gen_i18n.py"))["parse_yaml_file"]
    values = parse(str(ROOT / "lib/I18n/translations/english.yaml"))
    return {key: text for key, text in values.items() if key.startswith("STR_BUSHUO_")}


def header(values):
    return "#pragma once\n#define tr(id) (id)\n" + "".join(
        f"inline constexpr char {key}[] = {json.dumps(text, ensure_ascii=False)};\n" for key, text in values.items())
