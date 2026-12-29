"""Host checks for the font seams, the study screens and the exact pack pin."""

import json
import os
from pathlib import Path
import runpy
import shlex
import shutil
import subprocess
import tempfile
import unittest

import app_strings


ROOT = Path(__file__).resolve().parents[2]
M4_TEST = ROOT / "test/bushuo/m4"
CANDIDATE = ROOT / "tools/bushuo/candidate"
NATIVE = ROOT / "src/activities/bushuo"
CORE = NATIVE / "core"


class M4Test(unittest.TestCase):
    def test_exact_pack_pin_regenerates(self):
        pin = runpy.run_path(str(ROOT / "tools/bushuo/candidate_pin.py"))
        self.assertEqual(pin["render"](CANDIDATE), (NATIVE / "CandidatePin.h").read_text())

    def test_checked_font_failure_and_cleanup(self):
        self.run_native_test(M4_TEST / "FontPathsTest.cpp", [CANDIDATE / "fonts/card.cpfont"])

    def test_reading_layout_and_navigation(self):
        with tempfile.TemporaryDirectory() as temp:
            fixture = Path(temp) / "examples.tsv"
            rows = map(json.loads, (CANDIDATE / "examples.jsonl").read_text().splitlines())
            fixture.write_text("".join(
                "\t".join(row[key] for key in ("hanzi", "pinyin_display", "translation_en")) + "\n"
                for row in rows
            ), encoding="utf-8")
            words = Path(temp) / "words.tsv"
            records = map(json.loads, (CANDIDATE / "vocabulary.jsonl").read_text().splitlines())
            words.write_text("".join(
                "\t".join(row[key] for key in ("hanzi", "pinyin_display", "meaning_en")) + "\n" for row in records
            ), encoding="utf-8")
            notes = Path(temp) / "notes.txt"
            records = map(json.loads, (CANDIDATE / "vocabulary.jsonl").read_text().splitlines())
            notes.write_text("".join(
                row["grammar_note"]["text"] + "\n" for row in records if "grammar_note" in row
            ), encoding="utf-8")
            self.run_native_test(
                M4_TEST / "ReadingLayoutTest.cpp",
                [CANDIDATE / "fonts/body.cpfont", fixture, words, CANDIDATE / "fonts/card.cpfont", notes],
                [NATIVE / "ReadingLayout.cpp", NATIVE / "StudyLayout.cpp", CORE / "Review.cpp", CORE / "Progress.cpp"],
            )

    def test_study_ui_session_and_painted_input(self):
        self.run_native_test(M4_TEST / "StudyUiTest.cpp", [],
                             [NATIVE / "StudyLayout.cpp", CORE / "Review.cpp", CORE / "Progress.cpp"])

    def test_x4_pro_orientation_uses_shared_touch_transform(self):
        renderer = (ROOT / "lib/GfxRenderer/GfxRenderer.cpp").read_text()
        touch = renderer.split("void GfxRenderer::tapToLogical", 1)[1].split("\n}", 1)[0]
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp) / "orientation.cpp"
            binary = Path(temp) / "orientation"
            source.write_text(r'''
#include <cassert>
struct GfxRenderer {
  enum Orientation { Portrait, LandscapeClockwise, PortraitInverted, LandscapeCounterClockwise } orientation;
  static constexpr int panelWidth = 800, panelHeight = 480;
  void tapToLogical(float, float, int&, int&) const;
};
void GfxRenderer::tapToLogical''' + touch + r'''
}
int main() {
  const auto maps = [](GfxRenderer::Orientation orientation, int wantX, int wantY) {
    int x = 0, y = 0;
    GfxRenderer{orientation}.tapToLogical(0.25f, 0.25f, x, y);
    assert(x == wantX && y == wantY);
  };
  maps(GfxRenderer::Portrait, 359, 200);
  maps(GfxRenderer::LandscapeClockwise, 599, 359);
  maps(GfxRenderer::PortraitInverted, 120, 599);
  maps(GfxRenderer::LandscapeCounterClockwise, 200, 120);
}
''', encoding="utf-8")
            compiler = shlex.split(os.environ.get("CXX", "c++"))
            flags = shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", ""))
            subprocess.run(compiler + ["-std=c++20", "-fno-exceptions", "-fno-rtti", *flags, str(source),
                                       "-o", str(binary)], check=True)
            subprocess.run([binary], check=True)

    def run_native_test(self, test, args, extra_sources=()):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "font-path-test"
            (Path(temp) / "I18n.h").write_text(app_strings.header(app_strings.strings()), encoding="utf-8")
            inc = [NATIVE, Path(temp), CORE, M4_TEST / "stubs", ROOT / "test/sd_card_font/stubs",
                   *(ROOT / "lib" / lib for lib in ("EpdFont", "GfxRenderer", "Memory", "OtShaper", "Utf8"))]
            sources = [test, *extra_sources, ROOT / "lib/EpdFont/EpdFont.cpp",
                       ROOT / "lib/EpdFont/SdCardFont.cpp", ROOT / "lib/EpdFont/ComplexShaper.cpp",
                       ROOT / "lib/EpdFont/FlashBlobCache.cpp", *sorted((ROOT / "lib/OtShaper").glob("*.cpp")),
                       ROOT / "lib/Utf8/Utf8.cpp"]
            compiler = shlex.split(os.environ.get("CXX", "c++"))
            flags = shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", ""))
            cmd = compiler + ["-std=c++20", "-fno-exceptions", "-fno-rtti", "-DBUSHUO_ENABLED=1",
                              "-Wall", "-Wextra", "-Werror"] + flags
            for directory in inc:
                cmd += ["-I", str(directory)]
            # The X4 Pro has PSRAM, which selects a second bitmap read path.
            for variant in ([], ["-DBOARD_HAS_PSRAM"]):
                with self.subTest(variant=variant):
                    subprocess.run(cmd + variant + [str(src) for src in sources] + ["-o", str(binary)], check=True)
                    subprocess.run([binary, *args], check=True)


if __name__ == "__main__":
    unittest.main()
