#pragma once

#include <FreeInkUICore.h>

#include "MappedInputManager.h"

freeink::ui::InputSnapshot touchSnapshotFrom(const MappedInputManager& mappedInput, bool withLongPress = false);
