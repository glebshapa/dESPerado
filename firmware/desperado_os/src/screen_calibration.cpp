#include "screen_calibration.h"

bool ScreenCorners::isDefault() const {
  const ScreenCorners full;
  for (int i = 0; i < 4; ++i) {
    if (points[i].x != full.points[i].x || points[i].y != full.points[i].y) return false;
  }
  return true;
}

bool ScreenCorners::isValid() const {
  const ScreenCorners full;
  for (int i = 0; i < 4; ++i) {
    const ScreenPoint& a = points[i];
    if (a.x < 0 || a.x >= SCREEN_W || a.y < 0 || a.y >= SCREEN_H) return false;
    // У каждого угла свой диапазон, чтобы рамка сохраняла читаемый размер.
    const int dx = a.x - full.points[i].x;
    const int dy = a.y - full.points[i].y;
    if (dx < -SCREEN_W / 4 || dx > SCREEN_W / 4 ||
        dy < -SCREEN_H / 4 || dy > SCREEN_H / 4) return false;

  }
  for (int i = 0; i < 4; ++i) {
    const ScreenPoint& a = points[i];
    const ScreenPoint& b = points[(i + 1) % 4];
    const ScreenPoint& c = points[(i + 2) % 4];
    if ((int32_t(b.x) - a.x) * (int32_t(c.y) - b.y) <=
        (int32_t(b.y) - a.y) * (int32_t(c.x) - b.x)) return false;
  }
  return true;
}

bool ScreenCorners::move(int corner, int dx, int dy) {
  ScreenCorners next = *this;
  next.points[corner].x += dx;
  next.points[corner].y += dy;
  if (!next.isValid()) return false;
  *this = next;
  return true;
}

ScreenCorners ScreenCorners::flipped() const {
  ScreenCorners result;
  for (int i = 0; i < 4; ++i) {
    const ScreenPoint& point = points[(i + 2) % 4];
    result.points[i] = {int16_t(SCREEN_W - 1 - point.x), int16_t(SCREEN_H - 1 - point.y)};
  }
  return result;
}

ScreenProjection::ScreenProjection(const ScreenCorners& corners) {
  const ScreenPoint* p = corners.points;
  const float dx1 = p[1].x - p[2].x, dx2 = p[3].x - p[2].x;
  const float dy1 = p[1].y - p[2].y, dy2 = p[3].y - p[2].y;
  const float dx3 = p[0].x - p[1].x + p[2].x - p[3].x;
  const float dy3 = p[0].y - p[1].y + p[2].y - p[3].y;
  const float det = dx1 * dy2 - dx2 * dy1;
  const float g = (dx3 * dy2 - dx2 * dy3) / det;
  const float h = (dx1 * dy3 - dx3 * dy1) / det;

  // Проекция единичного квадрата на контур. Обратная матрица нужна для TFT → холст.
  const float a = p[1].x * (1 + g) - p[0].x;
  const float b = p[3].x * (1 + h) - p[0].x;
  const float c = p[0].x;
  const float d = p[1].y * (1 + g) - p[0].y;
  const float e = p[3].y * (1 + h) - p[0].y;
  const float f = p[0].y;
  u[0] = e - f * h;  u[1] = c * h - b;  u[2] = b * f - c * e;
  v[0] = f * g - d;  v[1] = a - c * g;  v[2] = c * d - a * f;
  w[0] = d * h - e * g;  w[1] = b * g - a * h;  w[2] = a * e - b * d;
}

int ScreenProjection::sourceIndex(int x, int y) const {
  const float q = w[0] * x + w[1] * y + w[2];
  const float s = u[0] * x + u[1] * y + u[2];
  const float t = v[0] * x + v[1] * y + v[2];
  const float tolerance = q * 1e-5f; // Включаем пиксели ровно на границе проекции.
  if (q <= 0 || s < -tolerance || s > q + tolerance || t < -tolerance || t > q + tolerance) return -1;
  const float reciprocal = 1.f / q;
  const int sx = int(s * reciprocal * (SCREEN_W - 1) + 0.5f);
  const int sy = int(t * reciprocal * (SCREEN_H - 1) + 0.5f);
  return sy * SCREEN_W + sx;
}
