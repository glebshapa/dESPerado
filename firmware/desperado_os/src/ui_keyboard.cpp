#include "hw_core.h"

// ============================================================
// Полноценная экранная клавиатура 280x240 (abc / ABC / 123 / абв)
// 100% управление 5 кнопками AD Keyboard — отмена через экранную [ОТМ]!
// ============================================================

static void utf8PopBack(String& s) {
  int len = s.length();
  if (len <= 0) return;
  int i = len - 1;
  while (i > 0 && ((uint8_t)s[i] & 0xC0) == 0x80) i--;
  s.remove(i);
}

static int utf8CharCount(const String& s) {
  int cnt = 0;
  for (size_t i = 0; i < s.length(); i++) {
    if (((uint8_t)s[i] & 0xC0) != 0x80) cnt++;
  }
  return cnt;
}

static String utf8Tail(const String& s, int maxChars) {
  int total = utf8CharCount(s);
  if (total <= maxChars) return s;
  int skip = total - maxChars;
  size_t idx = 0;
  int seen = 0;
  while (idx < s.length() && seen < skip) {
    if (((uint8_t)s[idx] & 0xC0) != 0x80) seen++;
    idx++;
    while (idx < s.length() && ((uint8_t)s[idx] & 0xC0) == 0x80) idx++;
  }
  return s.substring(idx);
}

struct KbLayout {
  const char* badge;
  const char* r0[12]; int n0;
  const char* r1[12]; int n1;
  const char* r2[12]; int n2;
};

static const KbLayout LAYOUTS[] = {
  {
    "abc",
    {"q","w","e","r","t","y","u","i","o","p", nullptr, nullptr}, 10,
    {"a","s","d","f","g","h","j","k","l","-", nullptr, nullptr}, 10,
    {"z","x","c","v","b","n","m",".","_","@", nullptr, nullptr}, 10
  },
  {
    "ABC",
    {"Q","W","E","R","T","Y","U","I","O","P", nullptr, nullptr}, 10,
    {"A","S","D","F","G","H","J","K","L","0", nullptr, nullptr}, 10,
    {"Z","X","C","V","B","N","M","1","2","3", nullptr, nullptr}, 10
  },
  {
    "123",
    {"1","2","3","4","5","6","7","8","9","0", nullptr, nullptr}, 10,
    {"!","@","#","$","%","^","&","*","(",")", nullptr, nullptr}, 10,
    {"-","_","=","+","/",":",";",".","?","~", nullptr, nullptr}, 10
  },
  {
    "абв",
    {"й","ц","у","к","е","н","г","ш","щ","з","х","ъ"}, 12,
    {"ф","ы","в","а","п","р","о","л","д","ж","э", nullptr}, 11,
    {"я","ч","с","м","и","т","ь","б","ю","ё", nullptr, nullptr}, 10
  },
  {
    "сим",
    {"\"","'","`","\\","|","<",">","[","]","{","}","^"}, 12,
    {"!","@","#","$","%","&","*","(",")","_","-","+"}, 12,
    {"~","=",":",";",",",".","/","?"}, 8
  }
};
static const int LAYOUT_COUNT = sizeof(LAYOUTS) / sizeof(LAYOUTS[0]);

static int rowLen(int lay, int row) {
  if (row == 0) return LAYOUTS[lay].n0;
  if (row == 1) return LAYOUTS[lay].n1;
  if (row == 2) return LAYOUTS[lay].n2;
  return 6; // Нижний ряд: [ЯЗЫК] [ПРОБ] [<-] [ОЧСТ/ВИД] [ОТМ] [ОК]
}

static const char* keyAt(int lay, int row, int col) {
  if (row == 0) return LAYOUTS[lay].r0[col];
  if (row == 1) return LAYOUTS[lay].r1[col];
  if (row == 2) return LAYOUTS[lay].r2[col];
  return "";
}

bool uiKeyboard(const char* title, String& outText, int maxLen, bool maskInput) {
  inputWaitRelease();
  String buf = outText;
  int lay = 0;       // 0=abc, 1=ABC, 2=123, 3=абв
  int row = 0, col = 0;
  bool hideChars = maskInput;
  unsigned long lastBlink = millis();
  bool cursorOn = true;
  bool dirty = true;

  while (true) {
    if (millis() - lastBlink > 450) {
      lastBlink = millis();
      cursorOn = !cursorOn;
      dirty = true;
    }

    if (dirty) {
      dirty = false;
      uiBegin(title, COL_ACCENT);

      // Поле ввода (y=33..61)
      canvas->fillRoundRect(6, 33, SCREEN_W - 12, 28, 6, COL_CARD);
      canvas->drawRoundRect(6, 33, SCREEN_W - 12, 28, 6, COL_ACCENT);

      String disp;
      if (hideChars) {
        int n = utf8CharCount(buf);
        for (int i = 0; i < n; i++) disp += "*";
      } else {
        disp = buf;
      }
      disp = utf8Tail(disp, 30);
      if (cursorOn) disp += "|";
      uiText(12, 51, disp, COL_TEXT, u8g2_font_6x13B_t_cyrillic);

      String meta = String(LAYOUTS[lay].badge) + " " + String(utf8CharCount(buf)) + "/" + String(maxLen);
      u8f.setFont(u8g2_font_6x13_t_cyrillic);
      int mw = u8f.getUTF8Width(meta.c_str());
      uiText(SCREEN_W - 10 - mw, 51, meta, COL_MUTED, u8g2_font_6x13_t_cyrillic);

      // Ряды символов 0..2 (y=68..167)
      for (int r = 0; r < 3; r++) {
        int n = rowLen(lay, r);
        int margin = 6;
        int availW = SCREEN_W - margin * 2;
        int kw = availW / n;
        int startX = margin + (availW - kw * n) / 2;
        int y = 68 + r * 34;

        for (int c = 0; c < n; c++) {
          int x = startX + c * kw;
          bool sel = (r == row && c == col);
          canvas->fillRoundRect(x + 1, y, kw - 2, 30, 5, sel ? COL_ACCENT : COL_CARD);
          canvas->drawRoundRect(x + 1, y, kw - 2, 30, 5, sel ? COL_TEXT : COL_BORDER);
          const char* ch = keyAt(lay, r, c);
          u8f.setFont(u8g2_font_6x13B_t_cyrillic);
          int cw = u8f.getUTF8Width(ch);
          uiText(x + (kw - cw) / 2, y + 20, ch, sel ? COL_BG : COL_TEXT, u8g2_font_6x13B_t_cyrillic);
        }
      }

      // Ряд 3: 6 экранных кнопок управления (сумма 40+46+34+44+46+50 = 260 + 5*2 = 270 -> по центру 280!)
      const int actW[6] = { 40, 46, 34, 44, 46, 50 };
      const char* actLbl[6] = {
        LAYOUTS[(lay + 1) % LAYOUT_COUNT].badge,
        "ПРОБ",
        "<-",
        maskInput ? (hideChars ? "ВИД" : "***") : "ОЧСТ",
        "ОТМ",
        "ОК"
      };
      int ax = 5;
      int ay = 172;
      for (int i = 0; i < 6; i++) {
        bool sel = (row == 3 && col == i);
        uint16_t bg = COL_CARD, fg = COL_TEXT, br = COL_BORDER;
        if (i == 5) { // ОК — зелёная
          bg = sel ? COL_GREEN : 0x0B24;
          fg = sel ? COL_BG : COL_GREEN;
          br = COL_GREEN;
        } else if (i == 4) { // ОТМ (Отмена) — красная экранная кнопка!
          bg = sel ? COL_RED : 0x4800;
          fg = sel ? COL_BG : COL_RED;
          br = COL_RED;
        } else if (i == 2) { // Backspace
          bg = sel ? COL_YELLOW : COL_CARD;
          fg = sel ? COL_BG : COL_YELLOW;
          br = sel ? COL_TEXT : COL_BORDER;
        } else if (sel) {
          bg = COL_ACCENT;
          fg = COL_BG;
          br = COL_TEXT;
        }
        canvas->fillRoundRect(ax, ay, actW[i], 30, 5, bg);
        canvas->drawRoundRect(ax, ay, actW[i], 30, 5, br);
        u8f.setFont(u8g2_font_6x13B_t_cyrillic);
        int lw = u8f.getUTF8Width(actLbl[i]);
        uiText(ax + (actW[i] - lw) / 2, ay + 20, actLbl[i], fg, u8g2_font_6x13B_t_cyrillic);
        ax += actW[i] + 2;
      }

      uiFooter("▲▼◄► Клавиша · OK Ввод · [ОТМ] Отмена");
      uiFlush();
    }

    // В клавиатуре разрешаем автоповтор всех 4 стрелок!
    KeyId k = inputPoll(true);
    if (k == KEY_NONE) { delay(12); continue; }

    dirty = true;
    cursorOn = true;
    lastBlink = millis();

    if (k == KEY_LEFT) {
      int n = rowLen(lay, row);
      col = (col - 1 + n) % n;
    } else if (k == KEY_RIGHT) {
      int n = rowLen(lay, row);
      col = (col + 1) % n;
    } else if (k == KEY_UP) {
      row = (row + 3) % 4;
      int n = rowLen(lay, row);
      if (col >= n) col = n - 1;
    } else if (k == KEY_DOWN) {
      row = (row + 1) % 4;
      int n = rowLen(lay, row);
      if (col >= n) col = n - 1;
    } else if (k == KEY_OK) {
      if (row < 3) {
        if (utf8CharCount(buf) < maxLen) buf += keyAt(lay, row, col);
      } else {
        if (col == 0) lay = (lay + 1) % LAYOUT_COUNT;
        else if (col == 1) { if (utf8CharCount(buf) < maxLen) buf += " "; }
        else if (col == 2) utf8PopBack(buf);
        else if (col == 3) { if (maskInput) hideChars = !hideChars; else buf = ""; }
        else if (col == 4) { inputWaitRelease(); return false; } // Экранная кнопка ОТМЕНА!
        else if (col == 5) { outText = buf; inputWaitRelease(); return true; }
      }
    }
    delay(12);
  }
}
