#include "apps.h"
#include "blocks.h"
#include "hw_core.h"
#include "ui_menu.h"

namespace {
bool gamePause() {
  const MenuItem items[] = {
    {"Продолжить", MenuIcon::Games},
    {"Выйти из игры", MenuIcon::Back}
  };
  int sel = 0;
  inputWaitRelease();
  KeyId k = uiChooseMenu("Пауза", COL_YELLOW, items, sel);
  inputWaitRelease();
  return k == KEY_LEFT || sel == 0;
}

void pong() {
  int player = 119, cpu = 119, wins = 0, losses = 0;
  int x = 140, y = 119, dx = -4, dy = 2;
  constexpr uint32_t stepMs = 12;
  uint32_t lastStep = millis() - stepMs;
  while (wins < 5 && losses < 5) {
    const KeyId key = inputPoll();
    if (key == KEY_LEFT) return;
    if (key == KEY_OK) {
      if (!gamePause()) return;
      lastStep = millis() - stepMs;
    }
    const uint32_t now = millis();
    const uint32_t elapsed = now - lastStep;
    if (elapsed < stepMs) {
      delay(2);
      continue;
    }
    // Advance on a fixed clock even when projecting a calibrated frame is slower.
    uint32_t steps = min(elapsed / stepMs, 5u);
    lastStep = now - elapsed % stepMs;
    const KeyId held = decodeKeyMv(inputReadMv());
    while (steps-- && wins < 5 && losses < 5) {
      player = constrain(player + 6 * ((held == KEY_DOWN) - (held == KEY_UP)), 65, 183);
      cpu = constrain(cpu + constrain(y - cpu, -2, 2), 65, 183);
      x += dx;
      y += dy;
      if (y <= 49 || y >= 199) {
        y = constrain(y, 49, 199);
        dy = -dy;
      }
      const bool leftHit = dx < 0 && x <= 21 && x >= 15 && abs(player - y) <= 23;
      const bool rightHit = dx > 0 && x >= 258 && x <= 264 && abs(cpu - y) <= 23;
      if (leftHit || rightHit) {
        dx = -dx;
        dy = constrain((y - (leftHit ? player : cpu)) / 5, -4, 4);
        if (dy == 0) dy = 1;
      }
      if (x < 5 || x > 275) {
        if (x < 5) ++losses;
        else ++wins;
        dx = x < 5 ? -4 : 4;
        x = 140;
        y = 119;
        dy = random(2) ? 2 : -2;
      }
    }
    uiBegin("Пинг-понг   " + String(wins) + " : " + String(losses), COL_YELLOW);
    canvas->drawRect(4, 45, 272, 159, COL_BORDER);
    for (int row = 48; row < 198; row += 12) canvas->drawFastVLine(139, row, 6, COL_MUTED);
    canvas->fillRoundRect(12, player - 19, 7, 39, 3, COL_ACCENT);
    canvas->fillRoundRect(261, cpu - 19, 7, 39, 3, COL_ORANGE);
    canvas->fillCircle(x, y, 4, COL_TEXT);
    uiFooter("▲▼ Ракетка  OK Пауза  ◀ Выход");
    uiFlush();
    delay(2);
  }
  uiToast(wins == 5 ? "Победа!" : "Матч окончен", String(wins) + " : " + String(losses), COL_YELLOW, 1600);
}

void fallingBlocks() {
  Blocks game;
  game.spawn(random(7));
  uint32_t lastFall = millis();
  bool dirty = true;
  while (game.fits(game.shape, game.x, game.y)) {
    const KeyId k = inputPoll(true);
    if (k == KEY_OK) {
      if (!gamePause()) return;
      lastFall = millis();
      dirty = true;
    }
    if (k == KEY_LEFT || k == KEY_RIGHT) dirty |= game.move(k == KEY_LEFT ? -1 : 1, 0);
    if (k == KEY_UP) { game.rotate(); dirty = true; }
    const uint32_t interval = max(125, 650 - game.lines * 18);
    if (k == KEY_DOWN || millis() - lastFall >= interval) {
      if (!game.move(0, 1)) {
        game.lock();
        game.spawn(random(7));
        if (!game.fits(game.shape, game.x, game.y)) break;
      }
      lastFall = millis();
      dirty = true;
    }
    if (dirty) {
      uiBegin("Тетрис", COL_PURPLE);
      canvas->drawRect(17, 33, 102, 182, COL_MUTED);
      for (int r = 0; r < Blocks::height; ++r) {
        for (int c = 0; c < Blocks::width; ++c) {
          const int px = c - game.x, py = r - game.y;
          const bool active = px >= 0 && px < 4 && py >= 0 && py < 4 && Blocks::cell(game.shape, px, py);
          if (active || (game.rows[r] & (1u << c)))
            canvas->fillRect(18 + c * 10, 34 + r * 10, 9, 9, active ? COL_YELLOW : COL_ACCENT);
        }
      }
      uiText(135, 67, "Линии", COL_MUTED);
      uiText(135, 95, String(game.lines), COL_TEXT, u8g2_font_10x20_t_cyrillic);
      uiText(135, 145, "▲ Поворот");
      uiText(135, 168, "▼ Быстрее");
      uiFooter("◀► Сдвиг · OK Пауза / выход");
      uiFlush();
      dirty = false;
    }
    delay(10);
  }
  uiToast("Поле заполнено", "Линии: " + String(game.lines), COL_YELLOW, 1600);
}
}

void appGamesRun() {
  const MenuItem items[] = {
    {"Пинг-понг", MenuIcon::Games, "Матч до пяти очков"},
    {"Тетрис", MenuIcon::Games, "Собирай целые линии"}
  };
  int sel = 0;
  while (uiChooseMenu("Игры", COL_YELLOW, items, sel) != KEY_LEFT) {
    inputWaitRelease();
    if (sel == 0) pong();
    else fallingBlocks();
    inputWaitRelease();
  }
}
