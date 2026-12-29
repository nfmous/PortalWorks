// The portal device in the player's hand and its simple effects. The model is an ordinary gun.obj + gun.mtl beside core.dll
// (metres, x right, y ahead, z up, 0 0 0 in the hand; materials with Ke glow in the portal's colour; groups claw* open, spin* turn).
// It is lit and sorted here, far to near, and handed over as strips of coloured points with the scene's depth, so whatever is nearer covers it.
#pragma once
#include "glow.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
namespace gun {
using namespace portal;
struct Paint { V3 kd{0.5f, 0.5f, 0.5f}; float ks = 0.2f, ns = 20; bool glows = false; };
struct Part { std::string name; V3 pivot, out; bool claw = false, spin = false; };
struct Face { int p[3]; V3 n[3]; int paint, part; };
struct Model { std::vector<V3> points; std::vector<Face> faces; std::vector<Paint> paints; std::vector<Part> parts; V3 muzzle{0, 0.3f, 0}, glow{0, 0.16f, 0}, axis; float length = 0.6f; };
static const size_t MOSTFACES = 20000;
// Reads what modelling programs write: v, f (any number of corners, a/b/c or a//c, counted from the end if negative), g/o, usemtl.
inline bool load(const char *folder, Model &m, std::string &why) {
  m = {}; why.clear(); std::map<std::string, int> known; char s[1024]; const std::string at = std::string(folder) + "\\gun.";
  if (FILE *f = std::fopen((at + "mtl").c_str(), "r")) { while (std::fgets(s, sizeof s, f)) { char n[256]; V3 c; float x; if (std::sscanf(s, " newmtl %255s", n) == 1) { known[n] = (int)m.paints.size(); m.paints.push_back({}); } else if (m.paints.empty()) continue; else if (std::sscanf(s, " Kd %f %f %f", &c.x, &c.y, &c.z) == 3) m.paints.back().kd = c; else if (std::sscanf(s, " Ks %f", &x) == 1) m.paints.back().ks = x; else if (std::sscanf(s, " Ns %f", &x) == 1) m.paints.back().ns = x < 1 ? 1 : x; else if (std::sscanf(s, " Ke %f %f %f", &c.x, &c.y, &c.z) == 3) m.paints.back().glows = c.x + c.y + c.z > 0.01f; } std::fclose(f); }
  FILE *f = std::fopen((at + "obj").c_str(), "r"); if (!f) { why = "there is no gun.obj"; return false; }
  int paint = -1, part = -1; bool most = false;
  while (std::fgets(s, sizeof s, f)) { V3 c; char n[256];
    if (std::sscanf(s, "v %f %f %f", &c.x, &c.y, &c.z) == 3) { if (!finite(c) || len(c) > 100) { why = "a point makes no sense"; std::fclose(f); return false; } m.points.push_back(c); }
    else if (std::sscanf(s, "usemtl %255s", n) == 1) { auto k = known.find(n); if (k == known.end()) { k = known.emplace(n, (int)m.paints.size()).first; m.paints.push_back({}); } paint = k->second; }
    else if ((s[0] == 'g' || s[0] == 'o') && std::sscanf(s + 1, " %255s", n) == 1) { for (char *q = n; *q; q++) *q = (char)std::tolower((unsigned char)*q); part = -1; for (size_t i = 0; i < m.parts.size(); i++) if (m.parts[i].name == n) part = (int)i; if (part < 0) { part = (int)m.parts.size(); Part q; q.name = n; q.claw = !std::strncmp(n, "claw", 4); q.spin = !std::strncmp(n, "spin", 4); m.parts.push_back(q); } }
    else if (s[0] == 'f' && s[1] == ' ') { int c_[64], k = 0; for (char *q = std::strtok(s + 1, " \t\r\n"); q && k < 64; q = std::strtok(nullptr, " \t\r\n")) { int i = std::atoi(q); i = i < 0 ? (int)m.points.size() + i : i - 1; if (i < 0 || i >= (int)m.points.size()) { why = "a face names a point that isn't there"; std::fclose(f); return false; } c_[k++] = i; }
      if (paint < 0) { paint = (int)m.paints.size(); m.paints.push_back({}); } if (part < 0) { part = (int)m.parts.size(); m.parts.push_back({"all"}); }
      for (int i = 1; i + 1 < k; i++) { if (m.faces.size() >= MOSTFACES) { most = true; break; } Face t{}; t.p[0] = c_[0]; t.p[1] = c_[i]; t.p[2] = c_[i + 1]; t.paint = paint; t.part = part; if (len(cross(m.points[t.p[1]] - m.points[t.p[0]], m.points[t.p[2]] - m.points[t.p[0]])) > 1e-10f) m.faces.push_back(t); } } }
  std::fclose(f); if (m.faces.empty()) { why = "gun.obj has no faces"; return false; } if (most) why = "only the first 20000 triangles are used";
  // Round where faces meet softly, sharp where they meet at more than 45 degrees.
  std::vector<std::vector<int>> around(m.points.size()); std::map<std::string, int> same; std::vector<int> as(m.points.size()); std::vector<V3> flat(m.faces.size());
  for (size_t i = 0; i < m.points.size(); i++) { char k[64]; std::snprintf(k, sizeof k, "%.4f %.4f %.4f", m.points[i].x, m.points[i].y, m.points[i].z); as[i] = same.emplace(k, (int)i).first->second; }
  for (size_t i = 0; i < m.faces.size(); i++) { const Face &t = m.faces[i]; flat[i] = cross(m.points[t.p[1]] - m.points[t.p[0]], m.points[t.p[2]] - m.points[t.p[0]]); for (int c : t.p) around[as[c]].push_back((int)i); }
  for (size_t i = 0; i < m.faces.size(); i++) for (int c = 0; c < 3; c++) { V3 n{}; const V3 own = unit(flat[i]); for (int o : around[as[m.faces[i].p[c]]]) if (m.faces[o].part == m.faces[i].part && dot(unit(flat[o]), own) > 0.7f) n = n + flat[o]; m.faces[i].n[c] = len(n) > 1e-12f ? unit(n) : own; }
  float back = 1e9f, front = -1e9f; for (const V3 &v : m.points) { if (v.y < back) back = v.y; if (v.y > front) front = v.y; } m.length = front - back; 
  V3 sum{}; int n = 0; for (size_t k = 0; k < m.parts.size(); k++) { Part &q = m.parts[k]; if (!q.claw) continue; float y = 1e9f; for (const Face &t : m.faces) if (t.part == (int)k) for (int c : t.p) if (m.points[c].y < y) y = m.points[c].y; V3 at{}; int k_ = 0; for (const Face &t : m.faces) if (t.part == (int)k) for (int c : t.p) if (m.points[c].y < y + 0.01f) at = at + m.points[c], k_++; if (k_) { q.pivot = at * (1.f / k_); m.axis = m.axis + q.pivot; n++; } }
  const int claws = n; n = 0; for (const Face &t : m.faces) if (m.paints[t.paint].glows && !m.parts[t.part].claw) for (int c : t.p) sum = sum + m.points[c], n++; if (n) m.glow = sum * (1.f / n);
  m.axis = claws ? m.axis * (1.f / claws) : m.glow; m.axis.y = 0; m.muzzle = m.axis + V3{0, back + m.length * 0.80f, 0}; // the barrel runs through the middle of the claws
  for (Part &q : m.parts) if (q.claw) { q.out = q.pivot - m.axis; q.out.y = 0; q.out = len(q.out) > 1e-4f ? unit(q.out) : V3{0, 0, 1}; } return true;
}
// Where it is and what state it is in, for one picture.
struct Look { bool on = false; V3 at, right{1, 0, 0}, ahead{0, 1, 0}, up{0, 0, 1}; float size = 1, open = 0.1f, spin = 0, light = 6, hot = 1; int who = 0; };
inline V3 place(const Look &l, V3 q) { return l.at + (l.right * q.x + l.ahead * q.y + l.up * q.z) * l.size; }
inline V3 colourOf(int who) { return who & 1 ? V3{1.0f, 0.36f, 0.05f} : V3{0.08f, 0.50f, 1.0f}; }
inline bool project(const View &v, V3 at, uint32_t c, Vert &o) { const V3 d = at - v.at; const float z = dot(d, v.ahead); if (!(z > 0.06f)) return false; o = {0.5f + 0.5f * dot(d, v.right) / v.tanX / z, 0.5f - 0.5f * dot(d, v.up) / v.tanY / z, 0.05f / z, c, 0, 0}; return std::fabs(o.x) < 40 && std::fabs(o.y) < 40; }
inline V3 spun(V3 q, float a) { const float c = std::cos(a), s = std::sin(a); return {q.x * c - q.z * s, q.y, q.x * s + q.z * c}; }
inline V3 bent(V3 q, V3 out, float a) { const float c = std::cos(a), s = std::sin(a), o = dot(q, out), y = q.y; const V3 rest = q - out * o - V3{0, y, 0}; return rest + out * (o * c + y * s) + V3{0, y * c - o * s, 0}; } // y towards out
static const int PIECE = 600; // points in one strip
// strip(points, how many): solid pieces. Colours are light divided by SCALE: the drawing side multiplies it back, times the light there is.
static const float SCALE = 2.0f;
// Which triangles can be seen at all: a small depth picture of just the gun. Sorting alone lets what lies close behind a surface show through it.
static const int GRID = 200;
template <class Key> void hidden(const Model &m, const std::vector<Vert> &seen, std::vector<Key> &order) {
  static std::vector<float> deep(GRID * GRID); static std::vector<int> whose(GRID * GRID); static std::vector<uint8_t> shows; float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  for (const Key &k : order) for (int c : m.faces[k.f].p) { const Vert &p = seen[c]; x0 = p.x < x0 ? p.x : x0; x1 = p.x > x1 ? p.x : x1; y0 = p.y < y0 ? p.y : y0; y1 = p.y > y1 ? p.y : y1; }
  if (x0 < -0.2f) x0 = -0.2f; if (y0 < -0.2f) y0 = -0.2f; if (x1 > 1.2f) x1 = 1.2f; if (y1 > 1.2f) y1 = 1.2f; if (!(x1 > x0 && y1 > y0)) { order.clear(); return; } const float sx = GRID / (x1 - x0), sy = GRID / (y1 - y0);
  std::fill(deep.begin(), deep.end(), 0.f); std::fill(whose.begin(), whose.end(), -1); shows.assign(order.size(), 0);
  for (size_t i = 0; i < order.size(); i++) { const Face &f = m.faces[order[i].f]; const Vert &a = seen[f.p[0]], &b = seen[f.p[1]], &c = seen[f.p[2]]; const float ax = (a.x - x0) * sx, ay = (a.y - y0) * sy, bx = (b.x - x0) * sx, by = (b.y - y0) * sy, cx = (c.x - x0) * sx, cy = (c.y - y0) * sy, area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay); if (std::fabs(area) < 1e-7f) continue;
    const float lx = std::floor((std::min)(ax, (std::min)(bx, cx))), hx = (std::max)(ax, (std::max)(bx, cx)), ly = std::floor((std::min)(ay, (std::min)(by, cy))), hy = (std::max)(ay, (std::max)(by, cy)); const int u0 = lx < 0 ? 0 : lx > GRID ? GRID : (int)lx, u1 = hx < 0 ? -1 : hx > GRID - 1 ? GRID - 1 : (int)hx, v0 = ly < 0 ? 0 : ly > GRID ? GRID : (int)ly, v1 = hy < 0 ? -1 : hy > GRID - 1 ? GRID - 1 : (int)hy;
    const float ua = (cy - ay) / area, ub = -(cx - ax) / area, wa = -(by - ay) / area, wb = (bx - ax) / area, slack = -1e-4f;
    for (int y = v0; y <= v1; y++) for (int x = u0; x <= u1; x++) { const float px = x + 0.5f - ax, py = y + 0.5f - ay, u = px * ua + py * ub, w = px * wa + py * wb; if (u < slack || w < slack || u + w > 1 - slack) continue; const float z = a.z + u * (b.z - a.z) + w * (c.z - a.z); float &d = deep[y * GRID + x]; if (z > d) d = z, whose[y * GRID + x] = (int)i; } }
  for (int w : whose) if (w >= 0) shows[w] = 1; size_t n = 0; for (size_t i = 0; i < order.size(); i++) if (shows[i]) order[n++] = order[i]; order.resize(n);
}
template <class Strip> int solid(const Model &m, const View &v, const Look &l, Strip strip) {
  if (!l.on || m.faces.empty()) return 0; static std::vector<V3> at, turned; static std::vector<Vert> seen; static std::vector<uint8_t> ok; struct Key { float far_; int f; }; static std::vector<Key> order; order.clear();
  const V3 key = unit({0.35f, -0.45f, 0.82f}), tint = colourOf(l.who); const float cs = std::cos(l.spin), sn = std::sin(l.spin); (void)cs; (void)sn;
  auto move = [&](V3 q, const Part &p, bool way) { if (p.claw) return way ? bent(q, p.out, l.open) : p.pivot + bent(q - p.pivot, p.out, l.open); if (p.spin) return way ? spun(q, l.spin) : m.axis + spun(q - m.axis, l.spin); return q; };
  auto world = [&](V3 q) { return l.right * q.x + l.ahead * q.y + l.up * q.z; };
  static std::vector<int> owner; if (owner.size() != m.points.size() || at.size() != m.points.size()) { at.resize(m.points.size()); seen.resize(m.points.size()); ok.resize(m.points.size()); owner.assign(m.points.size(), 0); }
  for (const Face &f : m.faces) for (int c : f.p) owner[c] = f.part;
  for (size_t i = 0; i < m.points.size(); i++) { at[i] = move(m.points[i], m.parts[owner[i]], false); ok[i] = project(v, place(l, at[i]), 0, seen[i]); }
  for (size_t i = 0; i < m.faces.size(); i++) { const Face &f = m.faces[i]; if (!ok[f.p[0]] || !ok[f.p[1]] || !ok[f.p[2]]) continue; const Vert &a = seen[f.p[0]], &b = seen[f.p[1]], &c = seen[f.p[2]];
    if ((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) >= 0) continue; // turned away
    order.push_back({a.z + b.z + c.z, (int)i}); }
  hidden(m, seen, order); std::sort(order.begin(), order.end(), [](const Key &a, const Key &b) { return a.far_ < b.far_ || (a.far_ == b.far_ && a.f < b.f); });
  static Vert out[PIECE + 8]; int n = 0, all = 0;
  for (const Key &k : order) { const Face &f = m.faces[k.f]; const Paint &p = m.paints[f.paint]; Vert c[3];
    for (int i = 0; i < 3; i++) { const V3 nw = world(move(f.n[i], m.parts[f.part], true)), q = at[f.p[i]], eye = unit(v.at - place(l, q)); const float day = dot(nw, key) > 0 ? dot(nw, key) : 0, sky = 0.42f + 0.30f * nw.z, facing = std::fabs(dot(nw, eye)), edge = (1 - facing) * (1 - facing) * (1 - facing);
      const V3 half = unit(key + eye); const float hd = dot(nw, half), shine = hd > 0 ? p.ks * std::pow(hd, p.ns) * (0.6f + p.ns * 0.02f) : 0, near_ = len(q - m.glow) / (0.16f * m.length), glow = 0.55f * l.hot / (1 + near_ * near_ * near_);
      // A little of the surroundings in it: sky above, street below, a bright band between.
      const V3 back = nw * (2 * dot(nw, eye)) - eye; const float mirror = p.ks * (0.12f + 0.5f * edge) * (back.z > 0 ? 0.55f + 0.35f * std::exp(-back.z * 5) : 0.16f + 0.3f * std::exp(back.z * 9));
      const float kd[3] = {p.kd.x, p.kd.y, p.kd.z}, col[3] = {tint.x, tint.y, tint.z}; uint32_t rgb = 0xFF000000u;
      for (int e = 0; e < 3; e++) { float x = p.glows ? (0.35f + 1.5f * col[e]) * (0.6f + 0.5f * l.hot) * (0.55f + 0.45f * facing) : kd[e] * (sky + 1.05f * day) + shine + mirror + (0.06f + kd[e]) * col[e] * glow; x /= SCALE; rgb |= (uint32_t)((x > 1 ? 1 : x) * 255 + 0.5f) << 8 * e; }
      c[i] = seen[f.p[i]]; c[i].colour = rgb; }
    if (n + 5 > PIECE) { strip(out, n); n = 0; } out[n++] = c[0]; out[n++] = c[0]; out[n++] = c[1]; out[n++] = c[2]; out[n++] = c[2]; all++; } // points on top of each other join the triangles
  if (n) strip(out, n); return all;
}
// ---- effects: light added to the picture ----
struct Shot { double t = -100; V3 from, to, n; int who = 0; bool hit = true; }; // hit: a portal opens there; else it goes out in a puff
static const float FASTEST = 160, BURST = 0.55f;
inline float flight(const Shot &s) { const float t = len(s.to - s.from) / FASTEST; return t < 0.04f ? 0.04f : t > 0.35f ? 0.35f : t; }
template <class Strip> struct Light { const View &v; Strip strip; Vert out[STRIP + 40]; int n = 0;
  void flush() { if (n >= 3) strip(out, n); n = 0; }
  static const int N = 28;
  // A round glow facing the eye. rays: how starry.
  void disc(V3 at, float r, float h, int who, float rays = 0, float turn = 0) { flush(); Vert mid; const float seed = std::floor(turn) * 0.37f; auto star = [&](int i) { return rays <= 0 ? 1.f : i & 1 ? 1 - rays * 0.8f : 1 + rays * 2 * hash(i % N * 1.7f + seed); }; if (!project(v, at, burn(h, who), mid)) return; Vert a, b; for (int i = 0; i <= N; i++) { const float t = i * 6.2831853f / N, far_ = r * star(i); const V3 d = v.right * std::cos(t) + v.up * std::sin(t); if (!project(v, at + d * far_, burn(0, who), a) || !project(v, at + d * (far_ * 0.42f), burn(h * 0.34f, who), b)) { flush(); return; } out[n++] = a; out[n++] = b; } flush();
    for (int i = 0; i <= N; i++) { const float t = i * 6.2831853f / N; const V3 d = v.right * std::cos(t) + v.up * std::sin(t); if (!project(v, at + d * (r * 0.42f * star(i)), burn(h * 0.34f, who), b)) { flush(); return; } out[n++] = b; out[n++] = mid; } flush(); }
  // A line of light, brightest down the middle, thin at both ends.
  template <class At, class Heat, class Wide> void line(int N, At at, Heat heat, Wide wide, int who) { Vert m[34], l[34], r[34]; if (N > 32) N = 32; for (int i = 0; i <= N; i++) { const float s = (float)i / N; const V3 q = at(s), d = at(s < 1 ? s + 0.02f : s) - at(s < 1 ? s : s - 0.02f); V3 w = cross(d, q - v.at); if (len(w) < 1e-9f) return; w = unit(w) * wide(s); if (!project(v, q, burn(heat(s), who), m[i]) || !project(v, q - w, burn(0, who), l[i]) || !project(v, q + w, burn(0, who), r[i])) return; }
    for (Vert *e : {l, r}) { flush(); for (int i = 0; i <= N; i++) out[n++] = e[i], out[n++] = m[i]; } flush(); }
};
template <class Strip> void light(const Model &m, const View &v, const Look &l, const Shot *shots, int count, double now, Strip strip) {
  static thread_local Vert keep[1]; (void)keep; Light<Strip> x{v, strip}; const float t = (float)std::fmod(now, 1000.0);
  if (l.on) { const V3 muzzle = place(l, m.muzzle); const float s = l.size * m.length / 0.6f;
    x.disc(place(l, m.glow), 0.085f * s, 0.30f * l.hot, l.who); x.disc(muzzle, (0.030f + 0.006f * std::sin(9 * t)) * s, 0.55f * l.hot, l.who, 0.25f, 3 * t);
    for (int j = 0; j < 3; j++) x.line(12, [&](float a) { const float w = 7.5f * t + j * 2.0943951f - a * 1.9f, r = (0.030f + 0.012f * std::sin(3 * t + j + 4 * a)) * s; return muzzle + l.right * (std::cos(w) * r) + l.up * (std::sin(w) * r) + l.ahead * (0.012f * std::sin(5 * t + 2 * j + 3 * a) * s); }, [&](float a) { return 0.9f * l.hot * std::sin(3.1415927f * a); }, [&](float a) { return 0.0035f * s * std::sin(3.1415927f * a); }, l.who); }
  for (int i = 0; i < count; i++) { const Shot &q = shots[i]; const float age = (float)(now - q.t), T = flight(q); if (age < 0 || age > T + BURST) continue; const V3 way = q.to - q.from; const float far_ = len(way); if (far_ < 0.05f) continue; const V3 d = way * (1 / far_), side_ = unit(cross(d, std::fabs(d.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0})), up = cross(side_, d);
    if (age < 0.12f) { const float k = 1 - age / 0.12f; x.disc(l.on ? place(l, m.muzzle) : q.from, 0.10f + 0.16f * (1 - k), 2.6f * k * k, q.who, 0.45f, i * 1.7f); }
    if (age < T + 0.10f) { const float head = age < T ? age / T : 1, fade = age < T ? 1 : 1 - (age - T) / 0.10f, tail = head - 5.5f / (far_ > 5.5f ? far_ : 5.5f); const float from = tail > 0 ? tail : 0;
      if (age < T) { const V3 at = q.from + way * head; const float near_ = len(at - v.at), r = 0.07f + 0.004f * near_; x.disc(at, r * 2.2f, 2.2f, q.who, 0.3f, 40 * t); }
      for (int j = 0; j < 2; j++) x.line(24, [&](float a) { const float s = from + (head - from) * a, w = s * far_ * 5 + j * 3.1415927f - 25 * t, r = 0.05f * std::sin(3.1415927f * a); return q.from + way * s + side_ * (std::cos(w) * r) + up * (std::sin(w) * r); }, [&](float a) { return 2.4f * a * a * fade; }, [&](float a) { return (0.018f + 0.0015f * len(q.from + way * (from + (head - from) * a) - v.at)) * std::sin(3.1415927f * (0.1f + 0.85f * a)); }, q.who); }
    const float b = age - T; if (b >= 0) { const float s = b / BURST, k = (1 - s) * (1 - s), big = q.hit ? 1.f : 0.35f; const V3 u = unit(cross(q.n, std::fabs(q.n.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0})), w = cross(u, q.n), at = q.to + q.n * 0.05f;
      if (b < 0.18f) x.disc(at + q.n * 0.05f, big * (0.35f + 2 * b), 2.4f * (1 - b / 0.18f), q.who, 0.35f, i * 2.1f);
      const float r = big * 1.5f * std::pow(s, 0.45f), wide = big * (0.10f * (1 - s) + 0.01f); const int N = 32; Vert a[3][N + 1]; bool good = true; for (int j = 0; j <= N && good; j++) { const float o = j * 6.2831853f / N; const V3 e = u * std::cos(o) + w * std::sin(o); good = project(v, at + e * (r > wide ? r - wide : 0), burn(0, q.who), a[0][j]) && project(v, at + e * r, burn(2 * k, q.who), a[1][j]) && project(v, at + e * (r + wide), burn(0, q.who), a[2][j]); }
      if (good) for (int e = 0; e < 2; e++) { x.flush(); for (int j = 0; j <= N; j++) x.out[x.n++] = a[e][j], x.out[x.n++] = a[e + 1][j]; x.flush(); }
      for (int j = 0; j < (q.hit ? 18 : 10); j++) { const float o = 6.2831853f * hash(j * 3.1f + (float)i), fast = big * (1.2f + 2.6f * hash(j * 1.3f)), rise = 0.4f + 1.8f * hash(j * 2.7f); auto path = [&](float z) { return at + (u * std::cos(o) + w * std::sin(o)) * (fast * z * (1 - 0.6f * z)) + q.n * (rise * z * big) - V3{0, 0, 2.5f * z * z}; };
        x.line(6, [&](float z) { const float back = b - 0.05f * (1 - z); return path(back > 0 ? back : 0); }, [&](float z) { return 2.6f * k * z; }, [&](float z) { return 0.012f * std::sin(3.1415927f * (0.05f + 0.9f * z)); }, q.who); } } }
  x.flush();
}
// How the device is held: it points where you look, as far as an arm can. Behind you it eases back to straight ahead, without a jump anywhere.
inline V3 aim(V3 body, V3 look) {
  body.z = 0; if (len(body) < 1e-3f || len(look) < 1e-3f) return {0, 1, 0}; body = unit(body); look = unit(look); const float most = 0.95f, pi = 3.14159265f, flat = std::sqrt(look.x * look.x + look.y * look.y); const V3 left{-body.y, body.x, 0};
  float yaw = flat > 1e-3f ? std::atan2(dot(look, left), dot(look, body)) : 0, a = std::fabs(yaw); if (a > most) yaw = (yaw < 0 ? -1 : 1) * most * (pi - a) / (pi - most); float pitch = std::atan2(look.z, flat); pitch = pitch > 1.1f ? 1.1f : pitch < -1.1f ? -1.1f : pitch;
  if (a > most) pitch *= (pi - a) / (pi - most); return (body * std::cos(yaw) + left * std::sin(yaw)) * std::cos(pitch) + V3{0, 0, std::sin(pitch)};
}
// The game's number for a bone name (written in capitals).
inline int bone(const char *n) { uint32_t h = 0; for (; *n; n++) { h = (h << 4) + (uint8_t)*n; const uint32_t g = h & 0xF0000000u; if (g) h ^= g >> 24; h &= ~g; } return (int)(h % 0xFE8F + 0x170); }
// The right arm: hand, forearm, upper arm. The game numbers its main bones either by fixed numbers or by name, so the set that makes a real arm is taken.
struct Arm { V3 palm, elbow, shoulder; int set = -1; };
template <class Has, class At> Arm arm(V3 body, Has has, At at) { static const int sets[2][3] = {{57005, 28252, 40269}, {bone("SKEL_R_HAND"), bone("SKEL_R_FOREARM"), bone("SKEL_R_UPPERARM")}};
  for (int s = 0; s < 2; s++) { if (!has(sets[s][0]) || !has(sets[s][1]) || !has(sets[s][2])) continue; const Arm a{at(sets[s][0]), at(sets[s][1]), at(sets[s][2]), s}; const float low = len(a.palm - a.elbow), high = len(a.elbow - a.shoulder); if (finite(a.palm) && finite(a.elbow) && finite(a.shoulder) && len(a.palm - body) < 1.6f && len(a.shoulder - body) < 1.6f && low > 0.12f && low < 0.45f && high > 0.12f && high < 0.5f) return a; }
  return {}; }
// Which way something held in the right hand points, from its bones: along the hand, its top towards the index finger. Without fingers: along the forearm.
struct Grip { V3 ahead{0, 1, 0}, up{0, 0, 1}; bool fingers = false; };
inline Grip grip(const Arm &a, V3 index, V3 middle, V3 little, V3 body) {
  Grip g; const V3 along = middle - a.palm, across = index - little; auto fits = [](float x) { return x > 0.02f && x < 0.25f; }; g.fingers = finite(along) && finite(across) && fits(len(along)) && fits(len(across));
  g.ahead = unit(g.fingers ? along : a.palm - a.elbow); V3 up = g.fingers ? across : std::fabs(g.ahead.z) > 0.7f ? body : V3{0, 0, 1}; up = up - g.ahead * dot(up, g.ahead); if (len(up) < 0.005f) { up = cross(g.ahead, std::fabs(g.ahead.x) < 0.7f ? V3{1, 0, 0} : V3{0, 1, 0}); } g.up = unit(up); return g;
}
// From one hold to another, k 0 to 1.
inline Grip mix(const Grip &a, const Grip &b, float k) { Grip g = b; const V3 d = a.ahead * (1 - k) + b.ahead * k; if (len(d) > 0.15f) g.ahead = unit(d); else g.ahead = k < 0.5f ? a.ahead : b.ahead; V3 u = a.up * (1 - k) + b.up * k; u = u - g.ahead * dot(u, g.ahead); if (len(u) < 0.05f) u = b.up - g.ahead * dot(b.up, g.ahead); if (len(u) < 0.05f) u = cross(g.ahead, std::fabs(g.ahead.x) < 0.7f ? V3{1, 0, 0} : V3{0, 1, 0}); g.up = unit(u); return g; }
inline uint32_t joaat(const char *s) { uint32_t h = 0; for (; *s; s++) { h += (uint8_t)std::tolower((unsigned char)*s); h += h << 10; h ^= h >> 6; } h += h << 3; h ^= h >> 11; return h + (h << 15); }
// Where it floats if no arm can be found: beside the shoulder, from the body's own place (its middle).
inline V3 beside(V3 ahead) { return ahead * 0.42f + V3{ahead.y, -ahead.x, 0} * 0.24f + V3{0, 0, 0.30f}; }
// The light there is, in the scene's own numbers: a guess from the hour, and less indoors. To be dialled in.
inline float daylight(float hour, float rise, float set, bool inside) {
  auto smooth = [](float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }; const float day = smooth((hour - rise + 0.7f) / 2) * smooth((set + 0.7f - hour) / 2), out = 0.25f * std::pow(9 / 0.25f, day); return inside ? (out < 1.2f ? out * 2 < 1.2f ? out * 2 : 1.2f : 1.2f) : out;
}
}
