// The portals' burning edge: worked out anew for every picture, as strips of coloured points. No textures, nothing stored.
// A white-hot rope that shivers, flames of uneven length, spiral waves, comets racing both ways, shock rings, and sparks that leave the wall.
#pragma once
#include "portal_math.hpp"
#include <cstdint>
namespace portal {
struct Vert { float x, y, z; uint32_t colour; float u, v; }; // screen 0..1, depth as the scene has it (0.05 m / distance; a little nearer than the rim, or the two fight), lowest byte red
static const int STRIP = 160, RINGS = 28;
static const float RING_AT[RINGS] = {0.35f, 0.48f, 0.58f, 0.67f, 0.75f, 0.81f, 0.86f, 0.91f, 0.95f, 0.975f, 0.99f, 1.0f, 1.01f, 1.025f, 1.05f, 1.08f, 1.12f, 1.16f, 1.2f, 1.25f, 1.3f, 1.36f, 1.42f, 1.5f, 1.6f, 1.75f, 1.95f, 2.2f};
struct Around { float wobble, reach, comet, broad, sway; }; // what only depends on the angle
inline float fract(float x) { return x - std::floor(x); }
inline float hash(float n) { return fract(std::sin(n * 12.9898f + 4.1414f) * 43758.547f); }
inline Around around(float t, float time, float way) {
  const float a = t + 0.25f * std::sin(3 * t - 2.1f * time * way) + 0.15f * std::sin(7 * t + 3.3f * time);
  const float f = 0.5f + 0.25f * std::sin(5 * a + 2.7f * time) + 0.15f * std::sin(11 * a - 5.1f * time) + 0.1f * std::sin(23 * a + 9.3f * time);
  Around o; o.wobble = 0.018f * std::sin(6 * t + 4 * time) + 0.012f * std::sin(13 * t - 7 * time); o.reach = 0.10f + 0.95f * f * f * std::sqrt(f < 0 ? 0 : f); o.comet = o.broad = o.sway = 0;
  for (int j = 0; j < 5; j++) { const float w = j < 3 ? way : -way, speed = j < 3 ? 2.3f : 3.4f, behind = 6.2831853f * fract((w * (speed * time - t) + j * 2.0943951f + (j > 2 ? 0.7f : 0)) / 6.2831853f); 
    // Pointed in front, broadest a little behind, then ever thinner: never cut off straight.
    const float b = behind / 0.32f, start = behind < 0.22f ? behind / 0.22f : 1, bright = start * start * (3 - 2 * start) * std::exp(-behind * 1.9f), wide = std::pow(b * std::exp(1 - b), 0.7f); o.comet += bright; o.broad += bright * (0.012f + 0.085f * wide);
    o.sway += bright * 0.06f * std::sin(5.5f * behind + (5.0f + 0.9f * j) * time + 2.4f * j); } // each one snakes across the edge in its own time
  o.broad = o.comet > 1e-5f ? o.broad / o.comet : 0.012f; if (o.comet > 1e-5f) o.sway /= o.comet;
  return o;
}
// How bright: about 1 is full colour, more turns white.
inline float heat(const Around &a, float t, float r, float time, float way) {
  const float d = r - 1 - a.wobble, line = d / 0.026f, near_ = (d - a.sway) / a.broad, beat = fract(time / 1.5f), ring = (d - beat * 1.05f) / 0.07f;
  const float wave = 0.5f + 0.5f * std::sin(7 * t * way + 16 * std::log(r) - 7 * time), body = (d > 0 ? 1.0f * std::exp(-d * 1.6f / a.reach) : 0.6f * std::exp(d / 0.03f)) * (0.3f + 2.1f * wave * wave * wave * wave);
  float h = 1.7f * std::exp(-line * line) + body + 2.2f * a.comet * std::exp(-near_ * near_) + 1.3f * (1 - beat) * (1 - beat) * std::exp(-ring * ring);
  if (d < 0) { const float in = (r - RING_AT[0]) / (1 - RING_AT[0]); h += 0.42f * in * in * in * (0.75f + 0.25f * std::sin(5 * t * way - 9 * r + 3 * time)); } // the inner glow, over the view
  h *= 0.9f + 0.1f * std::sin(2.6f * time) + 0.08f * std::sin(31 * time) * std::sin(47 * time);
  float edge = r > 1 ? (RING_AT[RINGS - 1] - r) / 0.5f : (r - RING_AT[0]) / 0.3f; edge = edge < 0 ? 0 : edge > 1 ? 1 : edge; return h * edge * edge * (3 - 2 * edge);
}
inline uint32_t burn(float h, int who) { // blue or orange, white where it is hottest
  static const float C[2][3] = {{0.08f, 0.50f, 1.0f}, {1.0f, 0.36f, 0.05f}}; const float white = h > 0.9f ? (h - 0.9f) * 0.45f : 0; uint32_t c = 0xFF000000u;
  for (int i = 0; i < 3; i++) { const float v = 1 - std::exp(-(C[who & 1][i] * h * 1.1f + white)); c |= (uint32_t)(v * 255 + 0.5f) << 8 * i; } return c;
}
// Calls strip(points, how many) for each piece: a triangle strip of at most STRIP + 2 points.
template <class Strip> void glow(const View &v, const Portal &p, int who, float time, Strip strip) {
  const float away = len(p.f.at - v.at), way = who ? -1.f : 1.f, front = side(p, v.at) < 0 ? -1.f : 1.f, size = p.halfW > p.halfH ? p.halfW : p.halfH; const int N = away > 14 * size + 4 ? 80 : 160;
  static Around ar[161]; static float cs[161], sn[161]; static Vert grid[RINGS][161]; static bool ok[RINGS][161]; Vert out[STRIP + 2]; int n = 0;
  auto put = [&](V3 at, uint32_t c, Vert &o) { const V3 d = at - v.at; const float z = dot(d, v.ahead); if (!(z > 0.08f)) return false; o = {0.5f + 0.5f * dot(d, v.right) / v.tanX / z, 0.5f - 0.5f * dot(d, v.up) / v.tanY / z, 0.0518f / z, c, 0, 0}; return std::fabs(o.x) < 40 && std::fabs(o.y) < 40; };
  auto flush = [&] { if (n >= 4) strip(out, n); n = 0; };
  for (int i = 0; i <= N; i++) { const float t = (i % N) * 6.2831853f / N; ar[i] = around(t, time, way); cs[i] = std::cos(t); sn[i] = std::sin(t); }
  for (int k = 0; k < RINGS; k++) for (int i = 0; i <= N; i++) { const float r = RING_AT[k], t = (i % N) * 6.2831853f / N, lift = r > 1 ? (r - 1) * (0.1f + ar[i].reach * 0.5f) * size : 0; // the flames lean out of the wall
    ok[k][i] = put(p.f.at + p.f.right * (cs[i] * p.halfW * r) + p.f.up * (sn[i] * p.halfH * r) + p.f.normal * (front * lift), burn(heat(ar[i], t, r, time, way), who), grid[k][i]); }
  for (int k = 0; k + 1 < RINGS; k++) { for (int i = 0; i <= N; i++) { if (!ok[k][i] || !ok[k + 1][i]) { flush(); continue; } out[n++] = grid[k][i]; out[n++] = grid[k + 1][i]; if (n >= STRIP) { const Vert a = out[n - 2], b = out[n - 1]; flush(); out[n++] = a; out[n++] = b; } } flush(); }
  for (int j = 0; j < 90; j++) { // sparks: thrown along the edge, outwards and off the wall
    const float rate = 0.5f + 0.7f * hash(j + 0.3f), turn = time * rate + hash(j * 1.7f), life = fract(turn), seed = std::floor(turn) * 7.13f + j * 3.77f, a0 = 6.2831853f * hash(seed), far_ = 0.35f + 0.65f * hash(seed + 1), lift = hash(seed + 2), swing = 12 + 14 * hash(seed + 3), from = 6.2831853f * hash(seed + 4);
    auto at = [&](float l) { const float grow = l < 0.2f ? l * 5 : 1, a = a0 + way * 1.3f * l + 0.05f * grow * std::cos(swing * 0.7f * l + from), r = 1 + 1.2f * far_ * std::sqrt(l) + 0.07f * grow * std::sin(swing * l + from); return p.f.at + p.f.right * (std::cos(a) * p.halfW * r) + p.f.up * (std::sin(a) * p.halfH * r) + p.f.normal * (front * size * (lift * l * 0.9f + 0.05f * grow * (1 + std::sin(swing * 0.8f * l + 2 * from)))); };
    // A slim oval along the spark's own curved path: a point at each end, brightest down the middle, nothing at the edges.
    static const int L = 9; Vert mid[L], left[L], right[L]; bool good = true; const float h = 4.2f * (1 - life) * (1 - life) * (life < 0.08f ? life / 0.08f : 1), wide = (0.017f * size + 0.0016f * away) * (1 + 0.35f * std::sin((7 + 6 * lift) * time + from)); V3 along{};
    for (int i = 0; i < L && good; i++) { const float s = i / (L - 1.f), b = life - 0.1f * (1 - s), swell = std::sin(3.1415927f * s), c = swell * std::sqrt(swell < 0 ? 0 : swell); const V3 q = at(b > 0 ? b : 0), next = at((b > 0 ? b : 0) + 0.01f); along = next - q;
      V3 w = cross(along, q - v.at); if (len(w) < 1e-7f) { good = false; break; } w = unit(w) * (wide * c); good = put(q, burn(h * swell, who), mid[i]) && put(q - w, burn(0, who), left[i]) && put(q + w, burn(0, who), right[i]); }
    if (!good) continue;
    for (const Vert *edge : {left, right}) { if (n + 2 * L + 2 > STRIP) flush(); if (n) { out[n] = out[n - 1]; n++; out[n++] = edge[0]; } for (int i = 0; i < L; i++) out[n++] = edge[i], out[n++] = mid[i]; } }
  flush();
}
}
