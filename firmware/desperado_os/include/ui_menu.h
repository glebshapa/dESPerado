#pragma once

#include "config.h"
#include <functional>

enum class MenuIcon {
  Radio, Card, Wifi, Infrared, Folder, Diagnostics, Settings, Chat, Receive,
  Spectrum, Target, Read, Write, Compare, Router, Web, Bluetooth, Remote,
  Power, File, Note, Key, Timer, Flashlight, Brightness, Rotate, Calibrate, Sd,
  Check, Back, Games
};

struct MenuItem {
  String title;
  MenuIcon icon;
  String detail;
  uint16_t accent;

  MenuItem(const String& title, MenuIcon icon, const String& detail = "", uint16_t accent = 0)
    : title(title), icon(icon), detail(detail), accent(accent) {}
};

using MenuItemAt = std::function<MenuItem(int)>;

struct MenuControls {
  const char* ok;
  const char* right;
  const char* left;

  constexpr MenuControls(const char* ok = "Открыть", const char* right = nullptr, const char* left = "Назад")
    : ok(ok), right(right), left(left) {}
};

void uiShowMenuCard(const String& title, uint16_t accent, const MenuItem& item,
                    int count, int selection, MenuControls controls);
KeyId uiChooseMenu(const String& title, uint16_t accent, int count, int& selection,
                   const MenuItemAt& itemAt, MenuControls controls = {},
                   const ScreenCorners* preview = nullptr, bool (*active)() = nullptr);

template <size_t N>
KeyId uiChooseMenu(const String& title, uint16_t accent, const MenuItem (&items)[N], int& selection,
                   MenuControls controls = {}, const ScreenCorners* preview = nullptr,
                   bool (*active)() = nullptr) {
  return uiChooseMenu(title, accent, N, selection, [&](int i) { return items[i]; }, controls, preview, active);
}
