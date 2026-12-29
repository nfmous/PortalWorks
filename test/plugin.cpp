// The real plugin with a pretend game around it: the same calls in the same order as the game's own function makes them.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include "../src/portal_math.hpp"
#include "../src/vise.h"
using namespace portal;
static int bad;
#define CHECK(...) do { bool ok_ = (__VA_ARGS__); printf("%s  %.90s\n", ok_ ? "ok  " : "FAIL", #__VA_ARGS__); bad += !ok_; } while (0)
static uint8_t *img; static uint64_t size_; static const uint8_t *file; static vise_event_fn onSet; static std::map<uint64_t, void *> to; static bool wrong;
static alignas(16) float rec[64]; static bool shown; static Frame mainCam; static float sentM[16], sx, sy, sxBefore; static alignas(16) uint8_t phase[0x9960];
static float *consts() { return (float *)(img + 0x7658660 + 0x180); }
static void VISE_CALL log_(void *, vise_log_level_t, vise_str_view_t s) { printf("      %.*s\n", (int)s.len, s.data); }
// The plugin and the script only reach each other through event names: every name must stand in the real script, letter for letter.
static std::string script_; static int badNames, names; static void known(vise_str_view_t n) { names++; if (script_.find("\"" + std::string(n.data, n.len) + "\"") == std::string::npos) { if (!badNames++) printf("FAIL the script has no event \"%.*s\"\n", (int)n.len, n.data); } }
static vise_status_t VISE_CALL sub(void *, vise_str_view_t n, vise_event_fn f, void *, vise_handle_t *) { known(n); onSet = f; return VISE_OK; }
static std::string said; static vise_status_t VISE_CALL emit_(void *, vise_str_view_t n, vise_str_view_t p, uint32_t) { known(n); said.assign(p.data, p.len); return VISE_OK; }
static vise_status_t VISE_CALL target(void *, vise_target_image_info_v1 *i) { i->base_address = (uint64_t)img; i->image_size = size_; return VISE_OK; }
static float *gameRecord() { return rec; } static uint8_t gameActive() { return shown; }
static void gameMatrix(float *m) { memcpy(sentM, m, 64); } static void gameShear(uint8_t *, float x, float y) { sx = x; sy = y; }
static void gameShearBoth(uint8_t *, float x, float y, float px, float) { sx = x; sy = y; sxBefore = px; }
static void store(float *p, V3 v) { p[0] = v.x; p[1] = v.y; p[2] = v.z; }
static void gameUpdate(uint8_t *) {
  if (!((uint8_t(*)())to[0x5070890])()) return;
  float *r = ((float *(*)())to[0x50708C0])(); const V3 n{r[32], r[33], r[34]}, c{r[40], r[41], r[42]}, c1{r[44], r[45], r[46]}, c2{r[48], r[49], r[50]}; if (dot(cross(c - c1, c2 - c1), n) <= 0) { printf("FAIL corner order\n"); bad++; } alignas(32) float m[16] = {};
  store(m, -reflect(mainCam.right, n)); store(m + 4, reflect(mainCam.normal, n)); store(m + 8, reflect(mainCam.up, n)); store(m + 12, mainCam.at - n * (2 * dot(mainCam.at - c, n)));
  ((void (*)(float *))to[0x25E7500])(m); ((void (*)(uint8_t *, float, float))to[0x540F340])(phase + 0x20, 0.3f, 0.1f);
  ((void (*)(uint8_t *, float, float, float, float))to[0x2493170])(phase + 0x20, 0.3f, 0.1f, 0.25f, 0.2f);
  float *k = consts(); k[8] = -0.7f; k[9] = 0.6f; k[10] = 0.9f; k[11] = 0.2f;
}
static uint8_t gameOutdoors() { return 0; }
static V3 apex; static float cullPlanes[4][4]; // as 14329B720: a point is in view when it is below 0 for all four
static void gameCull(uint8_t *, uint8_t *out) { float *r = ((float *(*)())to[0x50708C0])(); const V3 n{r[56], r[57], r[58]}; apex = mainCam.at - n * (2 * (dot(n, mainCam.at) + r[59]));
  for (int i = 0; i < 4; i++) { const int k = (i + 1) % 4; const V3 a = V3{r[40 + 4 * i], r[41 + 4 * i], r[42 + 4 * i]} - apex, b = V3{r[40 + 4 * k], r[41 + 4 * k], r[42 + 4 * k]} - apex, q = unit(cross(a, b)); store(cullPlanes[i], q); cullPlanes[i][3] = -dot(q, apex); } r = ((float *(*)())to[0x50708C0])(); memcpy(out + 0x620, r + 56, 16); }
static bool inView(V3 p) { for (auto &q : cullPlanes) if (q[0] * p.x + q[1] * p.y + q[2] * p.z + q[3] > 0) return false; return true; }
static int sets; static void gameTargets(void *, uint32_t, uint8_t **, uint8_t *, uint64_t, uint64_t, uint64_t, uint64_t e) { sets += (int)e; } static uint8_t *&vpNow(); static bool ownVp; static void *gameCamera(uint8_t *v, uint8_t) { if (!ownVp) return v; void *was = vpNow(); vpNow() = v; return was; }
static thread_local uint8_t tls[0x2000]; extern "C" unsigned long _tls_index; static uint8_t *&vpNow() { return *(uint8_t **)(((uint8_t **)__readgsqword(0x58))[_tls_index] + 0x12B8); }
struct Drew { int n; uint8_t *thing[8]; uint8_t *vp; V3 at, ahead, was; }; static Drew drew[32]; static int drews; static uint8_t *seenVp;
static void gameThings(uint8_t *l, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t) { if (drews >= 32) return; Drew &d = drew[drews++]; d.n = *(int *)(l + 0x24); for (int i = 0; i < d.n && i < 8; i++) d.thing[i] = *(uint8_t **)(*(uint8_t **)(l + 0x28) + 0x20 * i); const float *c = (float *)(vpNow() + 0xC0), *b = (float *)(vpNow() + 0x1C0); d.vp = vpNow(); d.at = {c[12], c[13], c[14]}; d.ahead = -V3{c[8], c[9], c[10]}; d.was = {b[12], b[13], b[14]}; }
static void gameAim(uint8_t *vp, const float *n, const float *b) { memcpy(vp + 0xC0, n, 64); memcpy(vp + 0x1C0, b, 64); }
static void gameHandle(uint64_t e, uint64_t *h, int) { h[0] = e; h[1] = 7; }
static void jump(uint32_t at, void *f) { uint8_t c[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; memcpy(c + 2, &f, 8); memcpy(img + at, c, 12); DWORD o; VirtualProtect(img + at, 12, PAGE_EXECUTE_READWRITE, &o); }
static void gameScene(void *, uint32_t, uint32_t, uint32_t) {}
static float level_ = 0.75f, made_; static float *gameFactor(uint32_t) { return &level_; }
static std::map<uint64_t, void *> *to_; static void gameMake(uint32_t l) { made_ = *((float *(*)(uint32_t))(*to_)[0x7B4D50])(l); }
static void gameFinish(uint64_t, uint64_t, uint64_t, uint64_t) { const uint8_t w = img[0x76B9000]; img[0x76B9001] = w; img[0x76B9000] = 1 - w; } // writes one of its two pictures, then swaps
static int drawn; static void gameDraw(uint8_t *, uint32_t, uint32_t) { drawn++; }
static uint32_t &count() { return *(uint32_t *)(img + 0x92C76F0 + 0x7D08 + 0x7D00); } static float *strip(int i) { return (float *)(img + 0x92C76F0 + 0x7D08 + 0x50 * i); }
static void look() { uint8_t *vp = img + 0xA94BBB0 + 0x730; store((float *)(vp + 0xC0), mainCam.right); store((float *)(vp + 0xD0), mainCam.up); store((float *)(vp + 0xE0), -mainCam.normal); store((float *)(vp + 0xF0), mainCam.at); ((float *)(vp + 0x6F0))[0] = 0.8f; ((float *)(vp + 0x6F4))[0] = 0.45f; count() = 0; }
static int tidied = 0; static void gameTidy() { tidied++; }
static vise_status_t VISE_CALL hook(void *, const vise_hook_desc_v1 *d, vise_handle_t *) {
  if (memcmp(file + d->target_rva, d->expected, d->expected_len)) { wrong = true; printf("bytes differ at %llX\n", d->target_rva); return VISE_ERR_NOT_FOUND; }
  to[d->target_rva] = d->detour;
  *d->original = d->target_rva == 0xD31110 ? (void *)gameTidy : d->target_rva == 0x139BB0 || d->target_rva == 0x4FF4760 ? (void *)gameThings : d->target_rva == 0x50708C0 ? (void *)gameRecord : d->target_rva == 0x5070890 ? (void *)gameActive : d->target_rva == 0x25E7500 ? (void *)gameMatrix : d->target_rva == 0x540F340 ? (void *)gameShear : d->target_rva == 0x2493170 ? (void *)gameShearBoth : d->target_rva == 0x1336F70 ? (void *)gameUpdate : d->target_rva == 0xCDFF20 ? (void *)gameOutdoors : d->target_rva == 0x329B720 ? (void *)gameCull : d->target_rva == 0x52B8C20 ? (void *)gameTargets : d->target_rva == 0x1E9FF0 ? (void *)gameDraw : d->target_rva == 0x25EED00 ? (void *)gameFinish : d->target_rva == 0x7B4D50 ? (void *)gameFactor : d->target_rva == 0x4ADE10 ? (void *)gameScene : d->target_rva == 0x1EBC1E0 ? (void *)gameMake : (void *)gameCamera;
  return VISE_OK;
}
static void tell(const char *s) { onSet(nullptr, {"portalworks.set", 15}, {s, strlen(s)}); }
static bool near_(V3 a, V3 b, float e = 3e-3f) { return len(a - b) < e; }
int main(int, char **a) {
  if (FILE *q = fopen("package\\scripts\\PortalWorks.luau", "rb")) { char c[4096]; size_t k; while ((k = fread(c, 1, sizeof c, q)) > 0) script_.append(c, k); fclose(q); }
  HANDLE f = CreateFileA(a[2], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  HANDLE m = CreateFileMappingA(f, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr); file = (uint8_t *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
  if (!file) { puts("FAIL no game file"); return 1; }
  size_ = 0xB000000; img = (uint8_t *)VirtualAlloc(nullptr, size_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); *(uint32_t *)(img + 0xA210D10) = 1;
  vise_host_api_v1 h{}; h.size = sizeof h; h.abi_major = 1; h.abi_minor = 10; h.log = log_; h.emit_event = emit_; h.subscribe_event = sub; h.target_image = target; h.register_hook = hook;
  auto init = (vise_plugin_entry_fn)GetProcAddress(LoadLibraryA(a[1]), "vise_plugin_init"); vise_plugin_info_v1 info{};
  CHECK(init(&h, &info) == VISE_OK && !wrong && to.size() == 39);
  auto update = (void (*)(uint8_t *))to[0x1336F70]; auto record = (float *(*)())to[0x50708C0]; auto active = (uint8_t(*)())to[0x5070890];
  static uint8_t target[32], texture[0x60]; *(void **)(img + 0x76585E8) = target; *(void **)(img + 0x76B8FF0) = target; static uint8_t second[32], texture2[0x60]; *(void **)(img + 0x76B8FF8) = second; *(void **)(second + 8) = texture2; *(void **)(texture2 + 0x28) = texture2; *(void **)(target + 8) = texture; *(void **)(texture + 0x28) = texture; ((uint16_t *)texture)[0x1C] = 1280;
  *(float *)(img + 0xA02CF70) = 1.5f; *(float *)(img + 0xA02CF74) = 2.25f; *(float *)(img + 0xA02CF78) = 6; *(int16_t *)(img + 0xA02CF7C) = 3; *(int16_t *)(img + 0xA02CF7E) = -2; // the shaders' origin: 97.5 -61.75 6
  mainCam = frameOn({11, 24, 6}, {-0.2f, 0.95f, 0.1f}, {0, 0, 1});
  Portal in{frameOn({10, 30, 5}, {0, -1, 0}, {0, 0, 1}), 0.6f, 1.1f}, out{frameOn({200, -40, 9}, {0.6f, 0.8f, 0}, {0, 0, 1}), 0.6f, 1.1f};
  V3 c[4]; corners(in, c); for (int i = 0; i < 4; i++) store(rec + 40 + 4 * i, c[i ^ 1]); store(rec + 32, in.f.normal); store(rec + 56, in.f.normal); rec[59] = planeOf(in).d;

  puts("-- nothing asked for: the game's mirror stays a mirror"); shown = true; look(); update(phase);
  CHECK(near_({sentM[12], sentM[13], sentM[14]}, {11, 36, 6})); CHECK(sx == 0.3f && record() == rec && consts()[8] == -0.7f);
  puts("-- the game's mirror shows another place");
  tell("\"mirror 200 -40 9 0.6 0.8 0 0 0 1 9 9\""); const Frame want = through(in, out, mainCam); look(); update(phase);
  CHECK(near_({sentM[12], sentM[13], sentM[14]}, want.at) && near_({sentM[0], sentM[1], sentM[2]}, want.right) && near_({sentM[4], sentM[5], sentM[6]}, want.normal) && near_({sentM[8], sentM[9], sentM[10]}, want.up));
  CHECK(sx == -0.3f && sy == 0.1f && sxBefore == -0.25f); CHECK(fabsf(consts()[8] - 0.7f) < 1e-6f && [&] { P2 o[12]; const uint8_t *vp = img + 0xA94BBB0 + 0x730; (void)vp; View v{mainCam.right, mainCam.up, mainCam.normal, mainCam.at, 0.8f, 0.45f}; const int n = outline(v, in, o); float l = 2, r = -1; for (int i = 0; i < n; i++) { l = fminf(l, o[i].x); r = fmaxf(r, o[i].x); } return n >= 3 && fabsf((l * consts()[8] + consts()[10]) - (r * -0.7f + 0.9f)) < 1e-4f; }() && consts()[9] == 0.6f);
  float *e = record(); CHECK(e != rec && near_({e[56], e[57], e[58]}, out.f.normal) && fabsf(e[59] - planeOf(out).d) < 1e-2f); V3 mid{}; for (int i = 0; i < 4; i++) mid = mid + V3{e[40 + 4 * i], e[41 + 4 * i], e[42 + 4 * i]} * 0.25f; CHECK(near_(mid, out.f.at));
  { const V3 seen = out.f.at + out.f.normal * 5; const float *p = consts() + 0x54; float d[3]; const V3 from[3] = {seen, seen - V3{97.5f, -61.75f, 6}, seen - want.at}; for (int i = 0; i < 3; i++) d[i] = dot({p[4 * i], p[4 * i + 1], p[4 * i + 2]}, from[i]) + p[4 * i + 3]; CHECK(fabsf(d[0] - 5) < 1e-2f && fabsf(d[1] - 5) < 1e-2f && fabsf(d[2] - 5) < 1e-2f); } // one plane, said from three places
  { puts("-- the search starts in the exit's room, or outdoors"); static uint8_t list_[64], all_[4 * 0x150], in_[3][0x400], rooms_[3][0x20 + 4 * 0x50]; static int outside; auto q = [](uint8_t *p, uint64_t v) { memcpy(p, &v, 8); };
    auto box = [](uint8_t *p, V3 lo, V3 hi) { const float b[8] = {lo.x, lo.y, lo.z, 0, hi.x, hi.y, hi.z, 0}; memcpy(p, b, 32); }; const uint32_t size[2] = {0x150, 4}; q(img + 0x9E52030, (uint64_t)&outside); q(img + 0x9E576C8, (uint64_t)list_); q(list_, (uint64_t)all_); memcpy(list_ + 8, size, 8);
    for (int i = 0; i < 3; i++) { uint8_t *e = all_ + 0x150 * i; box(e + 0x70, {190, -50, 0}, {210, -30, 20}); q(e + 0xC8, (uint64_t)in_[i]); q(in_[i] + 0x188, (uint64_t)e); in_[i][0x3FC] = 0xFD; *(uint32_t *)(in_[i] + 0x110) = 3; q(in_[i] + 0x118, (uint64_t)rooms_[i]); for (int r = 0; r < 3; r++) box(rooms_[i] + 0x50 * r, {190, -50, 0}, {210, -30, 20}), q(rooms_[i] + 0x20 + 0x50 * r, 0x100 * (i + 1) + r); }
    box(rooms_[0] + 0x50 * 2, {198, -42, 8}, {203, -37, 12}); // the smallest one it is in
    box(rooms_[1] + 0x50, {199, -41, 8}, {202, -38, 11}); q(in_[1] + 0x188, 0); box(rooms_[2] + 0x50, {199, -41, 8}, {202, -38, 11}); in_[2][0x3FC] = 0x7D; // smaller, but gone or not loaded
    auto room = [&] { uint64_t r; memcpy(&r, record(), 8); return r; }; for (int i = 0; i < 25; i++) { look(); update(phase); } CHECK(room() == 0x102);
    box(all_ + 0x70, {0, 0, 0}, {1, 1, 1}); for (int i = 0; i < 25; i++) { look(); update(phase); } CHECK(room() == (uint64_t)&outside); }
  puts("-- the player moves: so does the view"); const V3 was = want.at; mainCam.at = mainCam.at + mainCam.right * 0.5f; look(); update(phase); CHECK(fabsf(len(V3{sentM[12], sentM[13], sentM[14]} - was) - 0.5f) < 1e-2f);
  puts("-- the mirror goes out of sight"); shown = false; look(); update(phase); CHECK(record() == rec && !active());
  { static uint8_t out_[0x800]; auto doCull = (void (*)(uint8_t *, uint8_t *))to[0x329B720];
    puts("-- what counts as in view: the game's own mirror, then portals on walls and floors"); shown = true; tell("off"); look(); update(phase); doCull(nullptr, out_); CHECK(inView(in.f.at + in.f.normal * 0.5f) && !inView(in.f.at + in.f.right * 5));
    const Portal floorA{frameOn({10, 30, 0}, {0, 0, 1}, {0, 1, 0}), 0.6f, 1.1f}, floorB{frameOn({14, 30, 0}, {0, 0, 1}, {1, 0, 0}), 0.6f, 1.1f}; shown = false;
    auto pair = [&](const Portal &a, const Portal &b) { char t[600]; int n = sprintf(t, "pair"); for (const Portal *p : {&a, &b}) for (V3 q : {p->f.at, p->f.normal, p->f.up, V3{p->halfW, p->halfH, 1e9f}}) n += q.z > 1e8f ? sprintf(t + n, " %f %f", q.x, q.y) : sprintf(t + n, " %f %f %f", q.x, q.y, q.z); tell(t); look(); update(phase); doCull(nullptr, out_); CHECK(((uint8_t (*)())to[0xCDFF20])() == 1); };
    const Frame keep = mainCam; const Portal *sets_[4][2] = {{&in, &out}, {&in, &floorB}, {&floorA, &floorB}, {&floorA, &out}};
    for (auto &q : sets_) { mainCam = q[0] == &in ? keep : frameOn({10, 26, 4}, {0, 0.75f, -0.66f}, {0, 0, 1}); pair(*q[0], *q[1]); const Frame cam = through(*q[0], *q[1], mainCam); if (!near_({sentM[12], sentM[13], sentM[14]}, cam.at)) { look(); update(phase); doCull(nullptr, out_); } /* both in sight: this one's turn is next */ const V3 sent{sentM[12], sentM[13], sentM[14]}, on = q[1]->f.at - cam.at;
      CHECK(near_(sent, cam.at) && near_(apex, cam.at, 2e-2f)); CHECK(side(*q[1], sent) < 0); CHECK(inView(cam.at + on * 1.5f) && inView(cam.at + on * 20) && !inView(cam.at + on * 2 + q[1]->f.right * 9) && !inView(cam.at + on * 2 + q[1]->f.up * 9)); CHECK(near_({((float *)(out_ + 0x620))[0], ((float *)(out_ + 0x620))[1], ((float *)(out_ + 0x620))[2]}, q[1]->f.normal)); }
    mainCam = keep; tell("off"); look(); update(phase); CHECK(((uint8_t (*)())to[0xCDFF20])() == 0); }
  { puts("-- the test window: its way out is its own back, so the second camera is the first one"); static uint8_t out_[0x800]; const V3 at = mainCam.at + V3{-0.2f, 0.95f, 0} * 5; char t[300]; const V3 d = unit(V3{-0.2f, 0.95f, 0});
    sprintf(t, "pair %f %f %f %f %f 0 0 0 1 1.8 1.2 %f %f %f %f %f 0 0 0 1 1.8 1.2", at.x, at.y, at.z, -d.x, -d.y, at.x, at.y, at.z, d.x, d.y); tell(t); look(); CHECK(active() == 1); update(phase); ((void (*)(uint8_t *, uint8_t *))to[0x329B720])(nullptr, out_);
    CHECK(near_({sentM[12], sentM[13], sentM[14]}, mainCam.at) && near_({sentM[4], sentM[5], sentM[6]}, mainCam.normal) && near_({sentM[0], sentM[1], sentM[2]}, mainCam.right)); CHECK(near_(apex, mainCam.at, 2e-2f));
    CHECK(inView(at + d * 10) && !inView(at + d * 10 + mainCam.right * 30));
    { const float *k = consts(); CHECK(near_({k[0], k[1], k[2]}, mainCam.at - V3{97.5f, -61.75f, 6})); tell("try 3"); look(); update(phase); CHECK(k[0x54] == 0 && k[0x57] == 1 && k[0x5F] == 1); tell("try 2"); look(); update(phase); CHECK(near_({sentM[12], sentM[13], sentM[14]}, mainCam.at - (-d) * (2 * dot(mainCam.at - at, -d))) && sx == 0.3f && k[8] == -0.7f); tell("try 0"); look(); update(phase); CHECK(near_({sentM[12], sentM[13], sentM[14]}, mainCam.at) && sx == -0.3f); }
    tell("off"); look(); update(phase); }
  puts("-- a portal of our own, no mirror near"); tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 200 -40 9 0.6 0.8 0 0 0 1 0.6 1.1"); CHECK(active() == 1); { const Frame keep = mainCam; mainCam = frameOn(keep.at, -keep.normal, {0, 0, 1}); look(); CHECK(!active()); mainCam = keep; look(); CHECK(active() == 1); } look(); update(phase); CHECK(near_({sentM[12], sentM[13], sentM[14]}, through(in, out, mainCam).at)); CHECK(active() == 1 && *(int64_t *)(record() + 22) != -1);
  CHECK(count() > 50 && count() <= 387); { bool ok = true; for (uint32_t i = 0; i < count(); i++) { const float *s = strip(i); if (!*(void **)s || s[7]) { ok &= s[3] < s[5] && s[4] < s[6]; continue; } ok &= s[3] < s[5] && s[4] < s[6] && s[3] >= 0 && s[5] <= 1 && fabsf(s[16] - (s[3] * consts()[8] + consts()[10])) < 1e-5f && fabsf(s[19] - (s[6] * consts()[9] + consts()[11])) < 1e-5f; } CHECK(ok); }
  auto pic = [&] { for (uint32_t i = 0; i < count(); i++) if (*(void **)strip(i)) return (int)i; return 0; };
  CHECK(*(void **)strip(pic()) == texture); img[0x76B9001] = 1; look(); update(phase); CHECK(*(void **)strip(pic()) == texture2); const int at = pic(); strip(at + 3)[2] = 1; ((void (*)(uint8_t *, uint32_t, uint32_t))to[0x1E9FF0])((uint8_t *)strip(0), 0x22, 4); /* once before the pass, once after */ img[0x76B9000] = 1; *(uint32_t *)(img + 0xA210D14) = *(uint32_t *)(img + 0xA210D10); ((void (*)(uint64_t, uint64_t, uint64_t, uint64_t))to[0x25EED00])(0, 0, 0, 0); CHECK(img[0x76B9001] == 0); ((void (*)(uint8_t *, uint32_t, uint32_t))to[0x1E9FF0])((uint8_t *)strip(0), 0, 4); CHECK(drawn == 2 && *(void **)strip(at) == texture && *(void **)strip(at + 3) == texture2); img[0x76B9001] = 1; // another script's picture is left alone
  tell("picture 1"); look(); update(phase); CHECK(*(void **)strip(pic()) == texture); tell("picture 5"); look(); update(phase); CHECK(count() > 0 && !*(void **)strip(pic())); tell("picture 99"); tell("picture 0"); img[0x76B9001] = 0;
  { puts("-- both portals in sight: each shows its own view, at once"); const Portal b{frameOn({11.6f, 30, 5}, {0.3f, -0.95f, 0}, {0, 0, 1}), 0.6f, 1.1f}; auto drawAll = (void (*)(uint8_t *, uint32_t, uint32_t))to[0x1E9FF0];
    tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 11.6 30 5 0.3 -0.95 0 0 0 1 0.6 1.1"); const V3 viaA = through(in, b, mainCam).at, viaB = through(b, in, mainCam).at; int a_ = 0, b_ = 0, both = 0, mixed = 0, turn_ = 0; void *owner[2] = {};
    auto frame = [&](bool ran) { look(); update(phase); const V3 at{sentM[12], sentM[13], sentM[14]}; const int who = near_(at, viaA) ? 0 : near_(at, viaB) ? 1 : -1; (who == 0 ? a_ : b_) += who >= 0; drawAll((uint8_t *)strip(0), 0x22, 4); if (++turn_ % 3 == 0) img[0x76B9000] ^= 1; /* the game's switch slips */ { uint32_t &up = *(uint32_t *)(img + 0xA210D10), &ren = *(uint32_t *)(img + 0xA210D14); const uint32_t was_ = up; ren = was_; if (turn_ % 5) up = 1 - was_; /* the next frame's update has mostly begun */ if (ran) ((void (*)(uint64_t, uint64_t, uint64_t, uint64_t))to[0x25EED00])(0, 0, 0, 0); up = was_; } drawAll((uint8_t *)strip(0), 0, 4);
      void *t[2] = {}; bool one = true; for (uint32_t i = 0; i < count(); i++) { const uint32_t w = *(uint32_t *)((uint8_t *)strip(i) + 8) - 0x49567450; if (w > 1) continue; void *x = *(void **)strip(i); if (t[w] && t[w] != x) one = false; t[w] = x; } if (!one || (t[0] && t[0] == t[1])) mixed++; if (t[0] && t[1]) both++; if (ran && who >= 0 && (t[who] != (who ? (void *)texture2 : (void *)texture) || img[0x76B9001] != who)) mixed++; owner[0] = t[0]; owner[1] = t[1]; };
    for (int i = 0; i < 12; i++) frame(true); printf("      turns %d %d both %d mixed %d last %.2f %.2f %.2f a %.2f %.2f b %.2f %.2f strips %u\n", a_, b_, both, mixed, sentM[12], sentM[13], sentM[14], viaA.x, viaA.y, viaB.x, viaB.y, count()); CHECK(a_ == 6 && b_ == 6); CHECK(both >= 10 && !mixed && owner[0] && owner[1]);
    frame(false); frame(true); frame(true); CHECK(!mixed && count() <= 400); // a frame whose pass never ran takes nobody's picture
    { const Frame keep = mainCam; look(); update(phase); const float k8 = consts()[8], k10 = consts()[10]; mainCam.at = mainCam.at + mainCam.right * 0.05f; look(); update(phase); const View now_{mainCam.right, mainCam.up, mainCam.normal, mainCam.at, 0.8f, 0.45f}, then_{keep.right, keep.up, keep.normal, keep.at, 0.8f, 0.45f}; const float *k = consts(); int old = 0, off = 0;
      for (uint32_t i = 0; i < count(); i++) { const float *q = strip(i); const uint32_t w = *(uint32_t *)((uint8_t *)q + 8) - 0x49567450; if (w > 1) continue; P2 p{q[3], (q[4] + q[6]) * 0.5f}, e = p; const bool fresh = fabsf(q[16] - (p.x * k[8] + k[10])) < 1e-5f; if (!fresh) { old++; backThen(now_, then_, w ? b : in, p, e, 5); { P2 o[12]; const int n = outline(then_, w ? b : in, o); float l = 2, r = -1; for (int j = 0; j < n; j++) l = min(l, o[j].x), r = max(r, o[j].x); e.x = min(max(e.x, l + 0.002f), r - 0.002f); } if (fabsf(q[16] - (e.x * k8 + k10)) > 1e-4f) off++; } } CHECK(old > 10 && !off); mainCam = keep; }
    tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 200 -40 9 0.6 0.8 0 0 0 1 0.6 1.1"); img[0x76B9001] = 0; look(); update(phase); }
  puts("-- looking away, and from behind: no view is asked for, the back is solid"); { const Frame keep = mainCam; mainCam = frameOn(keep.at, -keep.normal, {0, 0, 1}); look(); update(phase); CHECK(!active() && count() == 0); mainCam = frameOn({10, 34, 5}, {0, -1, 0}, {0, 0, 1}); look(); update(phase); CHECK(!active() && count() > 50); { bool plain = true; for (uint32_t i = 0; i < count(); i++) plain &= !*(void **)strip(i) && *(uint32_t *)((uint8_t *)strip(i) + 0x2C) >> 24 == 0xFF; CHECK(plain); } tell("hide 1"); look(); update(phase); CHECK(count() > 50); tell("hide 0"); mainCam = keep; look(); update(phase); CHECK(active() == 1 && count() > 50); }
  { *(uint32_t *)&count() = 390; update(phase); CHECK(count() == 390); } // other scripts' pictures keep their room
  { tell("frame"); look(); update(phase); uint8_t *t1 = target; ((void (*)(void *, uint32_t, uint8_t **, uint8_t *, uint64_t, uint64_t, uint64_t, uint64_t))to[0x52B8C20])(nullptr, 1, &t1, nullptr, 0, 0, 0, 7); ((void *(*)(uint8_t *, uint8_t))to[0x5003F30])(phase + 0x20, 1); CHECK(sets == 7); look(); update(phase); tell("write"); }
  puts("-- quality: taken up only when the game makes its pictures"); { to_ = &to; auto now_ = [&] { return *((float *(*)(uint32_t))to[0x7B4D50])(1); }; auto make = [&] { ((void (*)(uint32_t))to[0x1EBC1E0])(1); };
    CHECK(now_() == 0.75f); tell("quality 60"); CHECK(now_() == 0.75f); make(); CHECK(made_ == 0.6f && now_() == 0.6f); tell("quality 900"); CHECK(now_() == 0.6f); make(); CHECK(made_ == 1.f); tell("quality 3"); make(); CHECK(made_ == 0.3f); tell("quality 0"); CHECK(now_() == 0.3f); make(); CHECK(made_ == 0.75f && now_() == 0.75f); }
  puts("-- one portal alone: its colour and no view"); tell("off"); tell("blue 10 30 5 0 -1 0 0 0 1 0.6 1.1"); look(); update(phase); CHECK(!active() && count() > 30 && !*(void **)strip(count() - 1)); CHECK(*(uint32_t *)&strip(count() - 1)[11] == 0xFF5A2A05u);
  tell("hide 1"); look(); update(phase); CHECK(count() == 0); tell("hide 0");
  puts("-- both ways: the orange one shows the blue one's place"); tell("pair 200 -40 9 0.6 0.8 0 0 0 1 0.6 1.1 10 30 5 0 -1 0 0 0 1 0.6 1.1"); look(); CHECK(active() == 1); update(phase); CHECK(near_({sentM[12], sentM[13], sentM[14]}, through(in, out, mainCam).at));
  tell("hide 2"); look(); CHECK(!active()); update(phase); CHECK(count() == 0); tell("hide 0");
  puts("-- the ray, the wheel and the cross"); tell("aim 1"); tell("eye"); { V3 p, d; int w; CHECK(sscanf(said.c_str(), "{\"x\":%f,\"y\":%f,\"z\":%f,\"dx\":%f,\"dy\":%f,\"dz\":%f,\"wheel\":%d}", &p.x, &p.y, &p.z, &d.x, &d.y, &d.z, &w) == 7 && near_(p, mainCam.at) && near_(d, mainCam.normal) && w == 0); }
  { const uint32_t was_ = count(); update(phase); CHECK(count() > was_ + 2 && fabsf(strip(count() - 1)[3] + strip(count() - 1)[5] - 1) < 1e-3f); } tell("aim 0");
  tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 200 -40 9 0.6 0.8 0 0 0 1 0.6 1.1"); look(); update(phase);
  puts("-- nonsense changes nothing"); tell("pair 1 2 nan"); tell("what"); tell("pair 10 30 5 0 -1 0 0 0 1 0 0 200 -40 9 0.6 0.8 0 0 0 1 0 0"); CHECK(active() == 1);
  tell("off"); look(); update(phase); CHECK(!active() && record() == rec);
  puts("-- the gun: orders with no player there, and nonsense"); tell("gun 1"); tell("gunset 0 0.02 0 0 0 0 1 1 1 1"); tell("gunset nan 0 0 0 0 0 1 1 1 1"); tell("gunset 1 2"); tell("shot 0 1 10 30 5 0 -1 0"); tell("shot 7 0 1 2 3 0 0 0"); tell("shot x"); for (int i = 0; i < 3; i++) { tell("tick"); look(); update(phase); } tell("gun 0"); tell("tick"); CHECK(true);
  puts("-- the opening lets go"); { static uint8_t sim[0x200], pool[4 * 0xF0], set[0x90], things[0x100 * 4]; static uint32_t marks[4]; *(uint8_t **)(img + 0xA95DEE0) = sim; *(uint8_t **)(sim + 0x158) = pool; *(uint32_t *)(sim + 0x164) = 0xF0;
    auto put = [&](int i, V3 at, V3 way) { memset(pool + 0xF0 * i, 0, 0xF0); store((float *)(pool + 0xF0 * i + 0x10), at); store((float *)(pool + 0xF0 * i + 0x40), way); ((uint16_t *)(set + 0x70))[i] = (uint16_t)i; }; auto mark = [&](int i) { return pool[0xF0 * i + 0x8F] & 2; };
    set[0x8B] = 4; auto again = [&] { put(0, {10, 30, 5}, {0, -1, 0}); put(1, {10, 29.95f, 3.95f}, {0, 0, 1}); put(2, {10.8f, 30, 5}, {0, -1, 0}); put(3, {10, 30.3f, 5}, {0, 1, 0}); }; auto touch = (void (*)(uint8_t *))to[0x51653A0];
    *(uint8_t **)things = things + 0x40; *(uint32_t *)(things + 8) = 0x100; *(uint32_t *)(things + 12) = 2; *(uint32_t **)(things + 0x28) = marks; *(uint32_t *)(things + 0x30) = 0x1FFFF; *(uint8_t **)(img + 0xABBE7C0 + 32) = things; marks[0] = 0x3FFFF; store((float *)(things + 0x40 + 0x70), {10, 28, 5}); // a thing in the game's list
    tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 200 -40 9 0 1 0 0 0 1 0.6 1.1"); again(); touch(set); CHECK(!mark(0)); tell("tick"); tell("tick"); again(); touch(set); CHECK(mark(0) && !mark(1) && !mark(2) && mark(3)); tell("pass 0"); tell("tick"); again(); touch(set); CHECK(!mark(0) && !mark(3)); tell("pass 1"); tell("tick"); again(); touch(set); CHECK(mark(0) && true);
    tell("off"); tell("tick"); again(); touch(set); CHECK(!mark(0)); }
  puts("-- half in: drawn once more, through the other camera, and all put back"); { tls[0] = 1; jump(0x24931B0, (void *)gameAim); jump(0x2A6520, (void *)gameHandle); *(uint32_t *)(img + 0x6E08B2C) = _tls_index; *(uint32_t *)(img + 0xA210D14) = 1; ownVp = true;
    static uint8_t people[0x100 * 4]; static uint32_t marks[3]; *(uint8_t **)people = people + 0x40; *(uint32_t *)(people + 8) = 0x100; *(uint32_t *)(people + 12) = 3; *(uint32_t **)(people + 0x28) = marks; *(uint32_t *)(people + 0x30) = 0x1FFFF; *(uint8_t **)(img + 0xABBE7C0 + 24) = people; marks[0] = marks[1] = 0x3FFFF;
    uint8_t *one = people + 0x40, *two = one + 0x100; store((float *)(one + 0x70), {10.1f, 29.9f, 5}); store((float *)(two + 0x70), {10, 27, 5}); static uint8_t viewA[0x30 * 40], viewB[0x30 * 40], how[0x80], drawer[0xC00]; static uint8_t entriesA[0x20 * 3], entriesB[0x20 * 2];
    auto entry = [&](uint8_t *e, uint8_t *who) { *(uint8_t **)e = who; *(uint8_t **)(e + 8) = drawer; }; entry(entriesA, two); entry(entriesA + 0x20, one); entry(entriesA + 0x40, two); entry(entriesB, one); entry(entriesB + 0x20, two); auto list = [&](uint8_t *l, uint8_t *e, int n) { *(int *)(l + 0x24) = n; *(uint8_t **)(l + 0x28) = e; };
    list(viewA + 0x30, entriesA, 3); list(viewB + 0x30, entriesB, 2); *(uint8_t **)(img + 0x97DFE58 + 0x548 + 0x210) = viewA; *(uint8_t **)(img + 0x97DFE58 + 0x548 + 0x210 + 24 * 5) = viewB; auto lists = [&](int i, uint32_t n) { *(uint32_t *)(img + 0x97DFE58 + 0x548 + 0x20C + 24 * i) = n; }; lists(0, 40); lists(5, 40); static uint8_t shortOne[0x30]; *(uint8_t **)(img + 0x97DFE58 + 0x548 + 0x210 + 24 * 2) = shortOne; lists(2, 1);
    uint8_t *vp = img + 0xA94BBB0 + 0x730; auto draw = [&](uint8_t *l) { drews = 0; vpNow() = vp; ((void (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t))to[0x4FF4760])(l, 1, 2, 3, 4, 5, how, 6); };
    tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 200 -40 9 0.6 0.8 0 0 0 1 0.6 1.1"); tell("pass 1"); for (int i = 0; i < 3; i++) tell("tick"); look(); store((float *)(vp + 0x1F0), {11, 24.5f, 6}); update(phase); draw(viewA + 0x30); tell("halves 0"); drews = 0; draw(viewA + 0x30); CHECK(drews == 1); tell("halves 1"); tell("tick"); drews = 0; look(); update(phase); draw(viewA + 0x30); const V3 eyeAt = mainCam.at;
    CHECK(drews == 2 && drew[0].n == 3 && drew[1].n == 1 && drew[1].thing[0] == one); CHECK(near_(drew[1].at, throughAt(out, in, eyeAt)) && near_(drew[1].ahead, through(out, in, mainCam.normal)) && near_(drew[1].was, throughAt(out, in, {11, 24.5f, 6}))); CHECK(vpNow() == vp && drew[1].vp != vp);
    // seen by that camera, the thing is where its other half would be seen by the player's
    { const V3 it{10.1f, 29.9f, 5}, there = throughAt(in, out, it); CHECK(near_(V3{dot(it - drew[1].at, drew[1].ahead), len(it - drew[1].at), 0}, V3{dot(there - eyeAt, mainCam.normal), len(there - eyeAt), 0}, 0.02f)); }
    drews = 0; { static uint8_t shadow[0x730]; vpNow() = shadow; ((void (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t))to[0x4FF4760])(viewA + 0x30, 1, 2, 3, 4, 5, how, 6); CHECK(drews == 1); }
    drews = 0; { static uint8_t second[0x730]; memcpy(second, vp, 0x730); store((float *)(second + 0xF0), {sentM[12], sentM[13], sentM[14]}); vpNow() = second; ((void (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t))to[0x4FF4760])(viewB + 0x30, 1, 2, 3, 4, 5, how, 6); CHECK(drews == 2 && drew[1].n == 1 && vpNow() == second); }
    // Marked as seen by both cameras, before the game sorts the parts: only what is halfway in, and only those two bits
    { uint8_t *list_ = img + 0x940BFF0; auto put_ = [&](int i, uint8_t *who, uint64_t bits, uint32_t used) { *(uint8_t **)(list_ + 0x20 * i) = who; *(uint32_t *)(list_ + 0x20 * i + 12) = used; *(uint64_t *)(list_ + 0x20 * i + 16) = bits << 8 | 0x5A; }; auto bits = [&](int i) { return *(uint64_t *)(list_ + 0x20 * i + 16); };
      uint8_t *table = img + 0xAB43088; for (int i = 0; i < 56; i++) *(int32_t *)(table + 0x1D0 + 4 * i) = 20 + i, *(uint64_t *)(table + 8 + 8 * i) = 1ull << i; *(int32_t *)(table + 0x1D0 + 4 * 9) = 0; *(int32_t *)(table + 0x1D0 + 4 * 31) = 5; *(uint8_t **)(img + 0x957F170) = list_ + 0x60;
      put_(0, two, 4, 1); put_(1, one, 1ull << 40, 1); put_(2, one, 4, 0); put_(3, one, 4, 1); look(); update(phase); const uint32_t was = *(uint32_t *)(img + 0xA210D10); int right = 0; for (uint32_t f = 0; f < 2; f++) { *(uint32_t *)(img + 0xA210D10) = f; ((void (*)())to[0xD31110])(); } *(uint32_t *)(img + 0xA210D10) = was;
      right = bits(0) == (4ull << 8 | 0x5A) && bits(1) == ((1ull << 40 | 1ull << 9 | 1ull << 31) << 8 | 0x5A) && bits(2) == (4ull << 8 | 0x5A) && bits(3) == (4ull << 8 | 0x5A); CHECK(right && tidied == 2); }
    // Only the other camera has it: nothing is borrowed, its lists are for another kind of view.
    *(int *)(viewA + 0x30 + 0x24) = 1; look(); update(phase); draw(viewA + 0x30); CHECK(drews == 1); lists(5, 1); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 1); lists(5, 40); *(int *)(viewA + 0x30 + 0x24) = 3;
    // This view has it, but in another list: nothing is borrowed for this one
    list(viewA + 0x60, entriesA, 1); list(viewB + 0x60, entriesB, 2); look(); update(phase); draw(viewA + 0x60); CHECK(drews == 1); *(int *)(viewA + 0x60 + 0x24) = 0;
    *(int *)(viewA + 0x30 + 0x24) = 1; *(int *)(viewB + 0x30 + 0x24) = 0; *(int *)(viewB + 0x60 + 0x24) = 0; *(uint8_t **)(img + 0x97DFE58 + 0x548 + 0x210 + 24 * 7) = viewB + 0x30 * 20; lists(7, 20); list(viewB + 0x30 * 21, entriesB, 2); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 1); lists(7, 0); *(uint8_t **)(img + 0x97DFE58 + 0x548 + 0x210 + 24 * 7) = nullptr; *(int *)(viewA + 0x30 + 0x24) = 3; *(int *)(viewB + 0x30 + 0x24) = 2;
    store((float *)(one + 0x70), throughAt(in, out, {10.1f, 29.9f, 5})); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 2 && near_(drew[1].at, throughAt(in, out, eyeAt))); // moved through since: the other way round
    store((float *)(drawer + 0x70), {10.1f, 29.9f, 5}); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 2 && near_(drew[1].at, throughAt(out, in, eyeAt))); // moved, but what draws it still has it at the old portal: its other half is at the new one
    store((float *)(drawer + 0x70), throughAt(in, out, {10.1f, 29.9f, 5})); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 2 && near_(drew[1].at, throughAt(in, out, eyeAt))); // and once that has followed, the other way round
    store((float *)(drawer + 0x70), {900, 900, 5}); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 2 && near_(drew[1].at, throughAt(in, out, eyeAt))); // a place that makes no sense: as if it weren't known
    // Sent through: where it was the picture before, kept with what draws it, is carried through too, once, and never for anything that hasn't been sent
    { const V3 was{10.1f, 29.4f, 5}, right{1, 0, 0}, ahead{0, 1, 0}, up{0, 0, 1}, here = throughAt(in, out, {10.1f, 29.9f, 5}); auto before = [&](V3 at) { store((float *)(drawer + 0x70), here); store((float *)(drawer + 0x80), right); store((float *)(drawer + 0x90), ahead); store((float *)(drawer + 0xA0), up); store((float *)(drawer + 0xB0), at); }; auto kept = [&](int q) { const float *f = (float *)(drawer + q); return V3{f[0], f[1], f[2]}; };
      before(was); look(); update(phase); draw(viewA + 0x30); CHECK(near_(kept(0xB0), was)); // not sent
      store((float *)(one + 0x70), {10, 29.5f, 5}); tell("tick"); store((float *)(one + 0x70), {10, 30.2f, 5}); tell("tick"); store((float *)(one + 0x70), here); before(was); look(); update(phase); draw(viewA + 0x30);
      CHECK(near_(kept(0xB0), throughAt(in, out, was)) && near_(kept(0x80), through(in, out, right)) && near_(kept(0x90), through(in, out, ahead)) && near_(kept(0xA0), through(in, out, up))); draw(viewA + 0x30); CHECK(near_(kept(0xB0), throughAt(in, out, was)));
      before({500, 500, 5}); draw(viewA + 0x30); CHECK(near_(kept(0xB0), {500, 500, 5})); // no passage through these portals
      for (int i = 0; i < 9; i++) { look(); update(phase); } before(was); draw(viewA + 0x30); CHECK(near_(kept(0xB0), was)); } // long out
    tell("halves 0"); tell("tick"); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 1); tell("halves 1"); store((float *)(one + 0x70), {10, 26, 5}); tell("tick"); tell("tick"); look(); update(phase); draw(viewA + 0x30); CHECK(drews == 1);
    *(uint8_t **)(img + 0xABBE7C0 + 24) = nullptr; tell("off"); tell("tick"); ownVp = false; *(uint32_t *)(img + 0x6E08B2C) = 0; }
  tell("pair 10 30 5 0 -1 0 0 0 1 0.6 1.1 200 -40 9 0.6 0.8 0 0 0 1 0.6 1.1"); look(); update(phase); ((vise_plugin_shutdown_fn)GetProcAddress(GetModuleHandleA(a[1]), "vise_plugin_shutdown"))(&h); CHECK(!active() && record() == rec);
  CHECK(names >= 2 && !badNames); CHECK(std::string(info.name.data, info.name.len) == "PortalWorks");
  printf(bad ? "%d FAILED\n" : "plugin: all checks passed\n", bad); return bad;
}
