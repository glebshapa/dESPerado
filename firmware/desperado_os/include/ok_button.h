#pragma once
#include <stdint.h>

class OkButton {
public:
  enum Event { None, Click, ResetScreen };

  Event sample(bool pressed, uint32_t now) {
    if (pressed == held) {
      if (held && !resetSent && now - started >= 10000) {
        resetSent = true;
        return ResetScreen;
      }
      return None;
    }

    held = pressed;
    if (!held) return resetSent ? None : Click;
    started = now;
    resetSent = false;
    return None;
  }

private:
  uint32_t started = 0;
  bool held = false;
  bool resetSent = false;
};
