"""Host checks for the place of 不说 in the Modern PDA launcher."""

import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile
import unittest

import app_strings

ROOT = Path(__file__).resolve().parents[2]
SUITE = ("Goto", "OnPoint", "Calendar", "Calculator", "Clock", "Dogear")


class LauncherTest(unittest.TestCase):
    def build_and_run(self, copied, stubs, flags):
        binary = stubs / "launcher"
        compiler = shlex.split(os.environ.get("CXX", "c++"))
        extra = shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", ""))
        subprocess.run([*compiler, *extra, "-std=c++20", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Werror",
                        "-DGOTO_ENABLED=1", "-DON_POINT_ENABLED=1", "-DDOGEAR_ENABLED=1", *flags,
                        "-I", str(stubs), "-I", str(copied),
                        str(ROOT / "test/bushuo/m4/LauncherTest.cpp"),
                        # AppCatalog.cpp is copied beside no real activity headers, so the stubs win.
                        str(copied / "activities/apps/AppCatalog.cpp"), "-o", str(binary)], check=True)
        return subprocess.run([binary], check=True, capture_output=True, text=True).stdout

    def test_the_candidate_has_calculators_cell_and_nothing_else_moves(self):
        with tempfile.TemporaryDirectory() as temp:
            copied, stubs = Path(temp) / "src", Path(temp) / "stubs"
            for path in ("activities/apps/AppCatalog.cpp", "activities/apps/AppCatalog.h",
                         "activities/apps/AppRegistry.h", "activities/home/HomeSlots.h"):
                target = copied / path
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(ROOT / "src" / path, target)

            (stubs / "activities/goto").mkdir(parents=True)
            (stubs / "HalClock.h").write_text(
                "#pragma once\nstruct HalClock {\n  bool available = true;\n"
                "  bool isAvailable() const { return available; }\n};\nextern HalClock halClock;\n")
            (stubs / "activities/ActivityManager.h").write_text(
                "#pragma once\n#include <I18n.h>\nstruct ActivityManager {\n  int bushuo = 0;\n  int other = 0;\n"
                "  void goToBushuo() { ++bushuo; }\n"
                + "".join(f"  void goTo{app}() {{ ++other; }}\n" for app in SUITE)
                + "};\nextern ActivityManager activityManager;\n")
            (stubs / "activities/goto/GotoEditionSource.h").write_text(
                "#pragma once\ninline bool cachedCurrentIsTogo() { return false; }\n")
            labels = {f"STR_{name}": name for name in
                      ("CALCULATOR", "CALENDAR", "CLOCK", "TOGO", "GOTO", "ON_POINT", "DOGEAR")}
            labels["STR_BUSHUO_LAUNCHER"] = app_strings.strings()["STR_BUSHUO_LAUNCHER"]
            self.assertEqual(labels["STR_BUSHUO_LAUNCHER"], "BÙ SHUŌ")
            (stubs / "I18n.h").write_text(app_strings.header(labels), encoding="utf-8")

            released = self.build_and_run(copied, stubs, [])
            candidate = self.build_and_run(copied, stubs, ["-DBUSHUO_ENABLED=1"])
            # Each cell prints as kind/app: 4/4 is Calculator and 4/7 the candidate. The last cell is More (7/0),
            # which the release leaves empty (0/0) when every app is on Home.
            expected = [re.sub(r" 0/0$", " 7/0", line.replace(" 4/4", " 4/7")) for line in released.splitlines()]
            self.assertEqual(candidate.splitlines(), expected)
            self.assertEqual(len(expected), 6)
            self.assertIn("clock=1 service=0: 1/0 2/0 3/0 4/6 4/1 4/2 4/7 6/0 7/0", expected)

    def test_the_icon_is_the_drawn_character_and_exists_only_in_candidate_builds(self):
        art = (ROOT / "test/bushuo/m4/launcher-icon.txt").read_text().splitlines()
        self.assertEqual([len(row) for row in art], [32] * 32)
        with tempfile.TemporaryDirectory() as temp:
            source = (ROOT / "src/components/PdaHomeUi.cpp").read_text()
            choose = source.split("bool PdaHomeUi::appIcon(", 1)[1].split("\n}\n", 1)[0]
            probe = Path(temp) / "icon.cpp"
            probe.write_text("""#include <cstdio>
#include "activities/apps/AppRegistry.h"
#include "components/icons/pdaIcons.h"
#ifdef CHOOSE
static bool appIcon(""" + choose + """
}
#endif
int main() {
  for (int i = 0; i < static_cast<int>(pda_icons::Icon::Count); ++i) {
    const auto icon = static_cast<pda_icons::Icon>(i);
    const uint8_t* bitmap = pda_icons::bitmap(icon);
    const int size = pda_icons::sizeOf(icon);
    std::printf("%d ", size);
    for (int p = 0; p < size * size; ++p) std::putchar((bitmap[p / 8] >> (7 - p % 8)) & 1 ? '.' : '#');
    std::putchar('\\n');
  }
#ifdef CHOOSE
  pda_icons::Icon icon;
  return appIcon(AppId::Bushuo, icon) && icon == pda_icons::Icon::Bushuo ? 0 : 1;
#endif
}
""")

            def icons(*flags):
                subprocess.run([*shlex.split(os.environ.get("CXX", "c++")),
                                *shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", "")), "-std=c++20", "-Wall",
                                "-Wextra", "-Werror", "-DPDA_ICONS_ALL", *flags, "-I", str(ROOT / "src"),
                                str(probe), "-o", str(probe.with_suffix(""))], check=True)
                return subprocess.run([probe.with_suffix("")], check=True, capture_output=True,
                                      text=True).stdout.splitlines()

            released = icons()
            self.assertEqual(len(released), 14)
            doubled = "".join("".join(2 * dot for dot in row) for row in art for _ in range(2))
            self.assertEqual(icons("-DBUSHUO_ENABLED=1", "-DCHOOSE"), [*released, f"64 {doubled}"])

    def test_system_home_keeps_the_apps_focus_from_every_app(self):
        with tempfile.TemporaryDirectory() as temp:
            source = (ROOT / "src/activities/ActivityManager.cpp").read_text()
            mapping = source.split("void ActivityManager::goHome(", 1)[1].split("{\n", 1)[1].split("  // EEGO A4:", 1)[0]
            probe = Path(temp) / "home.cpp"
            probe.write_text("""#include <cassert>
#include <string>
enum class HomeMenuItem { NONE, FILE_BROWSER, LIBRARY, PLUGINS, OPDS_BROWSER, FILE_TRANSFER, SETTINGS_MENU, APPS };
struct Activity { std::string name; };
HomeMenuItem focus(const char* name, HomeMenuItem initialMenuItem = HomeMenuItem::NONE) {
  Activity activity{name};
  const Activity* currentActivity = &activity;
""" + mapping + """  return initialMenuItem;
}
int main() {
  for (const char* app : {"Apps", "Goto", "OnPoint", "Dogear"}) assert(focus(app) == HomeMenuItem::APPS);
#ifdef BUSHUO_ENABLED
  assert(focus("Bushuo") == HomeMenuItem::APPS);
#else
  assert(focus("Bushuo") == HomeMenuItem::NONE);
#endif
  assert(focus("Bushuo", HomeMenuItem::LIBRARY) == HomeMenuItem::LIBRARY);
  assert(focus("Reader") == HomeMenuItem::NONE && focus("Settings") == HomeMenuItem::SETTINGS_MENU);
}
""")
            for flags in ([], ["-DBUSHUO_ENABLED=1"]):
                with self.subTest(flags=flags):
                    subprocess.run([*shlex.split(os.environ.get("CXX", "c++")),
                                    *shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", "")), "-std=c++20", "-Wall",
                                    "-Wextra", "-Werror", *flags, str(probe), "-o", str(probe.with_suffix(""))], check=True)
                    subprocess.run([probe.with_suffix("")], check=True)


if __name__ == "__main__":
    unittest.main()
