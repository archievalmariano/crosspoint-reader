#pragma once

namespace BoardConfig {
enum class InputStyle { Digital, DigitalConfirmPowerHold };
inline struct {
  InputStyle inputStyle = InputStyle::Digital;
} ACTIVE;
inline bool isOnePage() { return false; }
}  // namespace BoardConfig
