#include <cstdio>
#include <random>
#include "../src/portal_math.hpp"
#include "../src/glow.hpp"
using namespace portal;
static int bad, done;
#define CHECK(c) do { done++; if (!(c)) { if (bad++ < 20) printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool near_(V3 a, V3 b, float e = 2e-3f) { return len(a - b) < e; }
static bool proper(const Frame &f) {
  return std::fabs(len(f.right) - 1) < 1e-4f && std::fabs(len(f.normal) - 1) < 1e-4f && std::fabs(len(f.up) - 1) < 1e-4f && std::fabs(dot(f.right, f.normal)) < 1e-4f &&
         std::fabs(dot(f.right, f.up)) < 1e-4f && len(cross(f.right, f.normal) - f.up) < 1e-3f; }
int main() {
  std::mt19937 g(7); std::uniform_real_distribution<float> u(-1, 1); auto rnd = [&](float s) { return V3{u(g) * s, u(g) * s, u(g) * s}; };
  const V3 up{0, 0, 1}, faces[] = {{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}; // walls, floor, ceiling
  for (int i = 0; i < 60000; i++) {
    const V3 na = i < 25 ? faces[i % 5] : rnd(1), nb = i < 25 ? faces[i / 5] : rnd(1);
    Portal a{frameOn(rnd(500), na, i % 2 ? up : rnd(1))}, b{frameOn(rnd(500), nb, i % 3 ? up : rnd(1))};
    CHECK(proper(a.f) && proper(b.f));
    const Frame cam = frameOn(a.f.at + rnd(10), rnd(1), up), out = through(a, b, cam), back = through(b, a, out);
    CHECK(proper(out));                                                    // stays a rotation: no inside-out picture
    CHECK(near_(back.at, cam.at) && near_(back.normal, cam.normal) && near_(back.up, cam.up)); // there and back
    CHECK(std::fabs(side(b, out.at) + side(a, cam.at)) < 2e-3f);           // in front of one = behind the other
    CHECK(near_(through(a, b, -a.f.normal), b.f.normal));                  // straight in = straight out
    const V3 v = rnd(60), w = rnd(9), t = through(a, b, v);
    CHECK(std::fabs(len(t) - len(v)) < 1e-3f);                             // speed kept
    CHECK(near_(through(a, b, cross(w, v)), cross(through(a, b, w), t), 2e-2f)); // spin turns as an axial vector
    V3 ca[4], cb[4]; corners(a, ca); corners(b, cb);
    for (int k = 0; k < 4; k++) CHECK(near_(throughAt(a, b, ca[k]), cb[k ^ 1])); // edges meet edges, left on left
    CHECK(dot(cross(ca[1] - ca[0], ca[3] - ca[0]), a.f.normal) > 0);
    // parallax: a point beyond b, as the camera sees it in a, lies on the straight line through the opening
    const V3 beyond = b.f.at + b.f.normal * (1 + 20 * std::fabs(u(g))) + b.f.right * (5 * u(g)), seen = throughAt(b, a, beyond);
    CHECK(near_(unit(through(a, b, seen - cam.at)), unit(beyond - out.at), 2e-3f) || len(beyond - out.at) < 0.5f);
    // crossing: any speed, front to back only
    const V3 hit = a.f.at + a.f.right * (a.halfW * 0.98f * u(g)) + a.f.up * (a.halfH * 0.98f * u(g)); const float far_ = 0.05f + 300 * std::fabs(u(g));
    const V3 p = hit + a.f.normal * far_, q = hit - a.f.normal * far_; float at = 0;
    CHECK(crosses(a, p, q, &at) && std::fabs(at - 0.5f) < 1e-2f); CHECK(!crosses(a, q, p)); CHECK(!crosses(a, p, p));
    CHECK(!crosses(a, p + a.f.right * (a.halfW * 2.1f), q + a.f.right * (a.halfW * 2.1f)));
    CHECK(!crosses(b, throughAt(a, b, q), throughAt(a, b, q) + through(a, b, q - p) * 0.01f)); // comes out in front, does not fall back in
    const Plane c = planeOf(b); CHECK(dot(c.n, beyond) + c.d > 0); CHECK((dot(c.n, out.at) + c.d > 0) == (side(a, cam.at) < 0));
  }
  { Portal floor{frameOn({0, 0, 0}, {0, 0, 1}, {0, 1, 0})}, wall{frameOn({50, 0, 5}, {1, 0, 0}, up)}; const V3 v = through(floor, wall, V3{0, 0, -30});
    CHECK(near_(v, {30, 0, 0})); } // falling into a floor portal at 30 m/s leaves a wall at 30 m/s, level
  for (int i = 0; i < 20000; i++) { // the depth slope: right at every place on screen, whatever way the surface faces
    const Frame e = frameOn(rnd(20), unit(rnd(1) + V3{0, 0.01f, 0}), up); const View v{e.right, e.up, e.normal, e.at, 0.8f, 0.45f}; const V3 n = unit(rnd(1) + V3{0.01f, 0, 0}); const Portal p{frameOn(e.at + e.normal * (3 + 2 * u(g)) + e.right * u(g), n, std::fabs(n.z) < 0.7f ? up : V3{0, 1, 0})};
    const V3 q = p.f.at + p.f.right * (u(g) * p.halfW) + p.f.up * (u(g) * p.halfH) - v.at; const float z = dot(q, v.ahead); if (z < 0.3f || std::fabs(dot(q, p.f.normal)) < 0.1f) continue;
    const float sx = 0.5f + 0.5f * dot(q, v.right) / v.tanX / z, sy = 0.5f - 0.5f * dot(q, v.up) / v.tanY / z; const Slope s = slopeOf(v, p); const float d = s.x * sx + s.y * sy + s.c; CHECK(std::fabs(d / (0.05f * 1.01f / z) - 1) < 5e-3f); }
  for (int i = 0; i < 400; i++) { // the burning edge: every point sound, dark where it ends, at its true depth, and never the same twice
    const Frame e = frameOn(rnd(6), unit(rnd(1) + V3{0, 0.01f, 0}), up); const View v{e.right, e.up, e.normal, e.at, 0.8f, 0.45f}; const Portal p{frameOn(rnd(6), unit(rnd(1) + V3{0.01f, 0, 0}), up)}; bool good = true; int points = 0; unsigned sum[2] = {};
    for (int k = 0; k < 2; k++) glow(v, p, i & 1, 1000 * std::fabs(u(g)) + k * 0.1f, [&](const Vert *q, int n) { points += n; good &= n >= 4 && n <= STRIP + 2; for (int j = 0; j < n; j++) { good &= std::isfinite(q[j].x) && std::isfinite(q[j].y) && q[j].z > 0 && q[j].z < 0.7f && q[j].colour >> 24 == 255; sum[k] += q[j].colour & 0xFFFFFF; } });
    CHECK(good); CHECK(points == 0 || sum[0] != sum[1]); }
  { const Around a = around(1, 2, 1); CHECK(heat(a, 1, RING_AT[0], 2, 1) == 0 && heat(a, 1, RING_AT[RINGS - 1], 2, 1) == 0 && heat(a, 1, 1 + a.wobble, 2, 1) > 1.2f && (burn(0, 0) & 0xFFFFFF) == 0); }
  printf("%d checks, %d failed\n", done, bad); return bad != 0;
}
