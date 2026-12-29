"""Drive the activity through the real mapped input and SDK classifiers."""

import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest

import app_strings


ROOT = Path(__file__).resolve().parents[2]
HARNESS = ROOT / "test/bushuo/m4/activity"
ACTIVITY = ROOT / "src/activities/bushuo"
GROUPS = ("gate", "keys", "system-keys", "touch", "stale", "fingers", "refresh", "slow", "panel", "leaving", "notice", "notice-home",
          "text")
SDK_METHODS = (
    "void InputManager::applyStateChange", "bool InputManager::isPressed", "bool InputManager::wasPressed",
    "bool InputManager::wasReleased", "bool InputManager::wasAnyPressed", "bool InputManager::wasAnyReleased",
    "unsigned long InputManager::getHeldTime", "unsigned long InputManager::getPowerButtonHeldTime",
    "bool InputManager::wasTouchTap", "bool InputManager::isTouchPressed", "bool InputManager::wasTouchPressedAt",
    "bool InputManager::wasTouchReleased", "bool InputManager::isTouchTapCandidate",
    "bool InputManager::isTouchHeldAt", "bool InputManager::wasTouchLongPress", "bool InputManager::wasSwipe",
    "void InputManager::suppressTouchContact",
)


def function(source, signature):
    if source.count(signature + "(") != 1:
        raise ValueError(f"Expected one definition of {signature}")
    start = source.index(signature + "(")
    line = source.index("\n", start)
    # One-line definitions end on their own line.
    end = line if source[start:line].endswith("}") else source.index("\n}", start) + 2
    return source[start:end] + "\n"


def debounce(sdk):
    update = function(sdk, "void InputManager::update")
    read = "  const uint8_t state = getState();\n"
    delay = "  static constexpr unsigned long DEBOUNCE_DELAY = 5;\n"
    header = (ROOT / "freeink-sdk/libs/hardware/InputManager/include/InputManager.h").read_text()
    if update.count(read) != 1 or delay not in header:
        raise ValueError("The SDK debounce changed")
    if "TOUCH_LONG_PRESS_MS = 500;" not in header:  # StudyInput::tapLimitMs
        raise ValueError("The SDK long press changed")
    return "void InputManager::debounce(const uint8_t state, const unsigned long currentTime) {\n" + update.split(read)[1]


def production_input():
    sdk = (ROOT / "freeink-sdk/libs/hardware/InputManager/src/InputManager.cpp").read_text()
    renderer = (ROOT / "lib/GfxRenderer/GfxRenderer.cpp").read_text()
    helpers = (ROOT / "src/components/UiAppHelpers.h").read_text()
    main = (ROOT / "src/main.cpp").read_text()
    snapshot = function(helpers, "freeink::ui::InputSnapshot touchSnapshotFrom").replace(
        "const bool withLongPress = false", "const bool withLongPress")
    chord = main.split("  static bool screenshotButtonsReleased = true;", 1)[1].split(
        "  if (loopStartTime < allowSleepAt", 1)[0].replace("return;", "return false;")
    # After the sleep guards: a long Power hold that did not sleep stays consumed.
    consumed = "  if (mappedInputManager.wasPowerReleaseConsumed()) return;\n"
    if main.count(consumed) != 1:
        raise ValueError("Expected one consumed Power check")
    chord += consumed.replace("return;", "return false;")
    refresh = "  if (mappedInputManager.homeButtonAction() == HomeButtonAction::Refresh ||\n"
    if main.count(refresh) != 1:
        raise ValueError("Expected one manual refresh")
    chord += refresh + main.split(refresh)[1].split("\n\n", 1)[0] + "\n"
    return "\n".join([
        "extern MappedInputManager mappedInputManager;", "extern GfxRenderer renderer;", "extern HalGPIO gpio;",
        "inline int screenshots = 0;", "namespace ScreenshotUtil { inline void takeScreenshot(GfxRenderer&) { ++screenshots; } }",
        *(function(sdk, name) for name in SDK_METHODS), debounce(sdk),
        function(renderer, "void GfxRenderer::tapToLogical"), function(renderer, "std::string GfxRenderer::truncatedText"),
        snapshot,
        "bool mainLoopReachesActivity() {\n  static bool screenshotButtonsReleased = true;" + chord + "  return true;\n}\n",
    ])


class ActivityInputTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        work = Path(cls.temp.name)
        # Copied away from src/, so the stubs win over the headers beside them.
        (work / "src").mkdir()
        for name in ("MappedInputManager.h", "MappedInputManager.cpp"):
            shutil.copy2(ROOT / "src" / name, work / "src")
        native = work / "native"
        shutil.copytree(ACTIVITY, native, ignore=shutil.ignore_patterns("BushuoContent.*", "ReadingLayout.cpp", "core"))
        shutil.copy2(HARNESS / "stubs/BushuoContent.h", native)
        (native / "core").symlink_to(ACTIVITY / "core", target_is_directory=True)
        (work / "ProductionInput.h").write_text(production_input(), encoding="utf-8")
        (work / "I18n.h").write_text(app_strings.header(app_strings.strings()), encoding="utf-8")
        cls.binary = work / "activity-input"
        include = [native, work, HARNESS / "stubs", work / "src", ROOT / "src", ROOT / "lib/Memory",
                   ROOT / "freeink-sdk/libs/ui/FreeInkUI/include"]
        sources = [HARNESS / "BushuoInputTest.cpp", *sorted(native.glob("*.cpp")),
                   ROOT / "src/util/ButtonNavigator.cpp", ACTIVITY / "core/Review.cpp", ACTIVITY / "core/Progress.cpp",
                   work / "src/MappedInputManager.cpp"]
        command = [*shlex.split(os.environ.get("CXX", "c++")), "-std=c++20", "-fno-exceptions", "-DBUSHUO_ENABLED=1",
                   "-DBOARD_HAS_PSRAM", "-Wall", "-Wextra", "-Werror",
                   *shlex.split(os.environ.get("BUSHUO_HOST_CXXFLAGS", ""))]
        for path in include:
            command += ["-I", str(path)]
        subprocess.run([*command, *map(str, sources), "-o", str(cls.binary)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_real_input_routes(self):
        for orientation in range(4):
            for group in GROUPS:
                with self.subTest(orientation=orientation, group=group):
                    subprocess.run([self.binary, group, str(orientation)], check=True)


if __name__ == "__main__":
    unittest.main()
