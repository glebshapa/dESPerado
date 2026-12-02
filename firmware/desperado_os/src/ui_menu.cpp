#include "ui_menu.h"
#include "hw_core.h"

namespace {
constexpr int VIEW_TOP = 30;
constexpr int VIEW_END = SCREEN_H - 20;
constexpr int CARD_X = 10;
constexpr int CARD_Y = 38;
constexpr int CARD_W = 240;
constexpr int CARD_H = 173;
constexpr int CARD_CENTER = CARD_X + CARD_W / 2;
constexpr int CARD_PITCH = CARD_H + 9;
constexpr int TEXT_WIDTH = CARD_W - 24;
constexpr uint16_t CARD_FACE = 0x1128;

uint16_t blend(uint16_t bg, uint16_t fg, int alpha) {
  const int remaining = 255 - alpha;
  const int red = ((bg >> 11) * remaining + (fg >> 11) * alpha) / 255;
  const int green = (((bg >> 5) & 63) * remaining + ((fg >> 5) & 63) * alpha) / 255;
  const int blue = ((bg & 31) * remaining + (fg & 31) * alpha) / 255;
  return (red << 11) | (green << 5) | blue;
}

void drawIcon(MenuIcon icon, int x, int y, uint16_t ink, uint16_t bg) {
  auto line = [=](int x0, int y0, int x1, int y1) {
    canvas->drawLine(x + x0, y + y0, x + x1, y + y1, ink);
    canvas->drawLine(x + x0 + 1, y + y0, x + x1 + 1, y + y1, ink);
    canvas->drawLine(x + x0, y + y0 + 1, x + x1, y + y1 + 1, ink);
  };
  auto box = [=](int left, int top, int w, int h, int r) {
    canvas->drawRoundRect(x + left, y + top, w, h, r, ink);
    canvas->drawRoundRect(x + left + 1, y + top + 1, w - 2, h - 2, r, ink);
  };
  auto ring = [=](int cx, int cy, int r) {
    canvas->drawCircle(x + cx, y + cy, r, ink);
    canvas->drawCircle(x + cx, y + cy, r - 1, ink);
  };
  auto dot = [=](int cx, int cy, int r) { canvas->fillCircle(x + cx, y + cy, r, ink); };
  auto led = [=](int cx, int cy) { canvas->fillCircle(x + cx, y + cy, 2, ink); };

  switch (icon) {
    case MenuIcon::Radio:
      dot(0, -6, 4);
      for (int r = 12; r <= 24; r += 6) {
        canvas->drawCircleHelper(x, y - 6, r, 3, ink);
        canvas->drawCircleHelper(x, y - 6, r - 1, 3, ink);
      }
      line(-16, 20, -1, 1); line(-1, 1, 15, 20); line(-12, 14, 11, 14);
      break;
    case MenuIcon::Card:
    case MenuIcon::Read:
      box(-24, -14, 39, 29, 5);
      box(-18, -6, 9, 8, 2);
      for (int r = 11; r <= 23; r += 6) canvas->drawCircleHelper(x + 2, y, r, 6, ink);
      break;
    case MenuIcon::Wifi:
      for (int r = 10; r <= 34; r += 8) {
        // Верхняя дуга с углом около 90 градусов.
        int dx = r * 7 / 10;
        canvas->startWrite();
        for (int i = -dx; i <= dx; ++i) {
          int dy = sqrtf(r * r - i * i);
          canvas->writeFastVLine(x + i, y + 17 - dy, 3, ink);
        }
        canvas->endWrite();
      }
      dot(0, 17, 4);
      break;
    case MenuIcon::Infrared:
    case MenuIcon::Remote:
      box(-12, -20, 24, 42, 7);
      ring(0, -10, 4);
      led(-5, 0); led(5, 0); led(-5, 8); led(5, 8);
      if (icon == MenuIcon::Infrared) { line(-19, -9, -23, -15); line(18, -9, 22, -15); }
      break;
    case MenuIcon::Folder:
      box(-23, -13, 46, 32, 5);
      line(-20, -13, -20, -20); line(-20, -20, -5, -20); line(-5, -20, 1, -13);
      line(-22, -4, 21, -4);
      break;
    case MenuIcon::Diagnostics:
      box(-23, -18, 46, 36, 7);
      line(-16, 1, -8, 1); line(-8, 1, -3, -9); line(-3, -9, 4, 10);
      line(4, 10, 9, 1); line(9, 1, 16, 1);
      break;
    case MenuIcon::Settings:
      for (int i = 0; i < 3; ++i) {
        const int cy = i * 13 - 13;
        const int cx = i == 1 ? 10 : -10;
        line(-22, cy, 21, cy);
        canvas->fillCircle(x + cx, y + cy, 6, bg);
        ring(cx, cy, 6);
      }
      break;
    case MenuIcon::Chat:
      box(-23, -17, 46, 30, 8);
      line(-14, 13, -14, 22); line(-14, 22, -3, 13);
      led(-10, -2); led(0, -2); led(10, -2);
      break;
    case MenuIcon::Receive:
      line(-21, 5, -21, 17); line(-21, 17, 20, 17); line(20, 17, 20, 5);
      line(0, -21, 0, 8); line(-9, -1, 0, 8); line(0, 8, 9, -1);
      break;
    case MenuIcon::Spectrum:
      for (int i = 0; i < 6; ++i) {
        const int heights[] = {9, 18, 30, 39, 25, 13};
        canvas->fillRoundRect(x - 23 + i * 8, y + 20 - heights[i], 4, heights[i], 2, ink);
      }
      break;
    case MenuIcon::Target:
      ring(0, 0, 21); ring(0, 0, 12); dot(0, 0, 4);
      line(-25, 0, -18, 0); line(18, 0, 24, 0); line(0, -25, 0, -18); line(0, 18, 0, 24);
      break;
    case MenuIcon::Write:
      line(-19, 17, -16, 6); line(-19, 17, -8, 14); line(-16, 6, 9, -19);
      line(-8, 14, 17, -11); line(9, -19, 17, -11); line(4, -14, 12, -6);
      line(-4, 19, 18, 19);
      break;
    case MenuIcon::Compare:
      box(-23, -17, 17, 34, 5); box(6, -17, 17, 34, 5);
      line(-3, -4, 2, -4); line(-3, 4, 2, 4);
      break;
    case MenuIcon::Router:
      box(-24, 0, 48, 17, 5);
      line(-15, -20, -15, 0); line(14, -20, 14, 0);
      led(-14, 8); led(-5, 8); led(4, 8);
      break;
    case MenuIcon::Web:
      box(-23, -17, 46, 34, 6);
      line(-21, -8, 21, -8); led(-16, -12); led(-9, -12);
      line(0, -3, 0, 11); line(-7, 4, 0, 11); line(0, 11, 7, 4);
      break;
    case MenuIcon::Bluetooth:
      line(0, -22, 0, 22); line(0, -22, 12, -11); line(0, 22, 12, 11);
      line(-13, 12, 12, -11); line(-13, -12, 12, 11);
      break;
    case MenuIcon::Power:
      canvas->drawCircleHelper(x, y, 19, 12, ink);
      canvas->drawCircleHelper(x, y, 18, 12, ink);
      line(-19, 0, -15, -10); line(19, 0, 15, -10); line(0, -22, 0, 0);
      break;
    case MenuIcon::File:
    case MenuIcon::Note:
      box(-17, -21, 34, 42, 6);
      line(-9, -7, 8, -7); line(-9, 0, 8, 0); line(-9, 7, 4, 7);
      if (icon == MenuIcon::Note) line(-9, 14, 0, 14);
      break;
    case MenuIcon::Key:
      ring(-10, -6, 11); led(-13, -9);
      line(-2, 2, 18, 21); line(11, 14, 17, 8); line(16, 19, 22, 13);
      break;
    case MenuIcon::Timer:
      ring(0, 3, 18);
      line(-6, -23, 6, -23); line(0, -23, 0, -16); line(13, -12, 18, -17);
      line(0, 2, 0, -8); line(0, 2, 7, 6);
      break;
    case MenuIcon::Flashlight:
      box(-8, 1, 16, 21, 4);
      line(-8, 1, -15, -9); line(7, 1, 14, -9); line(-15, -9, 14, -9);
      line(-11, -16, -16, -21); line(0, -16, 0, -23); line(10, -16, 15, -21);
      break;
    case MenuIcon::Brightness:
      ring(0, 0, 9);
      for (int i = -1; i <= 1; ++i) {
        for (int j = -1; j <= 1; ++j) {
          if (i || j) line(i * 15, j * 15, i * 21, j * 21);
        }
      }
      break;
    case MenuIcon::Rotate:
      canvas->drawCircleHelper(x, y, 19, 11, ink);
      canvas->drawCircleHelper(x, y, 18, 11, ink);
      line(19, -1, 13, -7); line(19, -1, 24, -8);
      break;
    case MenuIcon::Calibrate:
      for (int dx : {-1, 1}) {
        for (int dy : {-1, 1}) {
          line(20 * dx, 17 * dy, 10 * dx, 17 * dy);
          line(20 * dx, 17 * dy, 20 * dx, 8 * dy);
        }
      }
      dot(0, 0, 3);
      break;
    case MenuIcon::Sd:
      line(-17, 21, 16, 21); line(16, 21, 16, -21); line(-7, -21, 16, -21);
      line(-17, 21, -17, -11); line(-17, -11, -7, -21);
      for (int i = -6; i <= 9; i += 5) line(i, -15, i, -7);
      break;
    case MenuIcon::Check:
      ring(0, 0, 21); line(-10, 0, -3, 7); line(-3, 7, 11, -8);
      break;
    case MenuIcon::Back:
      ring(0, 0, 21);
      line(-10, 0, 10, 0); line(-10, 0, -2, -8); line(-10, 0, -2, 8);
      break;
  }
}

int lineEnd(const String& text, int width) {
  int end = 0, lastSpace = 0;
  while (end < int(text.length())) {
    int next = end + 1;
    while (next < int(text.length()) && (uint8_t(text[next]) & 0xC0) == 0x80) ++next;
    if (text[end] == ' ') lastSpace = end;
    if (u8f.getUTF8Width(text.substring(0, next).c_str()) > width) return lastSpace ? lastSpace : end;
    end = next;
  }
  return end;
}

String ellipsize(const String& text, int width) {
  if (u8f.getUTF8Width(text.c_str()) <= width) return text;
  return text.substring(0, lineEnd(text, width - u8f.getUTF8Width("..."))) + "...";
}

void drawCentered(int y, const String& text, uint16_t color, const uint8_t* font) {
  u8f.setFont(font);
  uiText(CARD_CENTER - u8f.getUTF8Width(text.c_str()) / 2, y, text, color, font);
}

void drawCard(const MenuItem& item, int y, uint16_t defaultAccent) {
  const uint16_t accent = item.accent ? item.accent : defaultAccent;
  canvas->fillRoundRect(CARD_X + 2, y + 3, CARD_W, CARD_H, 13, 0x0062);
  canvas->fillRoundRect(CARD_X, y, CARD_W, CARD_H, 13, CARD_FACE);
  canvas->drawRoundRect(CARD_X, y, CARD_W, CARD_H, 13, blend(CARD_FACE, accent, 115));

  const uint16_t iconBg = blend(CARD_FACE, accent, 40);
  canvas->fillRoundRect(CARD_CENTER - 38, y + 11, 76, 76, 20, iconBg);
  canvas->drawRoundRect(CARD_CENTER - 38, y + 11, 76, 76, 20, blend(CARD_FACE, accent, 95));
  drawIcon(item.icon, CARD_CENTER, y + 49, blend(accent, 0xFFFF, 67), iconBg);

  const uint8_t* titleFont = u8g2_font_inr24_t_cyrillic;
  u8f.setFont(titleFont);
  int split = lineEnd(item.title, TEXT_WIDTH);
  String second = item.title.substring(split);
  second.trim();
  if (u8f.getUTF8Width(second.c_str()) > TEXT_WIDTH) {
    titleFont = u8g2_font_10x20_t_cyrillic;
    u8f.setFont(titleFont);
    split = lineEnd(item.title, TEXT_WIDTH);
    second = item.title.substring(split);
    second.trim();
  }
  second = ellipsize(second, TEXT_WIDTH);
  if (second.isEmpty()) {
    drawCentered(y + (item.detail.isEmpty() ? 130 : 121), item.title, COL_TEXT, titleFont);
  } else {
    drawCentered(y + 115, item.title.substring(0, split), COL_TEXT, titleFont);
    drawCentered(y + 142, second, COL_TEXT, titleFont);
  }
  if (!item.detail.isEmpty()) {
    const uint8_t* detailFont = u8g2_font_7x13_t_cyrillic;
    u8f.setFont(detailFont);
    drawCentered(y + 160, ellipsize(item.detail, TEXT_WIDTH), blend(accent, COL_TEXT, 170), detailFont);
  }
}

void drawTrack(int count, int selection, uint16_t accent) {
  if (count < 2) return;
  const int x = 265, top = 68, height = 114;
  const int thumb = max(11, height / count);
  const int y = top + (height - thumb) * selection / (count - 1);
  canvas->fillTriangle(x, 47, x - 5, 53, x + 5, 53, COL_MUTED);
  canvas->fillTriangle(x, 202, x - 5, 196, x + 5, 196, COL_MUTED);
  canvas->fillRoundRect(x - 2, top, 5, height, 2, COL_BORDER);
  canvas->fillRoundRect(x - 3, y, 7, thumb, 3, accent);
}

void drawReel(const MenuItem& item, int count, int selection, uint16_t accent,
              const MenuItem* incoming = nullptr, int shift = 0, int direction = 0) {
  canvas->clipRows(VIEW_TOP, VIEW_END);
  canvas->fillRect(1, VIEW_TOP, SCREEN_W - 2, VIEW_END - VIEW_TOP, COL_BG);
  drawCard(item, CARD_Y + shift, accent);
  if (incoming) drawCard(*incoming, CARD_Y + shift + direction * CARD_PITCH, accent);
  drawTrack(count, selection, accent);
  canvas->resetClip();
}

void drawControls(MenuControls controls) {
  const uint8_t* font = u8g2_font_6x13B_t_cyrillic;
  uiFooter("");
  canvas->drawRoundRect(8, 223, 22, 14, 3, COL_BORDER);
  uiText(13, 234, "OK", COL_ACCENT, font);
  uiText(36, 234, controls.ok, COL_TEXT, font);
  int x = 36 + u8f.getUTF8Width(controls.ok) + 13;

  auto drawArrow = [&](int direction, const char* label) {
    if (!label) return;
    canvas->drawRoundRect(x, 223, 16, 14, 3, COL_BORDER);
    canvas->fillTriangle(x + 7 + 4 * direction, 230, x + 7 - 2 * direction, 226,
                         x + 7 - 2 * direction, 234, COL_ACCENT);
    uiText(x + 21, 234, label, COL_TEXT, font);
    x += 21 + u8f.getUTF8Width(label) + 13;
  };
  drawArrow(1, controls.right);
  drawArrow(-1, controls.left);
}

void showCard(const String& title, uint16_t accent, const MenuItem& item, int count,
              int selection, MenuControls controls, const ScreenCorners* preview) {
  uiBegin(title, accent);
  drawReel(item, count, selection, accent);
  drawControls(controls);
  if (preview) canvas->drawRect(0, 0, SCREEN_W, SCREEN_H, accent);
  uiFlush(preview);
}

KeyId slide(const MenuItem& current, const MenuItem& next, int count, int selection,
            int direction, uint16_t accent, const ScreenCorners* preview) {
  constexpr int duration = 155;
  const uint32_t started = millis();
  int distance = CARD_PITCH * 38 / 100;
  KeyId pending = KEY_NONE;
  while (distance < CARD_PITCH) {
    drawReel(current, count, selection, accent, &next, -direction * distance, direction);
    uiFlushRows(VIEW_TOP, VIEW_END, preview);
    pending = inputPoll();
    if (pending == KEY_SCREEN_RESET && preview) return pending;
    const int left = duration - 33 - int(millis() - started);
    if (pending != KEY_NONE || left <= 0) break;
    const int eased = CARD_PITCH - CARD_PITCH * left * left / (duration * duration);
    distance = max(distance + 1, eased);
    delay(1);
  }
  drawReel(next, count, selection, accent);
  uiFlushRows(VIEW_TOP, VIEW_END, preview);
  return pending;
}
}

void uiShowMenuCard(const String& title, uint16_t accent, const MenuItem& item,
                    int count, int selection, MenuControls controls) {
  showCard(title, accent, item, count, selection, controls, nullptr);
}

KeyId uiChooseMenu(const String& title, uint16_t accent, int count, int& selection,
                   const MenuItemAt& itemAt, MenuControls controls,
                   const ScreenCorners* preview, bool (*active)()) {
  if (count <= 0) return KEY_LEFT;
  selection = constrain(selection, 0, count - 1);
  MenuItem current = itemAt(selection);
  showCard(title, accent, current, count, selection, controls, preview);
  KeyId pending = KEY_NONE;
  while (!active || active()) {
    const KeyId key = pending == KEY_NONE ? inputPoll() : pending;
    pending = KEY_NONE;
    if (key == KEY_OK || key == KEY_RIGHT || key == KEY_LEFT) return key;
    if (key == KEY_SCREEN_RESET && preview) return key;
    if (count > 1 && (key == KEY_UP || key == KEY_DOWN)) {
      const int direction = key == KEY_UP ? -1 : 1;
      selection = (selection + direction + count) % count;
      MenuItem next = itemAt(selection);
      pending = slide(current, next, count, selection, direction, accent, preview);
      current = std::move(next);
    }
    delay(12);
  }
  return KEY_LEFT;
}
