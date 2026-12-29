// Going through. Two parts: the surface inside the round opening doesn't push (opening), and whatever's middle
// passes the portal's plane there goes on from the other portal with its speed, turn and spin carried over (cross).
#pragma once
#include "portal_math.hpp"
#include <atomic>
#include <cstdint>
#include <cstring>
namespace pass {
using namespace portal;
// Is this contact the surface the portal lies on, inside the opening? The floor in front of a wall portal and everything
// beside the opening stay solid. deep: how far behind the surface still counts (thick walls, long cars).
inline bool opening(const Portal &p, V3 at, V3 way, float deep) {
  const V3 d = at - p.f.at; const float s = dot(d, p.f.normal); if (s > 0.12f || s < -deep) return false;
  const float x = dot(d, p.f.right) / p.halfW, y = dot(d, p.f.up) / p.halfH; if (x * x + y * y > 1) return false;
  if (s < -0.15f && (p.f.normal.z > 0.7f || std::fabs(way.z) < 0.7f)) return true; // already inside: nothing in the ground or the wall holds it, whichever way it pushes. A floor behind a wall stays
  return std::fabs(dot(way, p.f.normal)) > 0.5f;
}
// More room than the portal has, for one thing only: a contact point lies on the thing it touches, so it counts only inside that thing's own box.
struct Own { Portal p[2]; int out = -1, ghost = -1; float deep = 0.6f; V3 c, way[3], half; bool holds(V3 at) const { const V3 d = at - c; return std::fabs(dot(d, way[0])) < half.x && std::fabs(dot(d, way[1])) < half.y && std::fabs(dot(d, way[2])) < half.z; } };
// What is still behind the portal something comes out of isn't there yet: nothing in or behind that wall touches it, floors, beams and ledges included. The ground in front does.
inline bool behind(const Portal &p, V3 at, V3 way) { const float s = side(p, at); return p.f.normal.z <= 0.7f && s < 0.12f && (s < -0.1f || std::fabs(way.z) < 0.7f); }
// The same for a way out in the ground: until the last of it is up, the ground around the hole doesn't touch it either. Cars standing about do.
inline bool around(const Portal &p, V3 at) { return p.f.normal.z > 0.7f && side(p, at) < 0.2f; }
// It came out where another car or thing already is: those two don't touch until they are apart. The ground does.
inline bool passes(const Portal &p, V3 at, V3 way) { return p.f.normal.z > 0.7f ? side(p, at) > 0.2f : std::fabs(way.z) < 0.7f; }
static const int MOSTOWN = 24;
struct Holes { bool on = false; Portal p[2]; int n = 0; Own own[MOSTOWN]; };
// Read by the physics threads, written by the script thread.
static Holes holes_[8]; static std::atomic<int> holesAt{0}; static std::atomic<uint32_t> dropped{0};
inline void setHoles(const Holes &h) { const int k = (holesAt + 1) & 7; holes_[k] = h; holesAt = k; }
// A contact is two points, one on each of the two things. For something deep in the ground or a wall they lie metres apart, so either may be the one inside its box.
static std::atomic<bool> bothPoints{true}; // off: only the second one, and the ground around a hole pushes, as up to 0.22.0 (to compare)
inline bool ownDrops(const Own &o, V3 at, V3 way) { if (o.out >= 0 && (behind(o.p[o.out], at, way) || (bothPoints && around(o.p[o.out], at)))) return true; if (o.ghost >= 0 && passes(o.p[o.ghost], at, way)) return true; for (const Portal &p : o.p) if (opening(p, at, way, o.deep)) return true; return false; }
inline bool drops(V3 a, V3 b, V3 way) { const Holes &h = holes_[holesAt]; if (!h.on) return false; for (const Portal &p : h.p) if (opening(p, b, way, 0.6f)) { dropped++; return true; }
  for (int i = 0; i < h.n && i < MOSTOWN; i++) { const Own &o = h.own[i]; if (!o.holds(b) && !(bothPoints && o.holds(a))) continue; if (ownDrops(o, b, way) || (bothPoints && ownDrops(o, a, way))) { dropped++; return true; } } return false; }
inline bool drops(V3 at, V3 way) { return drops(at, at, way); }

// Turns as the game gives them: radians (this game's natives use no degrees), first around y, then x, then z (order 2). Columns: right, ahead, up.
struct Turn { V3 right{1, 0, 0}, ahead{0, 1, 0}, up{0, 0, 1}; };
inline Turn turnOf(V3 r) {
  const float cx = std::cos(r.x), sx = std::sin(r.x), cy = std::cos(r.y), sy = std::sin(r.y), cz = std::cos(r.z), sz = std::sin(r.z);
  return {{cz * cy - sz * sx * sy, sz * cy + cz * sx * sy, -cx * sy}, {-sz * cx, cz * cx, sx}, {cz * sy + sz * sx * cy, sz * sy - cz * sx * cy, cx * cy}};
}
inline V3 anglesOf(const Turn &t) {
  const float s = t.ahead.z > 1 ? 1 : t.ahead.z < -1 ? -1 : t.ahead.z;
  if (std::fabs(s) > 0.99999f) return {std::asin(s), 0, std::atan2(t.right.y, t.right.x)};
  return {std::asin(s), std::atan2(-t.right.z, t.up.z), std::atan2(-t.ahead.x, t.ahead.y)};
}
inline float headingOf(V3 ahead) { return std::atan2(-ahead.x, ahead.y); }

struct Size { float w = 1, h = 1; void hold(Size o) { if (o.w > w) w = o.w; if (o.h > h) h = o.h; } float most() const { return w > h ? w : h; } }; // how many times a portal's size
struct Id { uint64_t a = 0, b = 0; bool operator==(const Id &o) const { return a == o.a && b == o.b; } explicit operator bool() const { return a != 0; } };
enum Kind { PED, CAR, THING };
struct Body { Id id; int kind = 0; V3 was; bool had = false; bool falling = false, safe = false; V3 fall; float since = 0; float out = 0; bool waits = false, fast = false; V3 fly;
  V3 was_; V3 mid, half; bool sized = false, skip = false; // its box, from its own middle
  float asked = 0; int thrown = 0; // someone falling loose: how long ago it was asked for, how many more times they get their speed
  Size grow[2], chance; bool boxed = false; V3 boxAt, boxWay[3]; // the room it needs in each portal; what would let a thing lying there fall; where its box is
  int in = 0, leave = 0, sink = 0; float busy = 0, rests = 0, deep = 0, pace = 0, stuck = 0, idle = 0, rise = 0; bool lift = false;
  // Whoever goes in must come out (the user's rule). Before: in front of which portal, how long ago, how it moved. After: which way out, with what speed, how it was turned, since when.
  float front[2] = {9, 9}, touched[2] = {9, 9}; V3 ahead[2]; float due = 0, tried = 0; int tries = 0; Portal exit; V3 leaves, turned;
  // A car that has touched a portal and sits in a wall (the user's rule): how long it is still watched, the portal to leave by, where it sits, for how long, when to look again.
  float mark = 0, wall = 0, look = 0; int door = 0, back = 0; // back: how often it was put back on its way since it went through
  float off = 0, ghost = 0; int through = 0, crowd = 0, crowdThings = 0; float into = 0, tilt = 0; int inside = 0; V3 sits, lostAt, lostFrom, lostSpeed; float lostFor = 0, lostUp = 1; }; // the last four: for the log // the portal (1, 2) it is going into, coming out of, standing over
// What the crossing needs from the game.
struct Game {
  virtual int list(int kind, Id *out, int most) = 0;
  virtual bool place(Id, V3 &) = 0;       // false: gone
  virtual bool carried(Id, int kind) = 0; // sits in a car, hangs on something: goes where that goes
  virtual V3 speed(Id) = 0; virtual V3 spin(Id) = 0; virtual V3 angles(Id) = 0; virtual float heading(Id) = 0;
  virtual void put(Id, V3) = 0; virtual void setSpeed(Id, V3) = 0; virtual void setSpin(Id, V3) = 0; virtual void setAngles(Id, V3) = 0; virtual void setHeading(Id, float) = 0;
  virtual bool waits(Id, int set) { return false; } // stands still until the ground there is loaded: 0 or 1 to set, -1 to ask
  virtual void rest(Id, int kind) {} virtual void wake(Id, int kind) {} // a parked car sleeps on where it is put
  virtual bool size(Id, int kind, V3 &mid, V3 &half) { return false; } virtual void nudge(Id) {}
  virtual float floorAt(Id, V3 from, float down) { return -1e9f; } // height of the ground below
  virtual bool loosen(Id, float seconds) { return false; } virtual bool limp(Id) { return false; } // the game's own loose fall, arms and legs moving; is someone in one
  virtual bool clear(Id, V3 from, V3 to) { return true; } // nothing of the world between
  virtual void went(const Body &, int from, V3 at, V3 speed) = 0; virtual void saved(const Body &, const char *why, V3 at) {} virtual void goes(V3 from) {} // right before went: where it was
};
static const int MOSTBODIES = 160; inline float near_to(int kind) { return kind == CAR ? 26.f : 14.f; }
static const float PUSH = 1.5f, LEAST = 5; // m/s: what a car gets on top on its way out, and the least it leaves with
static const float WATCHED = 20, PATIENCE = 2, SITS = 0.6f; // s a car is watched after it touched a portal, s it may sit in a wall, m it may shake about meanwhile
static const float CREEP = 0.25f, WIDEST = 20, STEPS = 1.2f; // m/s from which something counts as on its way in; metres, half an opening at most. The portal itself always looks as it was placed (the user's rule)
// Who is half in a portal: it is to be seen at the other one too. who[0] is the thing itself, the rest sits in it or hangs on it.
struct Half { Id who[8]; int n = 0, k = 0; bool after = true; V3 at; }; // k: the portal it is at; after: still to be shown once its middle is through
struct Crossing {
  // How far two turned boxes are into each other: 0 if apart, else the least way that parts them.
  static float overlap(V3 ca, V3 ha, const Turn &a, V3 cb, V3 hb, const Turn &b) {
    const V3 A[3] = {a.right, a.ahead, a.up}, B[3] = {b.right, b.ahead, b.up}, d = cb - ca; const float x[3] = {ha.x, ha.y, ha.z}, y[3] = {hb.x, hb.y, hb.z}; float least = 1e9f;
    auto part = [&](V3 n) { const float l = len(n); if (l < 1e-3f) return false; n = n * (1 / l); float r = 0; for (int i = 0; i < 3; i++) r += x[i] * std::fabs(dot(A[i], n)) + y[i] * std::fabs(dot(B[i], n)); r -= std::fabs(dot(d, n)); if (r <= 0) return true; if (r < least) least = r; return false; };
    for (int i = 0; i < 3; i++) if (part(A[i]) || part(B[i])) return 0; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) if (part(cross(A[i], B[j]))) return 0; return least;
  }
  // For the log: what already stands where this one comes out.
  void crowded(Game &g, Body &o, V3 at, const Turn &t) { o.crowd = o.crowdThings = 0; o.into = 0; if (o.kind == PED || !o.sized) return; const V3 c = at + t.right * o.mid.x + t.ahead * o.mid.y + t.up * o.mid.z;
    for (int i = 0; i < n; i++) { const Body &r = bodies[i]; V3 q, m = r.mid, hf = r.half; if (r.id == o.id || r.kind == PED || !g.place(r.id, q) || len(q - at) > 14 || g.carried(r.id, r.kind)) continue; if (!r.sized && !g.size(r.id, r.kind, m, hf)) continue;
      const Turn u = turnOf(g.angles(r.id)); const float in = overlap(c, o.half, t, q + u.right * m.x + u.ahead * m.y + u.up * m.z, hf, u); if (in <= 0.02f) continue; (r.kind == CAR ? o.crowd : o.crowdThings)++; if (in > o.into) o.into = in; } }
  // Puts a car or a thing somewhere, turned. The game turns it about its middle of weight, not about the point its place is told by: turned last, it swings away from where it was put,
  // the longer it is the further. So it is turned first. off: how far from there it stands after all, for the log.
  static std::atomic<bool> &turnFirst() { static std::atomic<bool> f{true}; return f; }
  static void lay(Game &g, Body &o, V3 at, V3 angles) { const bool f = turnFirst(); g.wake(o.id, o.kind); if (!f) g.put(o.id, at); g.setAngles(o.id, angles); if (f) g.put(o.id, at); V3 q; o.off = g.place(o.id, q) ? len(q - at) : 0; }
  Body bodies[MOSTBODIES]; int n = 0, wait = 0; Portal p[2], had[2]; bool on = false; Size open; const Body *big = nullptr; // the most room anything has now, for the log
  // A thing's box as a portal sees it: its middle, and how far it reaches along the portal's normal, right and up.
  struct Seen { V3 c; float n, r, u, z; V3 e[3]; };
  static Seen seen(const Portal &a, const Body &o, const Turn &t, V3 q) {
    auto reach = [&](V3 d) { return std::fabs(dot(t.right, d)) * o.half.x + std::fabs(dot(t.ahead, d)) * o.half.y + std::fabs(dot(t.up, d)) * o.half.z; };
    return {q + t.right * o.mid.x + t.ahead * o.mid.y + t.up * o.mid.z, reach(a.f.normal), reach(a.f.right), reach(a.f.up), reach({0, 0, 1}), {t.right * o.half.x, t.ahead * o.half.y, t.up * o.half.z}};
  }
  // How much bigger the oval must be, each way, for the box to fit in it: long for a long thing, not a giant circle.
  static Size need(const Portal &a, const Seen &s, V3 c) {
    const V3 d = c - a.f.at; float w = a.halfW, h = a.halfH, x[8], y[8], worst = 0, top = 0;
    for (int i = 0; i < 8; i++) { const V3 q = d + s.e[0] * (i & 1 ? 1.f : -1.f) + s.e[1] * (i & 2 ? 1.f : -1.f) + s.e[2] * (i & 4 ? 1.f : -1.f); x[i] = std::fabs(dot(q, a.f.right)) * 1.05f; y[i] = std::fabs(dot(q, a.f.up)) * 1.05f; const float f = x[i] * x[i] / (w * w) + y[i] * y[i] / (h * h); if (f > worst) worst = f; if (y[i] > top) top = y[i]; }
    if (worst <= 1) return {};
    if (h < top / 0.8f) h = top / 0.8f; for (int i = 0; i < 8; i++) { const float across = x[i] / std::sqrt(1 - y[i] * y[i] / (h * h)); if (w < across) w = across; }
    if (w > WIDEST) w = a.halfW > WIDEST ? a.halfW : WIDEST; if (h > WIDEST) h = a.halfH > WIDEST ? a.halfH : WIDEST;
    return {w / a.halfW, h / a.halfH};
  }
  // The portal as this one finds it.
  Portal as(int k, const Body &o) const { Portal a = p[k]; a.halfW *= o.grow[k].w; a.halfH *= o.grow[k].h; return a; }
  // Whatever is about to go in, is on its way through or stands over a portal in the ground has room enough, wherever its way meets the portal.
  void room(Game &g, Body &o, float dt) {
    V3 q; o.grow[0] = o.grow[1] = o.chance = {}; o.boxed = false; o.sink = 0; if (o.skip || !o.had || !g.place(o.id, q) || !finite(q) || len(q - o.was) > 12) return;
    const V3 v = o.falling ? o.fall : (q - o.was) * (1 / dt); // moved by hand while falling: its places say nothing
    for (int k = 0; k < 2; k++) { const Portal &a = had[k]; const bool flat = a.f.normal.z > 0.7f, going = o.in == k + 1, leaving = o.leave == k + 1; const float vn = -dot(v, a.f.normal), s = side(a, q), wide = a.halfW > a.halfH ? a.halfW : a.halfH;
      const float reach = o.sized ? len(o.half) + len(o.mid) : o.kind == CAR ? 8.f : o.kind == THING ? 4.f : 1.2f, pathway = len(v) * 0.4f;
      if (!going && !leaving && (s > reach + pathway || s < -0.3f || len(q - a.f.at - a.f.normal * s) > reach + wide + pathway)) continue;
      if (!going && !leaving && !o.falling && vn < CREEP && !(flat && s < reach + 0.4f)) continue;
      if (!o.sized) { o.sized = true; if (o.kind == PED) o.mid = {}, o.half = {0.3f, 0.3f, 0.95f}; else if (g.carried(o.id, o.kind) || !g.size(o.id, o.kind, o.mid, o.half)) { o.skip = true; return; } }
      const Turn turn = o.kind == PED ? Turn{} : turnOf(g.angles(o.id)); const Seen b = seen(a, o, turn, q); o.boxed = true; o.boxAt = b.c; o.boxWay[0] = turn.right; o.boxWay[1] = turn.ahead; o.boxWay[2] = turn.up; const float gap = side(a, b.c) - b.n; o.deep = 2 * b.n + 1;
      if (leaving) { const V3 d = b.c - a.f.at; if (gap > 0.05f || std::fabs(dot(d, a.f.right)) > b.r + a.halfW || std::fabs(dot(d, a.f.up)) > b.u + a.halfH || (o.busy > 2.5f && s < -0.3f)) { o.leave = 0; if (o.lift) { o.lift = false; const V3 u = g.speed(o.id); const float left = o.pace * o.pace - 19.62f * b.n; g.setSpeed(o.id, u + a.f.normal * ((left > 0 ? std::sqrt(left) : 0) - dot(u, a.f.normal))); } } else o.grow[k].hold(need(a, b, b.c)); continue; }
      if (going && ((gap > 0.3f && vn <= 0) || gap > 1.5f || (o.busy > 2.5f && s < -0.3f))) { o.in = 0; g.rest(o.id, o.kind); continue; } // backed out again
      float t = vn > CREEP && gap > 0 ? gap / vn : 0; if (t > 0.4f) t = 0.4f; const V3 c = b.c + v * t, d = c - a.f.at; const float x = std::fabs(dot(d, a.f.right)), y = std::fabs(dot(d, a.f.up));
      const bool comes = vn > CREEP && gap < vn * 0.4f && x < b.r + 0.5f * a.halfW && y < b.u + 0.5f * a.halfH;
      const bool rests = flat && !o.safe && gap < 0.5f && ((x < b.r && y < b.u) || over(a, q) < 0.55f);
      if (!comes && !rests && !going && !(o.falling && flat)) continue;
      if (o.kind == THING && rests && !comes && !going) { if (o.rests == 0) g.nudge(o.id); o.rests = len(v) < 0.05f ? o.rests + dt : 0.001f; if (o.rests > 0.6f || len(o.half) > 6) { o.skip = true; continue; } o.chance.hold(need(a, b, b.c)); continue; } // bolted to the ground: part of the world
      o.grow[k].hold(need(a, b, going || rests ? b.c : c));
      if (o.kind != THING && (rests || (comes && flat && !o.safe && gap < 0.5f))) o.sink = k + 1;
      if (!going && comes && gap < 0.1f && o.kind != PED && !(flat && o.kind == CAR) && !g.carried(o.id, o.kind)) { o.in = k + 1; o.leave = 0; o.busy = o.stuck = o.idle = 0; o.pace = vn; g.wake(o.id, o.kind); }
    }
  }
  // It goes through at its own speed: no least speed, no pull, no push. Braking, stopping halfway and backing out are its own affair.
  // Only what the opening's edge takes from it all at once is given back, never more than it had. A car rising out of the ground isn't slowed by its weight until it is out.
  void keep(Game &g, Body &o, V3 &q, float dt) {
    const int k = (o.in ? o.in : o.leave) - 1; const V3 way = p[k].f.normal * (o.in ? -1.f : 1.f), v = g.speed(o.id); const float s = dot(v, way), went = dot(q - o.was, way); o.busy += dt;
    if (o.leave && o.kind == CAR && !o.lift && o.busy < 2.5f && std::fabs(p[k].f.normal.z) <= 0.7f && g.clear(o.id, q, q + way * (o.deep * 0.5f + 0.3f))) { // straight out of a wall at its speed, not sinking or turning until its tail is out, unless something real is in front
      V3 to = q; if (went < o.pace * dt * 0.9f) to = to + way * (o.pace * dt - went); if (to.z < o.was.z + way.z * o.pace * dt) to.z = o.was.z + way.z * o.pace * dt; if (len(to - q) > 1e-3f) { q = to; g.put(o.id, q); }
      const float up = v.z > way.z * o.pace ? v.z : way.z * o.pace; g.setSpeed(o.id, {way.x * o.pace, way.y * o.pace, up > 1.5f + way.z * o.pace ? 1.5f + way.z * o.pace : up}); g.setSpin(o.id, {}); o.stuck = o.idle = 0; return; }
    if (o.lift) { if (went < 0.5f * o.pace * dt) { q = q + way * (o.pace * dt - went); g.put(o.id, q); } g.setSpeed(o.id, v + way * (o.pace - s)); return; }
    const float sudden = 0.25f * o.pace > 36 * dt ? 0.25f * o.pace : 36 * dt; o.idle = s > CREEP && went < 0.5f * s * dt ? o.idle + dt : 0; const bool hit = o.pace > CREEP && (s < o.pace - sudden || o.idle > 0.05f); // one step in which nothing moves is nothing
    if (!hit || o.stuck > 1 || (!o.in && !g.clear(o.id, q, q + way * (o.deep * 0.5f)))) { o.pace = s; if (!hit) o.stuck = 0; return; } // or something real is in the way
    o.stuck += dt; if (went < 0.5f * o.pace * dt) { q = q + way * (o.pace * dt - went); g.put(o.id, q); } if (s < o.pace) g.setSpeed(o.id, v + way * (o.pace - s));
  }
  void look(Game &g) {
    Body kept[MOSTBODIES]; int m = 0; static Id ids[1024];
    for (int k = 0; k < n; k++) if (bodies[k].out > 0 || bodies[k].due > 0 || bodies[k].mark > 0) kept[m++] = bodies[k]; // still on its way: kept however far it is
    const int flying = m;
    for (int kind = 0; kind < 3; kind++) { const int c = g.list(kind, ids, 1024);
      for (int i = 0; i < c && m < MOSTBODIES; i++) { V3 q; if (!g.place(ids[i], q) || (len(q - p[0].f.at) > near_to(kind) && len(q - p[1].f.at) > near_to(kind))) continue;
        bool in = false; for (int k = 0; k < flying; k++) in = in || kept[k].id == ids[i]; if (in) continue;
        Body b; b.id = ids[i]; b.kind = kind; for (int k = 0; k < n; k++) if (bodies[k].id == b.id) b = bodies[k]; kept[m++] = b; } }
    std::memcpy((void *)bodies, (const void *)kept, sizeof(Body) * m); n = m;
  }
  void tick(Game &g, bool now, const Portal &a, const Portal &b, float dt = 1 / 60.f) {
    if (!now) { if (on) { on = false; for (int i = 0; i < n; i++) if (bodies[i].due > 0) { V3 q; if (g.place(bodies[i].id, q) && finite(q)) { bodies[i].due = 99; bodies[i].tried = 0; owed(g, bodies[i], q, dt); } } else if (bodies[i].mark > 0) { V3 q; if (g.place(bodies[i].id, q) && finite(q)) { bodies[i].look = 0; bodies[i].wall = PATIENCE; bodies[i].sits = q; freed(g, bodies[i], q, dt); } } // the portals are gone: whoever is still in one is put out of it now
      for (int i = 0; i < n; i++) if (bodies[i].out > 0 && bodies[i].waits) g.waits(bodies[i].id, 1); n = 0; open = {}; setHoles({}); } return; }
    if (!on || len(a.f.at - had[0].f.at) + len(b.f.at - had[1].f.at) > 1e-3f) {
      for (int k = 0; on && k < 2; k++) { const Portal &fresh = k ? b : a; if (len(fresh.f.at - had[k].f.at) < 1e-3f) continue; // moved while something was on its way in there (not one that has only just begun to sink): through at once, from where the portal was
        for (int i = 0; i < n; i++) { Body &o = bodies[i]; V3 q; if (!(o.in == k + 1 || (o.falling && o.fall.z < -2 && over(had[k], o.was) < 1.5f)) || o.out > 0 || !g.place(o.id, q) || !finite(q) || g.carried(o.id, o.kind)) continue; p[k] = had[k]; p[1 - k] = k ? a : b; g.saved(o, "was halfway in when the portal moved", q); o.was = send(g, o, k, q); o.had = true; } }
      int m = 0; for (int i = 0; i < n; i++) if (bodies[i].out > 0 || bodies[i].due > 0 || bodies[i].mark > 0) bodies[m++] = bodies[i]; n = m; wait = 0; }
    on = true; p[0] = had[0] = a; p[1] = had[1] = b;
    if (wait-- <= 0) { wait = 8; look(g); }
    open = {}; for (int i = 0; i < n; i++) { Body &o = bodies[i]; room(g, o, dt); for (const Size &s : o.grow) { if (s.most() > open.most()) big = &o; open.hold(s); } }
    Holes h; h.on = true; h.p[0] = a; h.p[1] = b;
    for (int i = 0; i < n; i++) { Body &o = bodies[i]; V3 q; if (!g.place(o.id, q) || !finite(q)) { if (o.due > 0) g.saved(o, "was taken away by the game before it was out", o.was); bodies[i--] = bodies[--n]; continue; }
      if (o.due > 0 && !g.carried(o.id, o.kind) && (owed(g, o, q, dt))) { o.was = q; o.had = true; continue; }
      if (o.kind == CAR && freed(g, o, q, dt)) { o.was = q; o.had = true; continue; }
      if (o.had && (o.in || o.leave) && !o.falling) keep(g, o, q, dt);
      if (o.rise > 0) climb(g, o, q, dt);
      if (o.out > 0) { o.out -= dt; if (o.out <= 0 && (o.in || o.leave || o.rise > 0)) o.out = 0.1f; if (o.rise > 0) {} else if (o.out <= 0) { if (o.waits) g.waits(o.id, 1); g.rest(o.id, o.kind); } else if (o.kind == PED && o.fast && !o.falling) fly(g, o, q, dt); else if (o.out > 4.7f && !o.falling && !o.safe && !o.leave) { const bool hangs = len(q - o.was) < 0.002f; o.fly.z -= 9.81f * dt; if (hangs && o.kind == PED && o.fly.z < 0 && g.floorAt(o.id, q, 1.1f) > -1e8f) o.fly.z = 0; if (hangs) { q = q + o.fly * dt; g.put(o.id, q); } if (hangs || o.fast) g.setSpeed(o.id, o.fly); } } // the first moments out of a portal the game would let it hang
      if (o.kind != THING && o.had && o.rise <= 0) drop(g, o, q, dt);
      const V3 was = o.was; const bool had = o.had; o.was = q; o.had = true; if (!had || len(q - was) > 12) continue;
      for (int k = 0; k < 2; k++) { const V3 n = p[k].f.normal; if (o.due > 0 && len(p[k].f.at - o.exit.f.at) < 1e-3f) continue; /* not out yet: no way back in */ const bool back = o.leave == k + 1; if (back && side(p[k], q) > -0.1f) continue; if (!crosses(as(k, o), back ? q + n * 0.2f : was, q, nullptr, 0.15f)) continue; if (g.carried(o.id, o.kind)) break; // halfway and rolling back: in again at its own speed, but only once it is well past the middle, or it would flip to and fro
        o.was_ = (q - was) * (1 / dt); o.was = send(g, o, k, q); break; }
      if (o.due <= 0 && !o.leave) { const int k = slipped(o, q, dt); if (k >= 0 && !g.carried(o.id, o.kind)) { const V3 v = o.ahead[k]; o.was_ = v; g.saved(o, "went in unseen", q); V3 in = q; const float s = side(p[k], q); in = in - p[k].f.normal * (s + 0.03f); o.was = send(g, o, k, in, &v); } }
      Size s = o.grow[0]; s.hold(o.grow[1]); s.hold(o.chance); const bool busy = o.in || o.leave || o.sink || o.falling;
      if (o.ghost > 0 && (o.ghost -= dt) > 0) { const int c = o.crowd, d = o.crowdThings; const float in = o.into; V3 at; if (g.place(o.id, at)) crowded(g, o, at, turnOf(g.angles(o.id))); if (!(o.crowd + o.crowdThings)) o.ghost = 0; o.crowd = c; o.crowdThings = d; o.into = in; } // still in it? What it came out into is kept for the log
      const bool ghost = o.ghost > 0 && bothPoints; if (!ghost && (!o.boxed || (s.most() <= 1 && !busy))) continue; if (h.n >= MOSTOWN) continue; // both ends at once: it may be out before the next look
      const V3 v = q - was; const float slack = (o.leave && bothPoints ? 0.5f : 0.15f) + (len(v) < 1 ? len(v) : 1.f); Own &x = h.own[h.n++]; x.out = o.leave - 1; x.ghost = ghost ? o.through : -1; x.deep = busy && o.deep > 0.6f ? o.deep : 0.6f; x.half = {o.half.x + slack, o.half.y + slack, o.half.z + slack};
      if ((o.leave && o.out > 4.99f) || (ghost && !o.boxed)) { V3 at; if (g.place(o.id, at)) { const Turn t = turnOf(g.angles(o.id)); x.c = at + t.right * o.mid.x + t.ahead * o.mid.y + t.up * o.mid.z; x.way[0] = t.right; x.way[1] = t.ahead; x.way[2] = t.up; } } else { x.c = o.boxAt; for (int e = 0; e < 3; e++) x.way[e] = o.boxWay[e]; }
      for (int k = 0; k < 2; k++) x.p[k] = p[k], x.p[k].halfW *= s.w, x.p[k].halfH *= s.h;
    }
    setHoles(h);
  }
  int halves(Game &g, Half *out, int most) {
    int m = 0; if (!on) return 0;
    for (int i = 0; i < n && m < most; i++) { Body &o = bodies[i]; V3 q; if (o.skip || !o.had || !g.place(o.id, q) || !finite(q)) continue;
      for (int k = 0; k < 2; k++) { const Portal &a = p[k]; const bool flat = std::fabs(a.f.normal.z) > 0.7f; const float s = side(a, q), wide = a.halfW > a.halfH ? a.halfW : a.halfH, reach = o.sized ? len(o.half) + len(o.mid) : o.kind == CAR ? 8.f : o.kind == THING ? 4.f : 1.2f;
        if (std::fabs(s) > reach || len(q - a.f.at - a.f.normal * s) > reach + wide) continue;
        if (o.kind != PED && !(o.in == k + 1 || o.leave == k + 1 || o.sink == k + 1 || o.falling)) continue; // only leaning on the wall there
        if (!o.sized) { if (o.kind != PED) continue; o.sized = true; o.mid = {}; o.half = {0.3f, 0.3f, 0.95f}; }
        const Turn t = o.kind == PED ? Turn{} : turnOf(g.angles(o.id)); const Seen b = seen(a, o, t, q); const float deep = side(a, b.c);
        if (std::fabs(deep) >= b.n + (o.kind == PED && !flat ? 0.15f : 0.f) || over(as(k, o), b.c - a.f.normal * deep) > 1.3f) continue;
        const bool up = o.kind != PED || through(a, p[1 - k], V3{0, 0, 1}).z > 0.8f; if (o.kind == PED && o.out > 0 && !up) continue; // people come out upright: what is left behind would lie across
        if (g.carried(o.id, o.kind)) break;
        Half &x = out[m++]; x = {}; x.who[0] = o.id; x.n = 1; x.k = k; x.after = up; x.at = q;
        for (int j = 0; j < n && x.n < 8; j++) { const Body &r = bodies[j]; V3 w; if (j == i || r.kind == CAR || !g.place(r.id, w)) continue; const V3 d = w - b.c; if (std::fabs(dot(d, t.right)) < o.half.x + 0.3f && std::fabs(dot(d, t.ahead)) < o.half.y + 0.3f && std::fabs(dot(d, t.up)) < o.half.z + 0.3f && g.carried(r.id, r.kind)) x.who[x.n++] = r.id; }
        break; } }
    return m;
  }
  // People don't keep a sideways speed in the air by themselves: flown by hand until something is in the way or the ground is near.
  void fly(Game &g, Body &o, V3 &q, float dt) {
    if (o.asked > 0) { o.asked += dt; if (g.limp(o.id)) { o.fly.z -= 9.81f * dt; g.setSpeed(o.id, o.fly); if (--o.thrown <= 0) o.fast = false, o.asked = 0; return; } if (o.asked > 0.6f) o.asked = 0; } // once loose, the game's own fall takes over with the speed they came out with
    o.fly.z -= 9.81f * dt; const V3 to = o.was + o.fly * dt; bool hole = false, wall = false; for (const Portal &h : p) if (std::fabs(side(h, to)) < 1.6f && over(h, to) < 1) (std::fabs(h.f.normal.z) > 0.7f ? hole : wall) = true;
    const bool lands = !hole && o.fly.z < 0 && !g.clear(o.id, to, to - V3{0, 0, 1.05f}); if (lands || (!hole && !wall && !g.clear(o.id, o.was, to + unit(o.fly) * 0.45f))) { o.fast = false; if (lands) o.fly.z = 0; // on their feet: only the speed along the ground is left
      g.setSpeed(o.id, o.fly); return; }
    q = to; g.put(o.id, q); g.setSpeed(o.id, o.fly);
  }
  // People are held up by the game's own look at the ground, not by contacts: over a portal in the ground they are let down by hand, as fast as things fall. Cars too: their wheels feel for the road by themselves.
  static float over(const Portal &p, V3 q) { const V3 d = q - p.f.at; const float x = dot(d, p.f.right) / p.halfW, y = dot(d, p.f.up) / p.halfH; return x * x + y * y; }
  // They keep their own way. Who falls or jumps is taken in where their way meets the opening; who comes along the ground keeps their speed and falls as things fall, no faster. Someone fast is through beyond the ring: the room goes with them.
  void drop(Game &g, Body &o, V3 &q, float dt) {
    if (o.falling) { o.since += dt; if (o.since > 1.5f) { o.falling = false; o.safe = true; return; } o.fall.z -= 9.81f * dt; q = o.was + o.fall * dt; g.put(o.id, q); g.setSpeed(o.id, o.fall); return; }
    int k = -1; V3 v; bool known = false, into = false;
    for (int i = 0; i < 2; i++) { const float s = side(p[i], q); if (p[i].f.normal.z <= 0.7f || s <= 0 || s >= (o.kind == CAR ? 0.5f * o.deep + 0.5f : 1.25f)) continue; const Portal a = as(i, o); if (over(a, q) > 40) continue;
      if (!known) v = g.speed(o.id), known = true; const bool down = v.z < -1.5f; V3 at = q; if (down) { const float t = (-std::sqrt(v.z * v.z + 19.62f * s) - v.z) / -9.81f; at = q + V3{v.x * t, v.y * t, -s}; }
      if (over(o.kind == CAR ? a : p[i], at) < (down ? 1.f : 1.2f)) k = i, into = down; }
    if (k < 0) { o.safe = false; return; } if (v.z > 0.5f) return; // still on the way up
    if (o.kind == PED && !o.safe && over(p[k], q) < 1 && g.limp(o.id)) { o.rests += dt; if (o.rests < 0.6f) return; } else if (o.kind == PED) o.rests = 0; // loose already: falls in without help, the opening doesn't hold them
    if (o.safe || (o.kind == CAR ? o.sink != k + 1 : !into && over(p[k], q) > 0.55f) || g.carried(o.id, o.kind)) return;
    o.falling = true; o.since = 0; o.fall = {v.x, v.y, v.z < 0 ? v.z : 0};
  }
  // Out of a portal in the ground: up at their own speed until their feet are out, then as fast as their weight would have left them.
  void climb(Game &g, Body &o, V3 &q, float dt) {
    const Portal *a = &p[0]; if (len(p[1].f.at - q) < len(a->f.at - q)) a = &p[1]; const V3 n = a->f.normal, along = o.fly - n * dot(o.fly, n);
    q = o.was + (along + n * o.rise) * dt; g.put(o.id, q); g.setSpeed(o.id, along + n * o.rise); if (side(*a, q) < 1 && n.z > 0.7f) return;
    const float left = o.rise * o.rise - 19.62f; o.rise = 0; g.setSpeed(o.id, along + n * (left > 0 ? std::sqrt(left) : 0));
  }
  // A car leaves the way the portal faces, as fast as it came and a little push on top (the user's rule): its speed is turned to there, and the car with it. One that drove onto a portal
  // in the ground comes out of a wall on its wheels, nose first (or tail first, if it went in backwards).
  static void face(const Portal &to, V3 came, const Turn &was, V3 &v, Turn &t, V3 &spin) {
    const float fast = len(v), pushed = fast + PUSH > LEAST ? fast + PUSH : LEAST; const V3 n = to.f.normal, d = fast < 0.5f ? n : v * (1 / fast), axis = cross(d, n); const float s = len(axis), c = dot(d, n);
    if (s > 1e-4f) { const V3 u = axis * (1 / s); auto turned = [&](V3 x) { return x * c + cross(u, x) * s + u * (dot(u, x) * (1 - c)); }; t = {turned(t.right), turned(t.ahead), turned(t.up)}; spin = turned(spin); } v = n * pushed;
    if (std::fabs(n.z) < 0.5f && was.up.z > 0.6f && t.up.z < was.up.z - 0.01f) { const V3 out = unit(V3{n.x, n.y, 0}); t.ahead = out * (dot(was.ahead, came) < 0 ? -1.f : 1.f); t.up = {0, 0, 1}; t.right = cross(t.ahead, t.up); spin = {}; }
  }
  // How far in front of the way out its middle must be before it counts as out.
  static float clearOf(const Portal &e, const Body &o) { if (o.kind == PED) return 0.1f; if (!o.sized) return 0.3f; const Turn t = turnOf(o.turned); return 0.9f * seen(e, o, t, {}).n; }
  // The start of a portal: right in front of it, clear of the ground. True: nothing is in the way there. at: for its place, not its box's middle.
  static bool startOf(Game &g, const Portal &e, const Body &o, const Turn &t, V3 &at) {
    const V3 n = e.f.normal; const float reach = o.kind == PED ? 0.35f : o.sized ? seen(e, o, t, {}).n : 0.5f; const V3 mid = o.kind == PED ? V3{} : t.right * o.mid.x + t.ahead * o.mid.y + t.up * o.mid.z, start = e.f.at + n * (reach + 0.25f); bool free_ = false; at = start;
    for (float up : {0.f, 1.2f, 2.5f}) { const V3 c = start + V3{0, 0, up}; if (g.clear(o.id, e.f.at + n * 0.15f + V3{0, 0, up}, c + n * reach)) { at = c; free_ = true; break; } }
    if (std::fabs(n.z) < 0.5f) { const float low = o.kind == PED ? 1.f : seen(e, o, t, {}).z, ground = g.floorAt(o.id, at, low + 3); if (ground > at.z - low) at.z = ground + low + 0.03f; }
    at = at - mid; return free_;
  }
  // Puts it there, turned and moving as it left (o.exit, o.turned, o.leaves), and watches it again until it is out.
  void start(Game &g, Body &o, V3 at, V3 v, const char *why) {
    if (!g.place(o.id, o.lostAt)) o.lostAt = {}; o.lostFrom = o.was; o.lostFor = o.due; o.lostSpeed = g.speed(o.id); if (o.kind != PED) o.lostUp = turnOf(g.angles(o.id)).up.z;
    if (o.kind == PED) g.put(o.id, at), g.setHeading(o.id, o.turned.z); else { lay(g, o, at, o.turned); g.setSpin(o.id, {}); }
    g.setSpeed(o.id, v); o.fly = v; o.fast = o.kind == PED && len(v) > 2.5f; o.falling = o.lift = false; o.in = o.leave = o.sink = 0; o.rise = o.busy = o.stuck = o.idle = o.wall = 0; o.out = 5; o.tries++; o.tried = o.tries < 10 ? 0.5f : 3; o.due = 1e-3f; g.saved(o, why, at);
  }
  // Watches each one until it is out. If it is behind the way out, or takes far too long: placed at the start of that portal, turned and moving as it was when it left. True: placed.
  bool owed(Game &g, Body &o, V3 &q, float dt) {
    if (o.due <= 0) return false; const Portal &e = o.exit; const V3 n = e.f.normal; const float s = side(e, q), need = clearOf(e, o), vn = dot(o.leaves, n); o.due += dt; if (o.tried > 0) o.tried -= dt;
    // Knocked off its way while still halfway out (the wall shoves it a metre or two back in one step): straight back to where it would be, so it is never seen to jump. If that doesn't help: the start of the portal, below.
    if (o.kind != PED && (o.leave || o.due < 0.4f) && !o.lift && o.had && o.back < 20) { const V3 u = o.kind == CAR ? o.leaves : o.leaves - V3{0, 0, 9.81f * o.due}, should = o.was + u * dt, off = q - should; if (dot(off, n) < -0.35f || len(off - n * dot(off, n)) > 0.6f + 0.05f * len(u)) {
      o.lostAt = q; o.lostFrom = o.was; o.lostFor = o.due; o.lostSpeed = g.speed(o.id); { const Turn a = turnOf(g.angles(o.id)), b = turnOf(o.turned); const float c = (dot(a.right, b.right) + dot(a.ahead, b.ahead) + dot(a.up, b.up) - 1) / 2; o.tilt = std::acos(c > 1 ? 1.f : c < -1 ? -1.f : c) * 57.3f; } if (o.back++ == 0) g.saved(o, "was knocked off its way and put back on it", should); q = should; lay(g, o, q, o.turned); g.setSpeed(o.id, u); g.setSpin(o.id, {}); return false; } }
    const bool beside = s > 0 && over(e, q) > 1.5f, thrown = beside && o.had && len(q - o.was) > 2 + 2 * len(o.leaves) * dt; // moved much further in one step than it could go
    if (!thrown && o.due > 0.15f && (s > need || (beside && (o.kind == PED || !o.sized || s > seen(e, o, turnOf(g.angles(o.id)), {}).n - 0.3f)))) { o.due = 0; return false; } // out, or gone off beside it with nothing left in the wall
    const float allowed = 1.5f + 1.5f * need / (vn > 0.3f ? vn : 0.3f); const bool lost = s < -0.35f || thrown; if ((!lost && (s > need || o.due < allowed)) || o.tried > 0) return false;
    V3 at; if (!startOf(g, e, o, o.kind == PED ? Turn{} : turnOf(o.turned), at) && o.due < allowed + 1) return false; // something stands right there: a moment to get out of the way, no more
    const float least = o.kind == CAR ? LEAST : 2; q = at; o.back = 99; start(g, o, at, vn < least ? o.leaves + n * (least - vn) : o.leaves, lost ? "was behind the way out" : "got stuck on the way out"); return true;
  }
  // Is part of a car in a wall? Across a portal's own surface near it, or something of the world inside its box: felt for along its length and width from both ends (a ray that starts in a wall may miss it).
  int walled(Game &g, const Body &o, V3 q) const { // 0: no, 1 and 2: across that portal's surface, 3: the world along it, 4: across it
    const Turn t = turnOf(g.angles(o.id)); int why = 0; for (const Portal &a : p) { why++; const Seen b = seen(a, o, t, q); const float s = side(a, b.c); const V3 d = b.c - a.f.at; if (s - b.n < -0.3f && s + b.n > 0.3f && std::fabs(dot(d, a.f.right)) < b.r + a.halfW && std::fabs(dot(d, a.f.up)) < b.u + a.halfH) return why; }
    const V3 c = q + t.right * o.mid.x + t.ahead * o.mid.y + t.up * o.mid.z; for (const V3 &r : {t.ahead * (o.half.y * 0.85f), t.right * (o.half.x * 0.85f)}) if (++why; std::fabs(r.z) < 0.5f && (!g.clear(o.id, c - r, c + r) || !g.clear(o.id, c + r, c - r))) return why; // not one that points down: a wreck on its side lies on the road, not in a wall
    return 0;
  }
  // A car that has touched a portal and has sat in a wall for two seconds is put out of one of the two: the one it was on its way to, or the other if that is blocked or didn't help. True: placed.
  bool freed(Game &g, Body &o, V3 &q, float dt) {
    if (!o.sized || o.skip) return false; if (o.in || o.sink || o.leave) o.mark = WATCHED, o.door = o.in ? 2 - o.in : o.sink ? 2 - o.sink : o.leave - 1; if (o.mark <= 0) return false; o.mark -= dt; if (o.mark <= 0) { o.tries = 0; o.wall = 0; return false; }
    if (len(q - o.sits) > SITS) { o.sits = q; o.wall = 0; return false; }
    if ((o.look -= dt) <= 0) o.look = 0.25f, o.inside = walled(g, o, q); if (!o.inside) { o.wall = 0; return false; }
    o.mark = WATCHED; if ((o.wall += dt) < PATIENCE || g.carried(o.id, o.kind)) return false;
    const V3 ahead_ = turnOf(g.angles(o.id)).ahead; V3 best; int door = -1; Turn way[2];
    for (int j = 0; j < 2; j++) { const int k = (o.door + o.tries + j) & 1; const V3 n = p[k].f.normal, flat = std::fabs(n.z) < 0.5f ? n : ahead_; Turn &t = way[k]; t.ahead = std::fabs(flat.x) + std::fabs(flat.y) > 0.05f ? unit(V3{flat.x, flat.y, 0}) : V3{0, 1, 0}; t.up = {0, 0, 1}; t.right = cross(t.ahead, t.up); V3 at; const bool free_ = startOf(g, p[k], o, t, at); if (door < 0 || free_) door = k, best = at; if (free_) break; }
    o.exit = p[door]; o.turned = anglesOf(way[door]); o.leaves = p[door].f.normal * LEAST; q = o.sits = best; start(g, o, best, o.leaves, "sat in a wall for 2 seconds"); return true;
  }
  // It went in somewhere the crossing itself didn't see (let go beside the oval, pulled down, thrown, the portal gone from under it): in front a moment ago, behind now. Which portal, or -1.
  int slipped(Body &o, V3 q, float dt) {
    int k_ = -1; for (int k = 0; k < 2; k++) { o.front[k] += dt; o.touched[k] += dt; if (o.in == k + 1 || o.falling || o.sink == k + 1) o.touched[k] = 0; const Portal &a = p[k]; const float s = side(a, q); const V3 d = q - a.f.at; const float more = o.touched[k] < 1 ? 0.3f + (o.sized ? 0.6f * len(o.half) : 0.f) : 0.f;
      const float x = dot(d, a.f.right) / (a.halfW + more), y = dot(d, a.f.up) / (a.halfH + more); if (x * x + y * y > 1) continue; const float far_ = o.sized ? len(o.half) + 1.5f : 2.5f; if (s > 0.02f && s < far_) { o.front[k] = 0; const V3 v = o.had ? (q - o.was) * (1 / dt) : V3{}; if (len(v) < 90 && dot(v, a.f.normal) < -CREEP) o.ahead[k] = v; else if (o.falling) o.ahead[k] = o.fall; } else if (s < -0.25f && o.front[k] < 1) k_ = k; }
    return k_;
  }
  V3 send(Game &g, Body &o, int k, V3 q, const V3 *kept = nullptr) {
    const Portal &from = p[k], &to = p[1 - k]; const V3 came = kept ? *kept : o.falling ? o.fall : g.speed(o.id); V3 v = through(from, to, came), at = throughAt(from, to, q); Turn t0, t; V3 w;
    if (o.kind != PED) { t0 = turnOf(g.angles(o.id)); t = {through(from, to, t0.right), through(from, to, t0.ahead), through(from, to, t0.up)}; w = through(from, to, g.spin(o.id)); if (o.kind == CAR) face(to, came, t0, v, t, w); }
    const float s = side(to, at); if (s < 0.03f) at = at + to.f.normal * (0.03f - s); // always just in front, so it doesn't go straight back in
    if (o.out <= 0) o.waits = g.waits(o.id, -1); g.waits(o.id, 0); o.out = 5; o.fly = v; o.fast = len(v) > 2.5f;
    if (o.kind != THING) { o.falling = false; o.safe = false; } o.lift = false; o.rise = o.stuck = o.idle = 0; const float vn = dot(v, to.f.normal);
    if (o.kind == PED) { if (to.f.normal.z > 0.7f) { if (vn < 4.6f) { o.safe = true; o.fast = false; o.rise = vn > 0.5f ? vn : 0.5f; } } // too slow to get their feet out against their weight: they rise at their own speed, may stand there and walk off
      const Turn t = turnOf({0, 0, g.heading(o.id)}); V3 d = through(from, to, t.ahead); if (d.x * d.x + d.y * d.y < 0.05f) d = through(from, to, t.up); if (d.x * d.x + d.y * d.y < 0.05f) d = t.ahead; // people stay upright
      g.put(o.id, at); g.setHeading(o.id, headingOf(d)); }
    else {
      Seen b = seen(to, o, t, at); o.deep = 2 * b.n + 1; o.in = 0; o.leave = 2 - k; o.busy = 0; o.pace = vn;
      if (std::fabs(to.f.normal.z) < 0.5f && o.sized) { V3 top = at + to.f.normal * 0.5f; if (top.z < to.f.at.z) top.z = to.f.at.z; const float low = b.c.z - b.z, ground = g.floorAt(o.id, top, top.z - low + 0.1f); if (ground > low) at.z += ground - low + 0.03f; } // not into the floor in front of the way out
      if (o.kind == CAR && to.f.normal.z > 0.7f && o.sized && vn * vn < 19.62f * (b.n + 0.1f)) { o.lift = o.safe = true; if (o.pace < 0.5f) o.pace = 0.5f; } // the same for a slow car
      crowded(g, o, at, t); o.ghost = o.crowd + o.crowdThings ? 1.f : 0.f; o.through = 1 - k; lay(g, o, at, anglesOf(t)); g.setSpin(o.id, w); }
    if (o.kind == PED && !o.safe) { // more than a few steps down, or thrown hard: a loose fall
      const V3 from_ = at + to.f.normal * 0.4f; const float ground = g.floorAt(o.id, from_, 100), high = ground < -1e8f ? 100 : from_.z - 0.95f - ground, up = v.z > 0 ? v.z * v.z / 19.62f : 0, fall = (high > 0 ? high : 0) + up;
      if (fall > STEPS || len(v) > 8) { const float t = (v.z > 0 ? v.z / 9.81f : 0) + std::sqrt(2 * fall / 9.81f); if (g.loosen(o.id, t)) o.asked = 0.001f, o.thrown = 4, o.fast = true; } }
    o.exit = to; o.leaves = v; o.turned = o.kind == PED ? V3{0, 0, g.heading(o.id)} : anglesOf(t); o.due = 1e-3f; o.tried = 0; o.tries = o.back = 0; for (int i = 0; i < 2; i++) o.front[i] = o.touched[i] = 9;
    g.setSpeed(o.id, v); g.goes(q); g.went(o, k, at, v); return at;
  }
};
}
