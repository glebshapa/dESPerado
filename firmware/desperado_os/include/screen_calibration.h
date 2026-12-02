#pragma once
#include <stdint.h>

constexpr int SCREEN_W = 280;
constexpr int SCREEN_H = 240;

struct ScreenPoint {
  int16_t x;
  int16_t y;
};

struct ScreenCorners {
  // Верхний левый, верхний правый, нижний правый, нижний левый.
  ScreenPoint points[4] = {{0, 0}, {SCREEN_W - 1, 0},
                          {SCREEN_W - 1, SCREEN_H - 1}, {0, SCREEN_H - 1}};

  bool isDefault() const;
  bool isValid() const;
  bool move(int corner, int dx, int dy);
  ScreenCorners flipped() const;
};

class ScreenProjection {
public:
  explicit ScreenProjection(const ScreenCorners& corners);

  // Индекс ближайшего пикселя холста или -1 за пределами контура.
  int sourceIndex(int x, int y) const;

private:
  float u[3], v[3], w[3];
};
