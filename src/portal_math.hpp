// Portal coordinates. World: x east, y north, z up, metres. A portal's own axes: right, normal (out of the surface, towards
// who looks at it) and up, right-handed: right x normal = up. Going in at one portal comes out of the other turned half
// around its up axis, so (right, normal, up) becomes (-right, -normal, up). All of it is a turn and a move, never a mirror.
#pragma once
#include <cmath>
namespace portal {
struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) { const float l = len(a); return l > 1e-12f ? a * (1 / l) : V3{0, 0, 1}; }
inline bool finite(V3 a) { return std::isfinite(a.x + a.y + a.z); }

struct Frame { V3 right{1, 0, 0}, normal{0, 1, 0}, up{0, 0, 1}, at; };       // a pose: three axes and a place
struct Portal { Frame f; float halfW = 0.6f, halfH = 1.1f; };

// From a surface: its normal, and which way should be up on it (a wall: the world's up; a floor: where the shooter looks).
inline Frame frameOn(V3 at, V3 normal, V3 hint) {
  Frame f; f.at = at; f.normal = unit(normal);
  V3 up = hint - f.normal * dot(hint, f.normal);
  if (len(up) < 1e-3f) { const V3 other = std::fabs(f.normal.z) < 0.9f ? V3{0, 0, 1} : V3{0, 1, 0}; up = other - f.normal * dot(other, f.normal); }
  f.up = unit(up); f.right = cross(f.normal, f.up);
  return f;
}
// Directions: camera axes, surface normals, linear and angular velocity (a turn does not change an axial vector's sign).
inline V3 through(const Portal &a, const Portal &b, V3 v) {
  return b.f.right * -dot(v, a.f.right) + b.f.normal * -dot(v, a.f.normal) + b.f.up * dot(v, a.f.up) * (1.f);
}
inline float scale(const Portal &a, const Portal &b) { return b.halfH / a.halfH; }
// Places. Both portals of a pair have one size (the wheel changes both), so nothing grows or shrinks on the way.
inline V3 throughAt(const Portal &a, const Portal &b, V3 p) { return b.f.at + through(a, b, p - a.f.at); }
inline Frame through(const Portal &a, const Portal &b, const Frame &e) {
  return {through(a, b, e.right), through(a, b, e.normal), through(a, b, e.up), throughAt(a, b, e.at)};
}
inline float side(const Portal &a, V3 p) { return dot(p - a.f.at, a.f.normal); } // above 0: in front
// Did a point that went from p to q go in through the opening? t: how far along. Only from front to back.
inline bool crosses(const Portal &a, V3 p, V3 q, float *t = nullptr, float margin = 0) {
  const float s0 = side(a, p), s1 = side(a, q);
  if (!(s0 >= 0 && s1 < 0)) return false;
  const float k = s0 / (s0 - s1); const V3 hit = p + (q - p) * k - a.f.at;
  if (std::fabs(dot(hit, a.f.right)) > a.halfW + margin || std::fabs(dot(hit, a.f.up)) > a.halfH + margin) return false;
  if (t) *t = k;
  return true;
}
// Corners seen from the front: bottom left, bottom right, top right, top left (right points to the viewer's left).
inline void corners(const Portal &a, V3 out[4]) {
  const V3 r = a.f.right * a.halfW, u = a.f.up * a.halfH;
  out[0] = a.f.at + r - u; out[1] = a.f.at - r - u; out[2] = a.f.at - r + u; out[3] = a.f.at + r + u;
}
// The plane that hides what lies between the camera behind the exit and the exit itself: kept where n.p + d >= 0.
struct Plane { V3 n; float d; };
inline Plane planeOf(const Portal &a, V3 origin = {}) { return {a.f.normal, -dot(a.f.normal, a.f.at - origin)}; }
// Undo the game's mirror: its camera is the main one reflected about the mirror, with the right axis turned round.
inline V3 reflect(V3 v, V3 n) { return v - n * (2 * dot(v, n)); }

// What a camera sees: axes, place, and the tangents of half its angles. Screen: 0..1, left to right and top to bottom.
struct View { V3 right, up, ahead, at; float tanX = 1, tanY = 1; };
struct P2 { float x, y; };
// The part of an opening that is on screen, as a convex outline. Returns how many points (0: not seen, or seen from behind).
static const int MOST = 40; // points an outline can have: up to 32 of its own and what cutting it at the screen's edges adds
inline int cut(const View &v, const V3 *c, int n, P2 *out) {
  V3 a[MOST], b[MOST];
  for (int i = 0; i < n; i++) { const V3 d = c[i] - v.at; a[i] = {dot(d, v.right) / v.tanX, dot(d, v.up) / v.tanY, dot(d, v.ahead)}; }
  for (int k = 0; k < 5 && n; k++) { // near, left, right, bottom, top
    auto in = [k](V3 q) { return k == 0 ? q.z - 0.05f : k == 1 ? q.z + q.x : k == 2 ? q.z - q.x : k == 3 ? q.z + q.y : q.z - q.y; };
    int m = 0;
    for (int i = 0; i < n; i++) { const V3 q = a[i], w = a[(i + 1) % n]; const float s = in(q), t = in(w);
      if (s >= 0) b[m++] = q;
      if ((s >= 0) != (t >= 0)) b[m++] = q + (w - q) * (s / (s - t)); }
    n = m; for (int i = 0; i < n; i++) a[i] = b[i];
  }
  if (n < 3) return 0;
  float area = 0;
  for (int i = 0; i < n; i++) out[i] = {0.5f + 0.5f * a[i].x / a[i].z, 0.5f - 0.5f * a[i].y / a[i].z};
  for (int i = 0; i < n; i++) { const P2 q = out[i], w = out[(i + 1) % n]; area += q.x * w.y - w.x * q.y; }
  return std::fabs(area) > 1e-5f ? n : 0;
}
inline int outline(const View &v, const Portal &p, P2 out[12]) { if (side(p, v.at) < 0.02f) return 0; V3 c[4]; corners(p, c); return cut(v, c, 4, out); }
// The same for the round opening, grow times its size; its back only if asked for.
inline int oval(const View &v, const Portal &p, float grow, P2 out[MOST], bool back = false) {
  const float d = side(p, v.at); if (back ? std::fabs(d) < 0.02f : d < 0.02f) return 0;
  V3 c[32]; for (int i = 0; i < 32; i++) { const float t = i * 0.19634954f; c[i] = p.f.at + p.f.right * (std::cos(t) * p.halfW * grow) + p.f.up * (std::sin(t) * p.halfH * grow); }
  return cut(v, c, 32, out);
}
// The scene's depth is 0.05 m / distance (near 1, far 0). Over the screen that is a straight slope for any flat surface: x and y from 0 to 1.
// One in a hundred nearer than it is, so the wall a portal lies on never covers it.
struct Slope { float x = 0, y = 0, c = 1; };
inline Slope slopeOf(const View &v, const Portal &p) {
  const float b = dot(p.f.at - v.at, p.f.normal); if (std::fabs(b) < 1e-5f) return {};
  const float k = 0.05f * 1.01f / b; return {2 * v.tanX * dot(v.right, p.f.normal) * k, -2 * v.tanY * dot(v.up, p.f.normal) * k, (dot(v.ahead, p.f.normal) - v.tanX * dot(v.right, p.f.normal) + v.tanY * dot(v.up, p.f.normal)) * k};
}
// A picture taken from one place, shown from another: where what is now seen at s was on screen then, if it is this far behind the portal's surface.
inline bool backThen(const View &now, const View &then, const Portal &p, P2 s, P2 &out, float behind = 0) {
  const V3 ray = now.ahead + now.right * ((2 * s.x - 1) * now.tanX) + now.up * ((1 - 2 * s.y) * now.tanY); const float d = dot(p.f.normal, ray); if (std::fabs(d) < 1e-6f) return false;
  const float t = dot(p.f.normal, p.f.at - now.at) / d; if (t <= 0) return false; const V3 q = now.at + ray * (t + behind) - then.at; const float z = dot(q, then.ahead); if (z < 1e-3f) return false;
  out = {0.5f + 0.5f * dot(q, then.right) / then.tanX / z, 0.5f - 0.5f * dot(q, then.up) / then.tanY / z}; return true;
}
// Where a level line crosses an outline.
inline bool span(const P2 *o, int n, float y, float &l, float &r) {
  l = 2; r = -1;
  for (int i = 0; i < n; i++) { const P2 a = o[i], b = o[(i + 1) % n]; if ((a.y <= y) == (b.y <= y)) continue;
    const float x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y); if (x < l) l = x; if (x > r) r = x; }
  return r > l;
}
}
