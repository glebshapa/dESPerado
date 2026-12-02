#pragma once
#include <stdint.h>

// Seven tetrominoes in their spawn orientation, one nibble per row.
struct Blocks {
  static constexpr int width = 10, height = 18;
  uint16_t rows[height]{};
  uint16_t shape = 0;
  int x = 3, y = 0, lines = 0;

  void spawn(int index) {
    constexpr uint16_t pieces[] = {0x00F0, 0x0066, 0x0072, 0x0036, 0x0063, 0x0071, 0x0074};
    shape = pieces[index];
    x = 3;
    y = 0;
  }
  static bool cell(uint16_t piece, int col, int row) {
    return piece & (1u << (4 * row + col));
  }
  bool fits(uint16_t piece, int left, int top) const {
    for (int r = 0; r < 4; ++r) {
      for (int c = 0; c < 4; ++c) {
        if (!cell(piece, c, r)) continue;
        int col = left + c, row = top + r;
        if (col < 0 || col >= width || row < 0 || row >= height || (rows[row] & (1u << col))) return false;
      }
    }
    return true;
  }
  bool move(int dx, int dy) {
    if (!fits(shape, x + dx, y + dy)) return false;
    x += dx;
    y += dy;
    return true;
  }
  void rotate() {
    if (shape == 0x0066) return;
    // Rotate around the centre of a 3x3 box, or 4x4 for the I piece.
    const int size = (shape == 0x00F0 || shape == 0x4444 || shape == 0x0F00 || shape == 0x2222) ? 4 : 3;
    uint16_t turned = 0;
    for (int r = 0; r < size; ++r)
      for (int c = 0; c < size; ++c)
        if (cell(shape, c, r)) turned |= 1u << (4 * c + size - 1 - r);
    const int offsets[] = {0, -1, 1, -2, 2};
    for (int dx : offsets) {
      if (fits(turned, x + dx, y)) {
        x += dx;
        shape = turned;
        return;
      }
    }
  }
  void lock() {
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 4; ++c)
        if (cell(shape, c, r)) rows[y + r] |= 1u << (x + c);
    int dest = height - 1;
    for (int src = height - 1; src >= 0; --src) {
      if (rows[src] == (1u << width) - 1) ++lines;
      else rows[dest--] = rows[src];
    }
    while (dest >= 0) rows[dest--] = 0;
  }
};
