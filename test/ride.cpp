// The view on the way through, picture by picture: it may only move a little, or go through a portal, never jump.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "../src/ride.hpp"
using namespace portal; using ride::Pose;
static int bad, all;
#define CHECK(...) do { all++; if (!(__VA_ARGS__)) { if (bad++ < 25) printf("FAIL  line %d: %.120s\n", __LINE__, #__VA_ARGS__); } } while (0)
static float turned(const Pose &a, const Pose &b) { const float c = (dot(a.right, b.right) + dot(a.ahead, b.ahead) + dot(a.up, b.up) - 1) / 2; return std::acos(c > 1 ? 1 : c < -1 ? -1 : c); }
static Pose look(V3 at, V3 to) { Pose p; p.at = at; p.ahead = unit(to - at); V3 r = cross(p.ahead, {0, 0, 1}); p.right = len(r) < 1e-3f ? V3{1, 0, 0} : unit(r); p.up = cross(p.right, p.ahead); return p; }
struct Seen { float step = 0, turn = 0; int through = 0, wall = 0; bool ends = false; };
// Someone goes from a, at v, through p[0], and on the other side with v carried along; the game's camera follows behind, there after `late` pictures.
static Seen go(const Portal *p, V3 a, V3 v, float back, float high, int fps, int late, bool stale, float lift) {
  ride::Ride r; Seen s; V3 b = a, trail = b; bool went = false; Pose shown; bool first = true; const float dt = 1.f / fps; double t = 1; int since = 0;
  for (int i = 0; i < fps * 8; i++, t += dt) {
    const V3 q = b; b = b + v * dt; V3 told = b; if (!went && side(p[0], b) < 0) { V3 at = throughAt(p[0], p[1], b) + p[1].f.normal * lift; r.cross(p[0], p[1], b, at, t); told = stale ? b : at; b = at; v = through(p[0], p[1], v); if (std::fabs(p[1].f.normal.z) > 0.7f) v = {1, 0, 0}; went = true; }
    if (went) since++; const V3 d = went && std::fabs(v.x) + std::fabs(v.y) < 0.3f ? V3{1, 0, 0} : unit(V3{v.x, v.y, 0}); if (!went || since > late) trail = b; const V3 dir = !went && std::fabs(v.x) + std::fabs(v.y) < 0.3f ? V3{0, 1, 0} : d;
    Pose cam = look(trail - dir * back + V3{0, 0, high}, trail + V3{0, 0, 0.6f}); const Pose game = cam; r.show(cam, told, p, true, t);
    CHECK(std::fabs(len(cam.right) - 1) < 1e-3f && std::fabs(dot(cam.right, cam.up)) < 1e-3f && len(cross(cam.right, cam.ahead) - cam.up) < 2e-3f);
    if (!first) { float best = len(cam.at - shown.at) + turned(cam, shown), m = len(cam.at - shown.at), w = turned(cam, shown); bool th = false; for (int k = 0; k < 2; k++) { const Pose x = through(p[k], p[1 - k], shown); const float n = len(cam.at - x.at) + turned(cam, x); if (n < best) best = n, m = len(cam.at - x.at), w = turned(cam, x), th = true; } if (th) s.through++; if (m > s.step) s.step = m; if (w > s.turn) s.turn = w; }
    { const int k = len(cam.at - p[0].f.at) < len(cam.at - p[1].f.at) ? 0 : 1; if (side(p[k], cam.at) < -0.03f && !(back < 1)) s.wall++; }
    shown = cam; first = false; if (i == fps * 8 - 1) s.ends = !r.on && len(cam.at - game.at) < 1e-3f; (void)q;
  }
  return s;
}
int main() {
  auto rnd = [](float a) { return a * (rand() / (float)RAND_MAX * 2 - 1); };
  for (int i = 0; i < 20000; i++) { Pose a = look({}, {rnd(1), rnd(1), rnd(1)}), b = look({}, {rnd(1), rnd(1), rnd(1)}); const float w = turned(a, b); CHECK(turned(ride::between(a, b, 0), a) < 2e-3f && turned(ride::between(a, b, 1), b) < 2e-3f); CHECK(std::fabs(turned(ride::between(a, b, 0.5f), a) - w / 2) < 4e-3f); }
  Portal wall; wall.f = frameOn({0, 0, 1.1f}, {0, 1, 0}, {0, 0, 1}); Portal side_; side_.f = frameOn({40, 3, 1.1f}, unit({1, 0.4f, 0}), {0, 0, 1}); Portal high = side_; high.f.at.z = 12; Portal ground; ground.f = frameOn({20, 0, 0}, {0, 0, 1}, {0, 1, 0});
  struct { const char *name; Portal a, b; V3 from, v; float lift; } way[] = {{"wall to wall", wall, side_, {0.1f, 3, 1}, {0, -1.6f, 0}, 0}, {"wall to high", wall, high, {-0.1f, 5, 1}, {0.05f, -4, 0}, 0}, {"wall to ground", wall, ground, {0, 3, 1}, {0, -1.6f, 0}, 1}, {"ground to wall", ground, side_, {20.1f, 0, 3}, {0, 0, -5}, 0}, {"at the edge", wall, side_, {0.45f, 3, 1}, {0, -1.6f, 0}, 0}};
  for (auto &w : way) for (int fps : {30, 60, 144}) for (int late : {0, 2}) for (bool stale : {false, true}) for (float back : {0.05f, 3.f, 6.f}) {
    Portal p[2] = {w.a, w.b}; const Seen s = go(p, w.from, w.v, back, back < 1 ? 0.65f : 1.f, fps, late, stale, w.lift); const float most = (back > 5 ? 27.f : 20.f) / fps + 0.02f, turnMost = 9.f / fps + 0.02f;
    if (s.step > most || s.turn > turnMost || !s.ends || s.wall || !s.through) { static int told; if (told++ < 14) printf("%s, %d a second, late %d %d, camera %.2f back: moves %.2f of %.2f, turns %.2f of %.2f, ends %d, through %d, in a wall %d\n", w.name, fps, late, stale, back, s.step, most, s.turn, turnMost, s.ends, s.through, s.wall); }
    CHECK(s.step <= most); CHECK(s.turn <= turnMost); CHECK(s.ends); CHECK(s.wall == 0); CHECK(s.through >= 1); }
  // Falling: out of a wall high up and down to the ground, or round and round, with a picture that takes long now and then
  Portal floor_; floor_.f = frameOn({0, 0, 0}, {0, 0, 1}, {0, 1, 0}); Portal roof; roof.f = frameOn({30, 0, 9}, {0, 0, -1}, {0, 1, 0}); Portal below = floor_; below.f.at = {30, 0, 0}; Portal up_ = side_; up_.f.at.z = 9;
  for (int loop = 0; loop < 2; loop++) for (int fps : {30, 40, 60, 144}) for (float back : {2.f, 3.f, 6.f}) for (int slow : {0, 1}) {
    Portal p[2] = {loop ? below : floor_, loop ? roof : up_}; ride::Ride r; V3 b = loop ? V3{30.1f, 0, 6} : V3{0.1f, 0, 3}, v; Pose shown; V3 lastBody; bool first = true; double t = 1; float worst = 0, age = 0, turn = 0; int crossed = 0, state = 0; V3 face{0, 1, 0}, trail = b;
    for (int i = 0; i < fps * 6; i++) { const float dt = (slow && i % 23 == 0 ? 2.5f : 1.f) / fps; t += dt; v.z -= 9.8f * dt; if (v.z < -18) v.z = -18; b = b + v * dt; if (!crossed || loop) { if (crossed < 6 && side(p[0], b) < 0 && b.z < 1) { const V3 at = throughAt(p[0], p[1], b); r.cross(p[0], p[1], b, at, t); b = at; v = portal::through(p[0], p[1], v); crossed++; if (!loop) face = unit(V3{v.x, v.y, 0}); trail = b; } }
      if (b.z < 0.95f && (!loop || crossed >= 6) && crossed) b.z = 0.95f, v = {}; trail = b; Pose cam = look(trail - face * back + V3{0, 0, 1}, trail + V3{0, 0, 0.6f}); r.show(cam, b, p, true, t);
      if (!first) { float m = len(cam.at - shown.at), w = turned(cam, shown); for (int k = 0; k < 2; k++) { const Pose x = through(p[k], p[1 - k], shown); const float n = len(cam.at - x.at); if (n < m) m = n, w = turned(cam, x); } const float each = m / dt; if (each > worst) worst = each, age = (float)(t - r.since), state = r.on + 2 * r.passed + 4 * r.mapped + 8 * r.close_; if (w / dt > turn) turn = w / dt; }
      shown = cam; first = false; }
    if (worst > 34 || turn > 10) printf("%s, %d a second, camera %.0f back, slow %d: %.1f m/s (%.2f s in, state %d), turns %.1f\n", loop ? "round and round" : "high wall", fps, back, slow, worst, age, state, turn);
    CHECK(worst <= 34); CHECK(turn <= 10); CHECK(crossed == (loop ? 6 : 1)); }
  // Away from portals nothing is touched
  { ride::Ride r; Portal p[2] = {wall, ground}; Pose c = look({5, 5, 2}, {5, 0, 1}); const Pose was = c; CHECK(!r.show(c, {5, 2, 1}, p, true, 1) && len(c.at - was.at) == 0); }
  printf("%d checks, %d failed\n", all, bad); return bad != 0;
}
