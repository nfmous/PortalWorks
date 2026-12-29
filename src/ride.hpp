// The view on the way through. Whoever goes through a portal is moved at once; the camera is still on the other side. It is shown
// from there, looking through the portal, until it has come through itself, and meanwhile eases into the game's own camera.
#pragma once
#include "portal_math.hpp"
namespace ride {
using namespace portal;
struct Pose { V3 right{1, 0, 0}, ahead{0, 1, 0}, up{0, 0, 1}, at; };
inline Pose through(const Portal &a, const Portal &b, const Pose &p) { return {portal::through(a, b, p.right), portal::through(a, b, p.ahead), portal::through(a, b, p.up), throughAt(a, b, p.at)}; }
struct Quat { float w, x, y, z; };
inline Quat quatOf(const Pose &p) { // columns: right, ahead, up
  const float a = p.right.x, b = p.ahead.y, c = p.up.z, t = a + b + c; Quat q;
  if (t > 0) { const float s = std::sqrt(t + 1) * 2; q = {s / 4, (p.ahead.z - p.up.y) / s, (p.up.x - p.right.z) / s, (p.right.y - p.ahead.x) / s}; }
  else if (a > b && a > c) { const float s = std::sqrt(1 + a - b - c) * 2; q = {(p.ahead.z - p.up.y) / s, s / 4, (p.ahead.x + p.right.y) / s, (p.up.x + p.right.z) / s}; }
  else if (b > c) { const float s = std::sqrt(1 + b - a - c) * 2; q = {(p.up.x - p.right.z) / s, (p.ahead.x + p.right.y) / s, s / 4, (p.up.y + p.ahead.z) / s}; }
  else { const float s = std::sqrt(1 + c - a - b) * 2; q = {(p.right.y - p.ahead.x) / s, (p.up.x + p.right.z) / s, (p.up.y + p.ahead.z) / s, s / 4}; }
  return q;
}
inline Pose between(const Pose &a, const Pose &b, float k) { // only the turn
  Quat p = quatOf(a), q = quatOf(b); float d = p.w * q.w + p.x * q.x + p.y * q.y + p.z * q.z; if (d < 0) q = {-q.w, -q.x, -q.y, -q.z}, d = -d;
  float u = 1 - k, v = k; if (d < 0.9995f) { const float t = std::acos(d), s = std::sin(t); u = std::sin((1 - k) * t) / s; v = std::sin(k * t) / s; }
  Quat r{p.w * u + q.w * v, p.x * u + q.x * v, p.y * u + q.y * v, p.z * u + q.z * v}; const float l = 1 / std::sqrt(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z); r = {r.w * l, r.x * l, r.y * l, r.z * l};
  return {{1 - 2 * (r.y * r.y + r.z * r.z), 2 * (r.x * r.y + r.w * r.z), 2 * (r.x * r.z - r.w * r.y)}, {2 * (r.x * r.y - r.w * r.z), 1 - 2 * (r.x * r.x + r.z * r.z), 2 * (r.y * r.z + r.w * r.x)}, {2 * (r.x * r.z + r.w * r.y), 2 * (r.y * r.z - r.w * r.x), 1 - 2 * (r.x * r.x + r.y * r.y)}, {}};
}
inline V3 curve(V3 a, V3 va, V3 b, V3 vb, float s) { const float q = s * s, c = q * s; return a * (2 * c - 3 * q + 1) + va * (c - 2 * q + s) + b * (3 * q - 2 * c) + vb * (c - q); } // speeds: per whole way
inline float soft(float s) { return s <= 0 ? 0 : s >= 1 ? 1 : s * s * s * (s * (s * 6 - 15) + 10); }
inline V3 atMost(V3 v, float most) { const float l = len(v); return l > most ? v * (most / l) : v; }
// All places here are as if the other side went on behind the portal: a camera still to come through lies behind the exit, and is shown where that is in front of the entry.
struct Ride {
  bool on = false, had = false, mapped = false, close_ = false; Pose start, last; V3 off, body, before, after, speed, bodySpeed, began, gate, push, rel, relSpeed; Portal in, out; float first = 0, second = 0; bool passed = false; struct Leg { Portal in, out; V3 gate; } legs[8]; int more = 0; double since = 0, seen = 0;
  // The body went from q to at. Said right then, by whoever moved it.
  void cross(const Portal &from, const Portal &to, V3 q, V3 at, double now) {
    if (!had) return; const V3 d = at - to.f.at; float x = dot(d, to.f.right) / to.halfW, y = dot(d, to.f.up) / to.halfH; const float r = std::sqrt(x * x + y * y); if (r > 0.5f) x *= 0.5f / r, y *= 0.5f / r;
    const V3 door = to.f.at + to.f.right * (x * to.halfW) + to.f.up * (y * to.halfH); bodySpeed = portal::through(from, to, bodySpeed); before = q; after = at;
    if (on && !close_ && !passed) { // again before the camera has come through: it takes one after the other, faster
      if (more == 8) { for (int k = 0; k < 7; k++) legs[k] = legs[k + 1]; more = 7; } legs[more++] = {from, to, door}; body = at; start = last; fly(at, now); return; }
    const Pose p = through(from, to, last); speed = atMost(portal::through(from, to, speed), 12); start = p; off = portal::through(from, to, last.at - body) + (throughAt(from, to, q) - at); // where the body is put a little higher, the view doesn't jump along
    in = from; out = to; gate = door; on = true; since = now; passed = false; more = 0; close_ = len(off) < 1.5f; first = close_ ? 0.6f : 0; second = 0.6f; last = p; body = at; if (close_) { last.at = at + off; return; }
    fly(at, now);
  }
  // From start, at the speed it has, to the gate, and on to the next as long as there is one it is already past.
  void fly(V3 b, double now) {
    since = now; began = speed;
    for (;;) { if (side(out, start.at) <= -0.05f) break; if (!more) { passed = true; first = 0; rel = start.at - b; relSpeed = speed - bodySpeed; return; } next(); began = speed; }
    const float way = len(gate - start.at); float pace = 9; if (more) { pace = len(bodySpeed) * 1.4f; pace = pace < 14 ? 14 : pace > 28 ? 28 : pace; }
    first = (more ? 0.04f : 0.2f) + way / pace; if (first > 0.8f) first = 0.8f; push = atMost(unit(gate - start.at) * 0.5f + out.f.normal, 1) * atMost({way / first, 0, 0}, more ? pace : 9).x;
  }
  void next() { const Leg l = legs[0]; for (int k = 1; k < more; k++) legs[k - 1] = legs[k]; more--; start = through(l.in, l.out, start); speed = portal::through(l.in, l.out, speed); in = l.in; out = l.out; gate = l.gate; }
  // Each picture: the game's camera in, the one to show out. b: the body the camera follows. false: leave it as it is.
  bool show(Pose &cam, V3 b, const Portal *p, bool open, double now) {
    Pose c = cam; mapped = false; const float dt = (float)(now - seen); if (on && len(b - before) < len(b - after) && now - since < 0.25) b = after; // not moved yet in what is read here
    if (on && (!open || now < since || now - since > 8)) on = false;
    while (on && !close_ && !passed && more && now - since >= first) { const double then = since + first; start = last; start.at = gate; speed = push; next(); fly(b, then); }
    if (on) { const float t = (float)(now - since); V3 want = cam.at - b; const bool there = len(want) < 25; bool held = false;
      if (!close_ && there) { const float sb = side(out, b), sc = side(out, cam.at), least = sb < 0.2f ? sb : 0.2f; if (sc < least && sb > 0 && len(cam.at - out.f.at) < 12) { want = want * ((sb - least) / (sb - sc)); held = true; } } // in front of the wall it came out of, until the game's own is past it
      // or the game's camera hasn't come along yet
      if (close_) { const float s = soft(t / first); if (t >= first) on = false; else { c = between(start, there ? cam : start, s); c.at = b + off * (1 - s) + (there ? want : off) * s; } }
      else { const Pose end = there && !more ? cam : start; const float all = passed ? first + second : first + 0.6f; c = between(start, end, soft(t / all));
        if (!passed && t >= first) { passed = true; rel = gate - b; relSpeed = push - (dt > 0 && dt < 0.2f && len(b - body) < 5 ? (b - body) * (1 / dt) : bodySpeed); }
        if (!passed) { c.at = curve(start.at, began * first, gate, push * first, t / first); const float s = side(out, c.at); if (s > -0.02f) c.at = c.at - out.f.normal * (s + 0.02f); mapped = true; }
        else { const float s = (t - first) / second; if (s >= 1 && !held) on = false, c = cam; else { c.at = b + curve(rel, atMost(relSpeed, 14) * second, there ? want : rel, {}, s < 1 ? s : 1); const float d = side(out, c.at); if (d < 0.05f && round_(out, c.at, 3)) c.at = c.at + out.f.normal * (0.05f - d); } } } }
    if (had && dt > 1e-4f && dt < 0.2f) { if (len(c.at - last.at) < 3) speed = (c.at - last.at) * (1 / dt); if (len(b - body) < 3) bodySpeed = (b - body) * (1 / dt); }
    had = true; seen = now; last = c; body = b;
    if (mapped) c = through(out, in, c); else if (open && (!on || close_)) mapped = come(c, b, p);
    if (!on && !mapped) return false;
    cam = c; return true;
  }
  // As long as a portal lies between the body and the camera, the camera is on its other side.
  static bool come(Pose &c, V3 b, const Portal *p) {
    bool any = false; for (int go = 0; go < 4; go++) { int k = -1; float near_ = 2; for (int i = 0; i < 2; i++) { float t; if (portal::crosses(p[i], b, c.at, &t) && t < near_ && round_(p[i], b + (c.at - b) * t, 1.2f)) near_ = t, k = i; } if (k < 0) break;
      const V3 hit = b + (c.at - b) * near_; c = through(p[k], p[1 - k], c); b = throughAt(p[k], p[1 - k], hit) + p[1 - k].f.normal * 1e-3f; any = true; }
    return any;
  }
  static bool round_(const Portal &a, V3 q, float more) { const V3 d = q - a.f.at; const float x = dot(d, a.f.right) / a.halfW, y = dot(d, a.f.up) / a.halfH; return x * x + y * y <= more * more; }
};
}
