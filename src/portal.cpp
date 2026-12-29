// PortalWorks: turns the game's mirror pass into a portal pass. The game draws a mirror by reflecting the main camera and
// drawing the world a second time, live, with its own search for what is visible. Here that camera is put behind the exit
// portal instead, and the planes that hide what is behind the mirror become the exit's plane. research/LOG.md has the addresses.
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <intrin.h>
#include "portal_math.hpp"
#include "glow.hpp"
#include "pass.hpp"
#include "gun.hpp"
#include "vise.h"
template <size_t N> static vise_str_view_t text(const char (&s)[N]) { return {s, N - 1}; } // counted by the compiler: a name of the wrong length reaches nobody
#include "save.hpp"
#include "probe.hpp"
using namespace portal;

static const vise_host_api_v1 *host;
static std::atomic<bool> alive{false};
static uint8_t *base;
static void say(vise_log_level_t level, const char *f, ...) {
  char s[400]; va_list a; va_start(a, f); vsnprintf(s, sizeof s, f, a); va_end(a);
  host->log(host->ctx, level, {s, strlen(s)});
}

// The game's record of its active mirror (0x100 bytes).
struct alignas(16) Record {
  uint64_t interior; uint64_t portal; float quad[4][4]; float scale; uint32_t pad; int64_t id; float matrix[12]; uint32_t flags; uint32_t pad2[3];
  float corner[4][4]; float plane[4]; uint8_t visible; uint8_t pad3[15];
};
static_assert(offsetof(Record, id) == 0x58 && offsetof(Record, flags) == 0x90 && offsetof(Record, corner) == 0xA0 && offsetof(Record, plane) == 0xE0 && offsetof(Record, visible) == 0xF0 && sizeof(Record) == 0x100, "record");

// What the script asked for. entryIsMirror: the way in is whatever mirror the game shows now.
// Else in is the blue portal and out the orange one. Only one of them may be there: then there is no view, just its ring.
struct Wish { bool on = false, entryIsMirror = false, plain = false; Portal in, out; bool has[2] = {false, false}; };
static SRWLOCK lock = SRWLOCK_INIT; static Wish wish;
static Wish now() { AcquireSRWLockShared(&lock); Wish w = wish; ReleaseSRWLockShared(&lock); return w; }

static thread_local bool updating; static thread_local Wish cur;
static Record entryRec, exitRec[2], cullRec[2]; static thread_local bool culling; static std::atomic<int> exitAt{0}; static std::atomic<bool> live{false};
static std::atomic<uint32_t> views{0}, asked{0}; static std::atomic<bool> seen{false};
static V3 lastCam, mainCam;
static View eye; static std::atomic<uint32_t> strips{0};

// Files go into the folder this one runs from (plugins\\PortalWorks).
static void folder(char *d) { HMODULE me; GetModuleHandleExA(6, (const char *)&folder, &me); GetModuleFileNameA(me, d, MAX_PATH); if (char *s = strrchr(d, '\\')) *s = 0; }

// ---- one frame written down: which targets and cameras the game sets, and from where. Only to find the place for drawing. ----
struct Note { uint8_t *t[3]; uint32_t from, thread; int kind, n; uint16_t w[3], h[3]; uint8_t f[3]; float v[6]; };
static Note notes[3000]; static std::atomic<int> noted{0}, tracing{0}; // 1: asked, 2: writing, 3: done
static uint32_t rva(void *p) { return (uint32_t)((uint8_t *)p - base); }
static Note *note(int kind, void *from) { if (tracing != 2) return nullptr; const int i = noted++; if (i >= 3000) return nullptr; Note &n = notes[i]; memset(&n, 0, sizeof n); n.kind = kind; n.from = rva(from); n.thread = GetCurrentThreadId(); return &n; }
static void size(Note &n, int i, uint8_t *target) { if (!target) return; uint8_t *t = *(uint8_t **)(target + 8); if (t) { n.t[i] = t; n.w[i] = *(uint16_t *)(t + 0x38); n.h[i] = *(uint16_t *)(t + 0x3A); n.f[i] = t[0x41]; } }
typedef void (*Targets)(void *, uint32_t, uint8_t **, uint8_t *, uint64_t, uint64_t, uint64_t, uint64_t); typedef void *(*Camera)(uint8_t *, uint8_t);
static Targets targets; static Camera camera; 
static void onTargets(void *c, uint32_t n, uint8_t **t, uint8_t *depth, uint64_t a, uint64_t b, uint64_t d, uint64_t e) {
  if (Note *k = note(1, _ReturnAddress())) { k->n = (int)n; if (t) for (uint32_t i = 0; i < n && i < 2; i++) size(*k, (int)i, t[i]); size(*k, 2, depth); }
  targets(c, n, t, depth, a, b, d, e);
}
// The flat camera the game sets for its late list. Pieces are placed through whatever camera is set, so drawing them into the scene needs this one.
alignas(16) static uint8_t flat[0x730]; static bool haveFlat = false; static SRWLOCK flatLock = SRWLOCK_INIT;
static void *onCamera(uint8_t *vp, uint8_t all) {
  if (vp) if (Note *k = note(2, _ReturnAddress())) { memcpy(k->v, vp + 0xF0, 12); memcpy(k->v + 3, vp + 0x6F0, 8); }
  if (vp && rva(_ReturnAddress()) == 0xFDABC0) { AcquireSRWLockExclusive(&flatLock); memcpy(flat, vp, sizeof flat); haveFlat = true; ReleaseSRWLockExclusive(&flatLock); }
  return camera(vp, all);
}
static void writeNotes() {
  const int all = noted, n = all < 3000 ? all : 3000; char path[MAX_PATH + 20]; folder(path); strcat(path, "\\frame.txt");
  FILE *f = fopen(path, "w"); if (!f) return;
  for (int i = 0; i < n; i++) { const Note &k = notes[i];
    if (k.kind == 1) fprintf(f, "%4d t%-6u %8X %p targets %d: %dx%d/%d %dx%d/%d depth %dx%d/%d\n", i, k.thread, k.from, k.t[0], k.n, k.w[0], k.h[0], k.f[0], k.w[1], k.h[1], k.f[1], k.w[2], k.h[2], k.f[2]);
    else fprintf(f, "%4d t%-6u %8X camera %.2f %.2f %.2f tan %.3f %.3f\n", i, k.thread, k.from, k.v[0], k.v[1], k.v[2], k.v[3], k.v[4]); }
  fclose(f); say(VISE_LOG_INFO, "PortalWorks: one frame written down, %d lines", n);
}
// The pixels themselves, into the folder PortalWorks-pictures: every picture of the mirror pass and every one that frame was drawn into.
static std::atomic<bool> saving{false}; static std::atomic<int> album{0}; // 0 asked by key, 1 the test window, 2 the first pair
static DWORD WINAPI savePictures(void *) {
  char dir[MAX_PATH + 20], path[MAX_PATH + 80]; folder(dir); sprintf(dir + strlen(dir), "\\pictures-%d", album.load()); CreateDirectoryA(dir, nullptr);
  int good = 0, bad = 0; const char *why = ""; float drawn = -1;
  auto keep = [&](uint8_t *t) { drawn = -1; if (alive) { if (const char *w = save::one(t, path, 0, &drawn)) { bad++; why = w; } else good++; } };
  static const uint32_t PASS[] = {0x76585A0, 0x76585A8, 0x76585B0, 0x76585B8, 0x76585C0, 0x76585C8, 0x76585D0, 0x76585D8, 0x76585E0, 0x76585E8, 0x76585F0, 0x76585F8, 0x76B8FF0, 0x76B8FF8, 0x76B9018};
  for (uint32_t a : PASS) if (uint8_t *t = *(uint8_t **)(base + a)) if ((t = *(uint8_t **)(t + 8))) { snprintf(path, sizeof path, "%s\\mirror-%X.raw", dir, a); keep(t);
    if (a == 0x76585E0) { say(VISE_LOG_INFO, "PortalWorks: check %d: scenery drawn on %.1f%% of the picture", album.load(), drawn); float tag = -1; int fmt = 0; snprintf(path, sizeof path, "%s\\mirror-tags.raw", dir); const char *w = alive ? save::one(t, path, 1, &tag, &fmt) : "stopping"; say(VISE_LOG_INFO, "PortalWorks: check %d: tags %s, depth format %d", album.load(), w ? w : "saved", fmt); }
    if (a == 0x76585E8 || a == 0x76B8FF0 || a == 0x76B8FF8) say(VISE_LOG_INFO, "PortalWorks: check %d: %s has light on %.1f%%", album.load(), a == 0x76585E8 ? "the lit picture" : "a finished picture", drawn); }
  std::vector<uint8_t *> had; const int n = noted < 3000 ? (int)noted : 3000;
  for (int i = 0; i < n && had.size() < 40; i++) for (int k = 0; k < 2; k++) { uint8_t *t = notes[i].t[k]; if (notes[i].kind != 1 || !t || notes[i].w[k] < 800 || notes[i].w[k] == 1728) continue;
    bool old = false; for (uint8_t *o : had) old |= o == t; if (old) continue; had.push_back(t); snprintf(path, sizeof path, "%s\\frame-%03d-%X-%d.raw", dir, i, notes[i].from, k); keep(t); }
  say(VISE_LOG_INFO, "PortalWorks: %d pictures saved, %d not (%s)", good, bad, why); saving = false; return 0;
}

// ---- the picture ----
// The game's list of flat pictures drawn over the screen this frame (scripts' DRAW_SPRITE ends up here): 400 of 50h bytes, then a count.
struct Sprite { void *texture; uint32_t a; float x1, y1, x2, y2, turn; uint32_t group; uint32_t b[2]; uint32_t colour; int32_t screen; uint32_t order; uint8_t kind, kind2, c[2]; uint32_t d; float u1, v1, u2, v2; };
static_assert(sizeof(Sprite) == 0x50 && offsetof(Sprite, x1) == 0xC && offsetof(Sprite, turn) == 0x1C && offsetof(Sprite, colour) == 0x2C && offsetof(Sprite, order) == 0x34 && offsetof(Sprite, kind) == 0x38 && offsetof(Sprite, u1) == 0x40, "sprite");
static const uint32_t INSIDE[2] = {0xFF5A2A05u, 0xFF052A5Au}; // what an opening shows without a picture
static const uint32_t SCENE = 0x5056; // a draw group the game never asks for: drawn by us, into the lit scene
static const uint32_t MINE = 0x49567450; // in a field the game leaves alone; +1 for the second portal
struct Shot { bool there = false; float k[4]; View from; Portal p; float box[4]; }; // a portal's last picture: how screen places turn into places in it, the camera it was for, the portal, and the part of the screen it was drawn for
static uint32_t frameIndex() { return *(uint32_t *)(base + 0xA210D10); }
static std::atomic<int> dim{255}, pick{0};
// The mirror pass draws into 76585E8 and then writes the finished picture into one of two others, in turns; mirrors show that one.
// The rest are only for looking: 0 the finished one, 1 the one before, 2 what is drawn into, 3.. the other targets of the pass.
static const uint32_t OTHERS[] = {0x76585E8, 0x76585E0, 0x76585F0, 0x76585F8, 0x76585A0, 0x76585B0, 0x76585C0, 0x76B9010, 0x76B9018, 0x76B9020, 0x76B9028};
static const int PICTURES = 2 + sizeof OTHERS / sizeof *OTHERS;
// The game keeps two finished pictures and writes them in turns ([1476B9000] = the next one). Here each portal has its own: the switch is set right before
// the picture is written (1425EED00). Following the game's own turns went wrong now and then, and a portal then showed the other one's picture for a frame.
static std::atomic<int> tellTurns{0};
static std::atomic<int> whose[2] = {{-1}, {-1}}, slot[2] = {{-1}, {-1}}; // whose picture each frame makes; which of the two each portal has, once it has one
static std::atomic<int> drawnFrame{-1};
typedef void (*Finish)(uint64_t, uint64_t, uint64_t, uint64_t); static Finish finish;
static void onFinish(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
  // This runs while the next frame may already be prepared, sooner or later depending on the frame rate: count by the frame being drawn ([14A210D14]).
  const int w = alive ? whose[*(uint32_t *)(base + 0xA210D14) & 1].load() : -1; if (w >= 0) base[0x76B9000] = (uint8_t)w;
  if (tellTurns > 0) { tellTurns--; say(VISE_LOG_INFO, "PortalWorks: finish update %u render %u drawn %d whose %d %d", *(uint32_t *)(base + 0xA210D10), *(uint32_t *)(base + 0xA210D14), drawnFrame.load(), whose[0].load(), whose[1].load()); }
  finish(a, b, c, d); if (w >= 0) slot[w] = w;
}
static uint8_t *pictureOf(int who) { const int s = slot[who]; if (s < 0) return nullptr; uint8_t *t = *(uint8_t **)(base + 0x76B8FF0 + 8 * s); return t ? *(uint8_t **)(t + 8) : nullptr; }
static uint8_t *picture() {
  const int p = pick; const uint8_t turn = base[0x76B9001] & 1; // the one finished last
  uint8_t *target = *(uint8_t **)(base + (p < 2 ? 0x76B8FF0u + 8u * (p ? turn ^ 1 : turn) : OTHERS[p - 2]));
  return target ? *(uint8_t **)(target + 8) : nullptr;
}
// Both the picture and the opening are straight lines on screen, so level strips with the right piece of the picture are exact.
static const float BEHIND = 5; // metres: about right for most of what is seen through a portal, exact for turning at any depth
static std::atomic<int> inScene{2}, sceneDraws{0}; static std::atomic<int> depthMode{2}; // 0 covers everything, 1 looks at the depth, 2 also writes it (else the sky, drawn later, paints over the portal)
static Slope slopes[2][2]; // for each of the two frames in the works and each portal: the depth of its surface over the screen
// shot null: one plain colour instead of the picture.
static void show(const P2 *o, int n, const Shot *shot, const View &v, const Portal *p, int who, uint32_t colour = 0, uint32_t most = 220) {
  const float *k = shot ? shot->k : nullptr;
  uint8_t *texture = k ? picture() : nullptr;
  if (k && (!texture || !*(void **)(texture + 0x28))) k = nullptr, texture = nullptr; // no picture yet: its plain colour
  uint8_t *list = base + 0x92C76F0 + 0x7D08 * (size_t)frameIndex(); uint32_t &count = *(uint32_t *)(list + 0x7D00);
  if (count > 340) return;
  const uint32_t room = 380 - count;
  float top = 1, low = 0; for (int i = 0; i < n; i++) { if (o[i].y < top) top = o[i].y; if (o[i].y > low) low = o[i].y; }
  uint32_t want = (uint32_t)((low - top) * 720) + 1; if (want > room) want = room; if (want > most) want = most;
  if (p) slopes[frameIndex() & 1][who] = slopeOf(v, *p); // without a portal it is the crosshair: always on top
  const float step = (low - top) / want; const uint32_t c = (uint32_t)dim.load();
  for (uint32_t i = 0; i < want; i++) {
    float l, r; const float y = top + step * i; if (!span(o, n, y + step * 0.5f, l, r)) continue;
    Sprite &s = ((Sprite *)list)[count]; memset(&s, 0, sizeof s);
    s.texture = texture; s.a = MINE + who + (k ? 0 : 4); s.x1 = l; s.x2 = r; s.y1 = y; s.y2 = y + step; s.colour = k ? 0xFF000000u | c << 16 | c << 8 | c : colour; s.screen = -1; s.order = 0x24; s.kind = 4; s.kind2 = 1; s.group = p && inScene ? SCENE : 0;
    if (k) { P2 a{l, y + step * 0.5f}, b{r, a.y}, c1{(l + r) * 0.5f, y}, c2{c1.x, y + step}; const bool same = len(shot->from.at - v.at) < 1e-6f && len(shot->from.ahead - v.ahead) < 1e-7f;
      if (!same) { P2 e[4]; if (backThen(v, shot->from, shot->p, a, e[0], BEHIND) && backThen(v, shot->from, shot->p, b, e[1], BEHIND) && backThen(v, shot->from, shot->p, c1, e[2], BEHIND) && backThen(v, shot->from, shot->p, c2, e[3], BEHIND)) a = e[0], b = e[1], c1 = e[2], c2 = e[3];
        const float *x = shot->box; for (P2 *q : {&a, &b, &c1, &c2}) { q->x = q->x < x[0] ? x[0] : q->x > x[2] ? x[2] : q->x; q->y = q->y < x[1] ? x[1] : q->y > x[3] ? x[3] : q->y; } } // nothing was drawn beyond it
      s.u1 = a.x * k[0] + k[2], s.u2 = b.x * k[0] + k[2], s.v1 = c1.y * k[1] + k[3], s.v2 = c2.y * k[1] + k[3]; }
    count++; strips++;
  }
}
// Just before the list is drawn, on the drawing side: by now this frame's picture is finished.
typedef void (*DrawList)(uint8_t *, uint32_t, uint32_t); static DrawList drawList;
// The views hold the scene's light as it is (up to 50 and more in the sun), so they belong in the scene picture before the game fits it to the screen:
// that also puts them through its sharpening and made-up frames like everything else. 1404ADE10 makes the scene the target; called from 14125912D it is
// lit and still unused (from 14130553B, later, it has been used already and nothing drawn there is ever seen). The rims stay in the late list.
static void (*drawOne)(uint8_t *, uint32_t, uint32_t) = nullptr; // one entry of the list

static void dress(uint8_t *list, bool late) {
  const uint32_t n = *(uint32_t *)(list + 0x7D00); uint8_t *t[2] = {pick ? picture() : pictureOf(0), pick ? picture() : pictureOf(1)}; const uint32_t c = (uint32_t)dim.load();
  for (uint32_t i = 0; i < n && i < 400; i++) { Sprite &s = ((Sprite *)list)[i]; const uint32_t w = s.a - MINE; if (w > 1) continue; s.texture = t[w]; s.colour = t[w] ? 0xFF000000u | c << 16 | c << 8 | c : INSIDE[w]; if (late) s.group = t[w] && inScene ? SCENE : 0; } // no picture of its own yet: just its colour
}
static std::atomic<int> tellState{0};
static void state(const char *where, uint8_t *x) { // what the last draw on this context was made with
  if (!x || tellState <= 0) return; tellState--; const float *v = (float *)(x + 0x12338); const int32_t *c = (int32_t *)(x + 0x12350); char t[80]; int n = 0; for (int i = 0; i < 9; i++) n += sprintf(t + n, "%d ", x[0x1237C + i]);
  say(VISE_LOG_INFO, "PortalWorks: state %s pipe %p effect %p view %.0f %.0f %.0f %.0f %.2f %.2f cut %d %d %d %d depth %X blend %X raster %X stencil %X near %s", where, *(void **)(x + 0x32148), *(void **)(x + 0x12330), v[0], v[1], v[2], v[3], v[4], v[5], c[0], c[1], c[2], c[3], *(uint16_t *)(x + 0x1236E), *(uint16_t *)(x + 0x12378), x[0x1236C], *(uint32_t *)(x + 0x12368), t);
}
// ---- the burning edge ----
struct Burning { bool on = false; View v; Portal p; }; static Burning burning[2][2]; // for each of the two frames in the works and each portal
static std::atomic<float> power{26}, askedPower{0}; // how bright full colour is, in the scene's light: a sunlit wall is about 20
static double seconds() { static LARGE_INTEGER per{}, first{}; LARGE_INTEGER t; QueryPerformanceCounter(&t); if (!per.QuadPart) { QueryPerformanceFrequency(&per); first = t; } return (double)(t.QuadPart - first.QuadPart) / per.QuadPart; }
// Light added to the picture. Colours stop at 1, but the blend's own factor (context +12310h) does not: it carries the brightness.
static uint16_t adding() {
  static int made = -1; if (made < 0) { uint8_t d[0x44] = {}; d[4] = 1; d[5] = 14; d[6] = 2; d[7] = 1; d[8] = 1; d[9] = 2; d[10] = 1; d[11] = 7; for (int i = 1; i < 8; i++) { const uint8_t none[8] = {0, 2, 1, 1, 2, 1, 1, 15}; memcpy(d + 4 + 8 * i, none, 8); }
    made = ((uint32_t(*)(uint8_t *))(base + 0x1819250))(d) & 0xFFFF; say(VISE_LOG_INFO, "PortalWorks: glow blend %X", made); }
  return (uint16_t)made;
}
static std::atomic<int> glowPieces{0};
static long long tick(); static double ms(long long t);
// The portal device: how it stands in each of the two frames in the works.
struct Shown { bool on = false; View v; gun::Look l; gun::Shot shots[4]; double t = 0; float light = 26; }; static Shown shown[2];
static gun::Model model; static SRWLOCK modelLock = SRWLOCK_INIT; static std::atomic<int> gunPieces{0}, gunDraws{0};
static uint16_t covering() { // takes the place of what is there; the blend's factor is the light
  static int made = -1; if (made < 0) { uint8_t d[0x44] = {}; d[4] = 1; d[5] = 14; d[6] = 1; d[7] = 1; d[8] = 1; d[9] = 2; d[10] = 1; d[11] = 7; for (int i = 1; i < 8; i++) { const uint8_t none[8] = {0, 2, 1, 1, 2, 1, 1, 15}; memcpy(d + 4 + 8 * i, none, 8); }
    made = ((uint32_t(*)(uint8_t *))(base + 0x1819250))(d) & 0xFFFF; say(VISE_LOG_INFO, "PortalWorks: gun blend %X", made); }
  return (uint16_t)made;
}
static bool anythingHeld(int f) { if (!shown[f].on) return false; if (shown[f].l.on) return true; for (const gun::Shot &s : shown[f].shots) if (shown[f].t - s.t < 1) return true; return false; }
static void drawGun(uint8_t *x, int f, uint16_t lookOnly) { // last: it is nearer than any portal, and only the scene's own things may cover it
  const uint64_t effect = *(uint64_t *)(base + 0x8FDC4F8), layout = *(uint64_t *)(base + 0x9DD6F38); if (!effect || !layout || !anythingHeld(f)) return; const Shown &g = shown[f]; const long long a = tick();
  uint64_t &changed = *(uint64_t *)(x + 0x12520); float *factor = (float *)(x + 0x12310), factor0[4]; memcpy(factor0, factor, 16); const uint16_t blend0 = *(uint16_t *)(x + 0x12378); const uint8_t shape0 = x[0x1237D]; const uint64_t layout0 = *(uint64_t *)(x + 0x12320); int pieces = 0;
  auto pour = [&](const Vert *v, int n, uint16_t blend, float light) {
    ((void (*)(uint64_t, uint8_t *, uint32_t, uint32_t))(base + 0x54793F0))(effect, x, base[0x8FDC500], 0); *(uint64_t *)(x + 0x12748) = 0;
    *(uint64_t *)(x + 0x12320) = layout; x[0x1237D] = 5; *(uint16_t *)(x + 0x12378) = blend; *(uint16_t *)(x + 0x1236E) = lookOnly; x[0x1236C] = 1; for (int i = 0; i < 4; i++) factor[i] = light;
    changed |= 0x800000 | 0x40000 | 0x200000 | 0x180000 | 0x4000000; uint32_t first = 0; void *to = ((void *(*)(uint8_t *, uint32_t, uint32_t, uint32_t *))(base + 0x517A290))(x, n, sizeof(Vert), &first);
    if (to) { memcpy(to, v, n * sizeof(Vert)); ((void (*)(uint8_t *, uint32_t, uint32_t, uint32_t))(base + 0x4F54050))(x, n, 1, first); pieces++; } ((void (*)(uint8_t *))(base + 0x517A220))(x); };
  const uint16_t solid = covering(), add = adding(); AcquireSRWLockShared(&modelLock);
  gun::solid(model, g.v, g.l, [&](const Vert *v, int n) { pour(v, n, solid, g.l.light * gun::SCALE); });
  gun::light(model, g.v, g.l, g.shots, 4, g.t, [&](const Vert *v, int n) { pour(v, n, add, g.light); }); ReleaseSRWLockShared(&modelLock);
  memcpy(factor, factor0, 16); *(uint16_t *)(x + 0x12378) = blend0; x[0x1237D] = shape0; *(uint64_t *)(x + 0x12320) = layout0; changed |= 0x800000 | 0x40000 | 0x200000 | 0x4000000; gunPieces = pieces; gunDraws++;
  static double sum = 0, worst = 0; static int n = 0; const double d = ms(tick() - a); sum += d; worst = max(worst, d); if (++n == 600) { say(VISE_LOG_INFO, "PortalWorks: gun: %d pieces, %.2f ms a picture, worst %.2f", pieces, sum / n, worst); sum = worst = 0; n = 0; }
}
static void burnEdges(uint8_t *x, int f, uint16_t lookOnly) { // called between the scene pieces and putting everything back
  const uint64_t effect = *(uint64_t *)(base + 0x8FDC4F8), layout = *(uint64_t *)(base + 0x9DD6F38); if (!effect || !layout || !(burning[f][0].on || burning[f][1].on)) return;
  const uint16_t add = adding(); uint64_t &changed = *(uint64_t *)(x + 0x12520); float *factor = (float *)(x + 0x12310), factor0[4]; memcpy(factor0, factor, 16); const uint16_t blend0 = *(uint16_t *)(x + 0x12378); const uint8_t shape0 = x[0x1237D]; const uint64_t layout0 = *(uint64_t *)(x + 0x12320);
  const float light = askedPower > 0 ? askedPower.load() : power.load(), now_ = (float)seconds(); int pieces = 0;
  for (int w = 0; w < 2; w++) if (burning[f][w].on) glow(burning[f][w].v, burning[f][w].p, w, now_ + w * 11.3f, [&](const Vert *v, int n) {
    ((void (*)(uint64_t, uint8_t *, uint32_t, uint32_t))(base + 0x54793F0))(effect, x, base[0x8FDC500], 0); *(uint64_t *)(x + 0x12748) = 0;
    *(uint64_t *)(x + 0x12320) = layout; x[0x1237D] = 5; *(uint16_t *)(x + 0x12378) = add; *(uint16_t *)(x + 0x1236E) = lookOnly; x[0x1236C] = 1; for (int i = 0; i < 4; i++) factor[i] = light;
    changed |= 0x800000 | 0x40000 | 0x200000 | 0x180000 | 0x4000000; uint32_t first = 0; void *to = ((void *(*)(uint8_t *, uint32_t, uint32_t, uint32_t *))(base + 0x517A290))(x, n, sizeof(Vert), &first);
    if (to) { memcpy(to, v, n * sizeof(Vert)); ((void (*)(uint8_t *, uint32_t, uint32_t, uint32_t))(base + 0x4F54050))(x, n, 1, first); pieces++; } ((void (*)(uint8_t *))(base + 0x517A220))(x); });
  memcpy(factor, factor0, 16); *(uint16_t *)(x + 0x12378) = blend0; x[0x1237D] = shape0; *(uint64_t *)(x + 0x12320) = layout0; changed |= 0x800000 | 0x40000 | 0x200000 | 0x4000000; glowPieces = pieces;
}
typedef void (*ToScene)(void *, uint32_t, uint32_t, uint32_t); static ToScene toScene;
static void onToScene(void *context, uint32_t a, uint32_t b, uint32_t c) {
  const uint32_t from = rva(_ReturnAddress()); toScene(context, a, b, c);
  if (!alive || !inScene) return; if (from != 0x125912D) return;
  uint8_t *list = base + 0x92C76F0 + 0x7D08 * (size_t)(*(uint32_t *)(base + 0xA210D14) & 1); if (*(uint32_t *)(list + 0x7D00) > 400) return;
  dress(list, false); uint8_t *x = (uint8_t *)context; if (!x || !drawOne) return;
  { bool any = false; const uint32_t m = *(uint32_t *)(list + 0x7D00); for (uint32_t i = 0; i < m && !any; i++) any = ((Sprite *)list)[i].group == SCENE; if (!any && !anythingHeld(*(uint32_t *)(base + 0xA210D14) & 1)) return; }
  const int how = depthMode; if (how == 2) toScene(context, a, 0, c); // the third one: depth only for reading; the game itself uses both forms
  // Every piece has its portal's true depth, so whatever is nearer covers it.
  alignas(16) uint8_t mine[0x730]; AcquireSRWLockShared(&flatLock); const bool have = haveFlat; memcpy(mine, flat, sizeof mine); ReleaseSRWLockShared(&flatLock); if (!have) return;
  uint8_t view0[24]; memcpy(view0, x + 0x12338, 24); memcpy(mine + 0x718, view0, 24); void *const before = camera(mine, 1);
  uint64_t &changed = *(uint64_t *)(x + 0x12520); const uint32_t n = *(uint32_t *)(list + 0x7D00); const int f = *(uint32_t *)(base + 0xA210D14) & 1; int set = -1;
  // 1236E is the depth setting: the game's own "look, don't write" (14909EBC0). 6, which the flat list uses, does not look at all.
  uint16_t &depth = *(uint16_t *)(x + 0x1236E); uint8_t &raster = x[0x1236C]; const uint16_t depth0 = depth, look = how == 0 ? 6 : *(uint16_t *)(base + (how == 2 ? 0x9188C68 : 0x909EBC0)); const uint8_t raster0 = raster;
  // Two depth pictures: this step's own copy ([149188B78]) and the main one ([147665BC0]), which glass, sky and all that is drawn later look at. Both must know.
  for (int pass = 0; pass < (how == 2 ? 2 : 1); pass++) { if (pass) toScene(context, 0, 0, c), set = -1;
  for (uint32_t i = 0; i < n && i < 400; i++) { const Sprite &q = ((Sprite *)list)[i]; if (q.group != SCENE) continue; const int w = q.a - MINE & 1;
    if (w != set) { const Slope &p = slopes[f][w]; for (int o : {0x80, 0x2C0}) { float *m = (float *)(mine + o); m[2] = p.x; m[6] = p.y; m[14] = p.c; } camera(mine, 1); set = w; } // the whole surface at its true distance
    depth = look; raster = 1; changed |= 0x180000; drawOne(list + 0x50 * i, SCENE, 4); } }
  if (inScene == 2 && askedPower >= 0) { for (int o : {0x80, 0x2C0}) { float *m = (float *)(mine + o); m[2] = m[6] = m[14] = 0; m[10] = 1; } camera(mine, 1); burnEdges(x, f, *(uint16_t *)(base + 0x909EBC0)); drawGun(x, f, *(uint16_t *)(base + 0x909EBC0)); } // every point brings its own depth
  state("scene", x); if (how == 2) toScene(context, a, b, c); camera((uint8_t *)before, 1); memcpy(x + 0x12338, view0, 24); depth = depth0; raster = raster0; changed |= 0x8180000; sceneDraws++;
}
// The game crashed twice in the first pictures of the world while drawing this list (144D9F043: a picture's memory was gone). If it does again, the log
// says what was in the list, so that it can be traced to whoever drew it. The crash itself is left to the game.
static int listTell(EXCEPTION_POINTERS *e, const uint8_t *list, uint32_t group, uint32_t order) {
  static std::atomic<bool> told{false}; if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || told.exchange(true)) return EXCEPTION_CONTINUE_SEARCH;
  const uint32_t n = *(uint32_t *)(list + 0x7D00); say(VISE_LOG_ERROR, "PortalWorks: the game failed at %llX while drawing its flat pictures: %u of them, group %X, order %u", (unsigned long long)((uint8_t *)e->ExceptionRecord->ExceptionAddress - base), n, group, order);
  auto peek = [](const void *p) { uint64_t v = 0; SIZE_T got = 0; return p && ReadProcessMemory(GetCurrentProcess(), p, &v, 8, &got) && got == 8 ? v : 0xBADull; };
  uint8_t *before = nullptr; int lines = 0; for (uint32_t i = 0; i < n && i < 400 && lines < 40; i++) { const Sprite &q = ((const Sprite *)list)[i]; if (i && (uint8_t *)q.texture == before) continue; before = (uint8_t *)q.texture; lines++;
    const uint64_t view = before ? peek(before + 0x28) : 0; say(VISE_LOG_ERROR, "PortalWorks:  %u: picture %p, name %llX, view %llX -> %llX, ours %d, at %.3f %.3f to %.3f %.3f, colour %08X, kind %X, group %X, order %X", i, before, before ? (unsigned long long)peek(before + 8) : 0ull, (unsigned long long)view, view > 0xFFFF ? (unsigned long long)peek((void *)view) : 0ull, (uint32_t)q.a - MINE < 8, q.x1, q.y1, q.x2, q.y2, (uint32_t)q.colour, (uint32_t)q.kind, (uint32_t)q.group, (uint32_t)q.order); }
  return EXCEPTION_CONTINUE_SEARCH; }
static void drawListTold(uint8_t *list, uint32_t group, uint32_t order) { __try { drawList(list, group, order); } __except (listTell(GetExceptionInformation(), list, group, order)) {} }
static void onDrawList(uint8_t *list, uint32_t group, uint32_t order) {
  if (alive) {
    const int f = (int)((list - (base + 0x92C76F0)) / 0x7D08);
    if (f == 0 || f == 1) drawnFrame = f;
    dress(list, true);
  }
  drawListTold(list, group, order); if (tellState > 90 && group == 0 && order == 4) state("late after", probe::context());
}
static View viewOf(const uint8_t *vp) { // a game camera: right, up, back, place
  View v; v.right = {*(float *)(vp + 0xC0), *(float *)(vp + 0xC4), *(float *)(vp + 0xC8)}; v.up = {*(float *)(vp + 0xD0), *(float *)(vp + 0xD4), *(float *)(vp + 0xD8)};
  v.ahead = -V3{*(float *)(vp + 0xE0), *(float *)(vp + 0xE4), *(float *)(vp + 0xE8)}; v.at = {*(float *)(vp + 0xF0), *(float *)(vp + 0xF4), *(float *)(vp + 0xF8)};
  v.tanX = *(float *)(vp + 0x6F0); v.tanY = *(float *)(vp + 0x6F4); return v;
}

static V3 get(const float *p) { return {p[0], p[1], p[2]}; }
static void put(float *p, V3 v) { p[0] = v.x; p[1] = v.y; p[2] = v.z; }

typedef Record *(*GetRecord)(); typedef uint8_t (*IsActive)(); typedef void (*Update)(uint8_t *); typedef void (*Matrix)(float *);
typedef void (*Shear)(uint8_t *, float, float); typedef void (*ShearBoth)(uint8_t *, float, float, float, float);
static GetRecord getRecord; static IsActive isActive; static Update update; static Matrix matrix; static Shear shear; static ShearBoth shearBoth;

// Corners the way the game wants them: cross(c0 - c1, c2 - c1) points out of the surface, else all that is in view counts as out of view.
static void fill(Record &r, const Portal &p, const V3 c[4]) {
  memset(&r, 0, sizeof r); r.id = 1; r.scale = 1; r.flags = 0x300; r.visible = 1;
  static const int same[4] = {0, 1, 2, 3}, back[4] = {1, 0, 3, 2}; const int *order = dot(cross(c[0] - c[1], c[2] - c[1]), p.f.normal) > 0 ? same : back;
  for (int i = 0; i < 4; i++) { const V3 v = c[order[i]]; put(r.corner[i], v); put(r.quad[i], v); r.corner[i][3] = r.quad[i][3] = 1; }
  // The matrix (1425EF070): a level direction, the third axis and the normal. The game mirrors its camera with that normal.
  const V3 n = p.f.normal, t = std::fabs(n.z) < 0.99f ? V3{-n.y, n.x, 0} : V3{0, -n.z, n.y}; put(r.matrix, t); put(r.matrix + 4, cross(n, -t)); put(r.matrix + 8, n);
  const Plane pl = planeOf(p); put(r.plane, pl.n); r.plane[3] = pl.d;
}
// The game's mirror as a portal: its corners give the opening, its plane which way it faces.
static bool fromMirror(const Record &r, Portal &p) {
  V3 c[4]; for (int i = 0; i < 4; i++) { c[i] = get(r.corner[i]); if (!finite(c[i])) return false; }
  const V3 n = unit(get(r.plane)), mid = (c[0] + c[1] + c[2] + c[3]) * 0.25f;
  if (std::fabs(len(get(r.plane)) - 1) > 0.05f) return false;
  p.f = frameOn(mid, n, {0, 0, 1}); p.halfW = p.halfH = 0;
  for (V3 v : c) { p.halfW = max(p.halfW, std::fabs(dot(v - mid, p.f.right))); p.halfH = max(p.halfH, std::fabs(dot(v - mid, p.f.up))); }
  return p.halfW > 0.01f && p.halfH > 0.01f;
}

// One view per picture: through the portal that is in sight, the nearer one of two. Bits of hidden: blue, orange is behind something.
static std::atomic<int> hidden{0}; static std::atomic<bool> aiming{false}; static std::atomic<uint32_t> dot_{0xFFFFFFFF};
static int choose(Wish &w, const View &v) { // which portal gets this frame's view: 0 in, 1 out, -1 none; both in sight: in turns
  static int last = 1;
  if (!w.on || w.entryIsMirror) return -1;
  P2 o[12]; const int h = hidden; const bool a = !(h & 1) && outline(v, w.in, o) > 0, b = !(h & 2) && outline(v, w.out, o) > 0;
  if (!a && !b) { w.on = false; return -1; }
  last = a && b ? 1 - last : a ? 0 : 1;
  if (last) { const Portal p = w.in; w.in = w.out; w.out = p; }
  return last;
}
static uint8_t onIsActive() {
  Wish w = alive ? now() : Wish{};
  if (!w.on || w.entryIsMirror) return isActive();
  if (updating) return cur.on ? 1 : 0; // the same answer all through one update
  choose(w, viewOf(base + 0xA94BBB0 + 0x730 * (size_t)frameIndex())); return w.on; // asked before the update, so it can't wait for that
}
static Record *onGetRecord() {
  if (!alive) return getRecord();
  if (updating) return cur.on && !cur.entryIsMirror ? &entryRec : getRecord();
  return live ? &(culling ? cullRec : exitRec)[exitAt] : getRecord();
}
// What the shaders measure places from (as 144F2B0E0 reads it): a place inside a square of 32 m and the square's two numbers.
static V3 origin() { const uint8_t *p = base + 0xA02CF70; const float *f = (const float *)p; const int16_t *t = (const int16_t *)(p + 12); return {f[0] + 32.f * t[0], f[1] + 32.f * t[1], f[2]}; }
// Which suspect is taken out, for finding faults: 0 none, 1 the plane that cuts what is drawn, 2 everything of ours (a plain mirror, outdoors), 3 the shaders' hiding planes.
static std::atomic<int> trying{0};
// Called once per picture with the reflected camera, before anything uses it: rows right, up or forward, and place.
static void onMatrix(float *m) {
  if (updating && cur.on && cur.plain) { lastCam = mainCam = get(m + 12); views++; }
  else if (updating && cur.on) {
    const V3 n = cur.in.f.normal; Frame main;
    main.right = -reflect(get(m), n); main.normal = reflect(get(m + 4), n); main.up = reflect(get(m + 8), n); // the camera before the game mirrored it
    main.at = get(m + 12); main.at = main.at - n * (2 * dot(main.at - cur.in.f.at, n));
    const Frame c = through(cur.in, cur.out, main);
    put(m, c.right); put(m + 4, c.normal); put(m + 8, c.up); put(m + 12, c.at);
    lastCam = c.at; mainCam = main.at; views++;
    const V3 d = main.at - c.at, h = len(d) > 1e-3f ? unit(d) : cur.out.f.normal; Record &r = cullRec[exitAt]; put(r.plane, h); r.plane[3] = -dot(h, (main.at + c.at) * 0.5f); // same place: any plane through it will do
  }
  matrix(m);
}
// The game fits the picture to the opening. Its mirrored picture is turned left to right; ours is not.
static bool mine(uint8_t *vp) { return updating && cur.on && !cur.plain && vp; }
static void onShear(uint8_t *vp, float x, float y) { shear(vp, mine(vp) ? -x : x, y); }
static void onShearBoth(uint8_t *vp, float x, float y, float px, float py) { shearBoth(vp, mine(vp) ? -x : x, y, mine(vp) ? -px : px, py); }

// What is in view is worked out (14329B720) from the main camera mirrored in the record's plane. The camera behind the exit is that
// mirror picture for another plane: the one half way between the two. The exit's own plane goes back in afterwards.
typedef void (*Cull)(uint8_t *, uint8_t *); static Cull cull;
static void onCull(uint8_t *vp, uint8_t *out) {
  const bool ours = alive && live && !updating; culling = ours; cull(vp, out); culling = false;
  if (ours) memcpy(out + 0x620, exitRec[exitAt].plane, 16);
}
// The gbuffer step (14329C100) switches its cutting plane on here.
typedef void (*CutOn)(uint32_t); static CutOn cutOn;
static thread_local uint32_t cutting; static void onCutOn(uint32_t on) { cutting = on; cutOn(alive && live && trying == 1 && rva(_ReturnAddress()) == 0x329C25B ? 0 : on); }
// The pass starts by clearing its pictures (1425E6C90), in one of two ways. Yes here: depth becomes the picture's own 1.0. No: depth becomes 0.
// Depth runs from 1 (near) to 0 (far) and everything is drawn with "nearer or equal", so after the first way nothing can be drawn at all.
typedef uint8_t (*Whole)(); static Whole whole; static std::atomic<bool> farClear{true};
static uint8_t onWhole() { return alive && live && farClear ? 0 : whole(); }
// Mirrors leave out the outdoors, buildings and roads included, unless this says otherwise. Only the mirror's own code asks (14329B680, 141336F70, 140CDFDD0).
typedef uint8_t (*Outdoors)(); static Outdoors outdoors;
static uint8_t onOutdoors() { return alive && (updating ? cur.on : live.load()) ? 1 : outdoors(); }
// What the game's search made of our view: its settings (8 = outdoors too), the part of the outdoors in sight, and how many groups are drawn.
static std::atomic<int> most_{0};
static int groups() {
  uint8_t *ph = *(uint8_t **)(base + 0x8012A58); if (!ph) return 0; const uint32_t id = *(uint32_t *)(ph + 0xC); if (id > 50) return 0; int n = 0;
  for (int i = 0; i < 2; i++) if (uint8_t *l = *(uint8_t **)(base + 0x97DFE58 + 0x548 * i + 0x210 + 24 * id)) { int k = 0; for (int o : {0x24, 0x54, 0x84, 0xB4, 0xE4, 0x144}) { const int c = *(int *)(l + o); if (c > 0 && c < 100000) k += c; } n = k > n ? k : n; }
  return n;
}
static void saySearch() {
  uint8_t *ph = *(uint8_t **)(base + 0x8012A58); if (!ph) return; const uint32_t id = *(uint32_t *)(ph + 0xC); const int n = *(uint16_t *)(base + 0x854FE80);
  for (int i = 0; i < n && i < 40; i++) { uint8_t *v = base + 0x8528500 + 0xB50 * (size_t)i; if (*(uint32_t *)(v + 0x718) != id) continue; const int slot = *(int16_t *)(v + 0x724); if (slot < 0 || slot > 3) return;
    say(VISE_LOG_INFO, "PortalWorks: search settings %llX kinds %X, outdoors window %016llX, up to %d groups drawn", *(unsigned long long *)(v + 0x708), *(uint32_t *)(v + 0x720), *(unsigned long long *)(base + 0x7528F80 + 0x2010 * (size_t)slot), most_.exchange(0)); return; }
  say(VISE_LOG_INFO, "PortalWorks: our view is not in the game's search (%d views)", n);
}
static float apart = 0; static float lastK[4]; static P2 lastShape[4];
// The edge itself is all glow.hpp; here only what it needs is put down for the drawing side.
static void rim(const Portal &p, const View &v, int who) {
  if (std::fabs(side(p, v.at)) < 0.02f) return; Burning &b = burning[frameIndex() & 1][who]; b.v = v; b.p = p; b.on = true;
}
static void portals(const Wish &w, const View &v, const Shot *shots) { // the farther one first, each with its last picture
  burning[frameIndex() & 1][0].on = burning[frameIndex() & 1][1].on = false;
  const int first = w.has[0] && w.has[1] && len(w.out.f.at - v.at) > len(w.in.f.at - v.at) ? 1 : 0; P2 o[MOST]; float tall[2] = {0, 0};
  for (int j = 0; j < 2; j++) if (w.has[j] && !(hidden & (1 << j))) { const int n = oval(v, j ? w.out : w.in, 1.02f, o); float top = 1, low = 0; for (int i = 0; i < n; i++) top = o[i].y < top ? o[i].y : top, low = o[i].y > low ? o[i].y : low; if (n && low > top) tall[j] = low - top; }
  for (int i = 0; i < 2; i++) { const int j = first ^ i; const Portal &p = j ? w.out : w.in; if (!w.has[j] || (hidden & (1 << j) && side(p, v.at) > 0)) continue; // its own wall is always in the way from behind: the depth sorts that out
    const Shot *s = shots[j].there && len(shots[j].p.f.at - p.f.at) < 1e-3f && dot(shots[j].p.f.normal, p.f.normal) > 0.9999f ? &shots[j] : nullptr; const uint32_t used = *(uint32_t *)(base + 0x92C76F0 + 0x7D08 * (size_t)frameIndex() + 0x7D00);
    if (const int n = oval(v, p, 1.02f, o)) { // pieces are shared out by height on screen; room is kept for the other one's and both rims
      const uint32_t most = !s ? 40 : i == 0 && tall[1 - j] > 0 ? (uint32_t)(20 + 180 * tall[j] / (tall[0] + tall[1])) : used < 270 ? 325 - used > 220 ? 220 : 325 - used : 40; show(o, n, s, v, &p, j, INSIDE[j], most); }
    else if (const int m = oval(v, p, 1.02f, o, true)) show(o, m, nullptr, v, &p, j, INSIDE[j], 60); // from behind: solid
    rim(p, v, j); }
}
static void crosshair() {
  const float a = 9.f / 16; auto box = [&](float r, uint32_t c) { const P2 o[4] = {{0.5f - r * a, 0.5f - r}, {0.5f + r * a, 0.5f - r}, {0.5f + r * a, 0.5f + r}, {0.5f - r * a, 0.5f + r}}; show(o, 4, nullptr, eye, nullptr, 0, c, 1); };
  box(0.0036f, 0xFF000000u); box(0.0022f, dot_);
}
// The room a place is in. The game looks for things from the room in the record's first field; with none there it takes the player's room, so with the
// player outdoors nothing inside a building is found: no ceilings, no floors, only its shell. Loaded interiors: list at [149E576C8] (+0 first, +8 size of
// one, +Ch how many there is room for), each with its box at +70h/+80h and the interior at +C8h; that has its rooms at +118h (50h each: box, then at +20h the pointer the game means by a room;
// checked against live rooms), their number at +110h, and the way back to the list at +188h. Room 0 is "none of the rooms". Outdoors is [149E52030].
static size_t readable(const void *p, void *to, size_t n) { SIZE_T got = 0; ReadProcessMemory(GetCurrentProcess(), p, to, n, &got); return got; }
static uint64_t roomAt(V3 p) {
  uint64_t outside = 0, list = 0; readable(base + 0x9E52030, &outside, 8); readable(base + 0x9E576C8, &list, 8); struct { uint64_t first; uint32_t size, most; } l; if (!list || readable((void *)list, &l, 16) != 16 || !l.first || l.size < 0xD0 || l.size > 0x1000 || l.most > 20000) return outside;
  static std::vector<uint8_t> all; all.resize((size_t)l.size * l.most); const size_t got = readable((void *)l.first, all.data(), all.size()); uint64_t best = outside; float least = 1e12f;
  auto within = [&](const float *lo, const float *hi) { return p.x >= lo[0] && p.y >= lo[1] && p.z >= lo[2] && p.x <= hi[0] && p.y <= hi[1] && p.z <= hi[2]; };
  for (size_t o = 0; o + l.size <= got; o += l.size) { const uint8_t *e = &all[o]; if (!within((const float *)(e + 0x70), (const float *)(e + 0x80))) continue;
    const uint64_t inside = *(const uint64_t *)(e + 0xC8); static uint8_t in[0x400]; if (inside < 0x10000 || inside & 7 || readable((void *)inside, in, sizeof in) != sizeof in) continue;
    if (*(uint64_t *)(in + 0x188) != l.first + o || !(in[0x3FC] & 0x80)) continue; // not loaded, or not this one any more
    const uint32_t n = *(uint32_t *)(in + 0x110); const uint64_t rooms = *(uint64_t *)(in + 0x118); if (n > 64 || !rooms) continue;
    for (uint32_t i = 1; i < n; i++) { float b[8]; if (readable((void *)(rooms + 0x50 * (uint64_t)i), b, 32) != 32 || !within(b, b + 4)) continue; const float size = (b[4] - b[0]) * (b[5] - b[1]) * (b[6] - b[2]); uint64_t node = 0; if (size < least && readable((void *)(rooms + 0x20 + 0x50 * (uint64_t)i), &node, 8) == 8 && node) least = size, best = node; } }
  return best;
}
static uint64_t roomOf(const Portal &p) { // looked up again when the portal moves, and now and then, as interiors come and go
  static struct { V3 at{1e9f, 0, 0}; uint64_t room = 0; int age = 0; } kept[2]; static int next; int i = len(p.f.at - kept[0].at) < 1e-3f ? 0 : len(p.f.at - kept[1].at) < 1e-3f ? 1 : -1; if (i < 0) i = next ^= 1; // both portals' exits take turns
  V3 &at = kept[i].at; uint64_t &room = kept[i].room; int &age = kept[i].age; if (len(p.f.at - at) < 1e-3f && ++age < 20) return room;
  const uint64_t was = room; room = roomAt(p.f.at + p.f.normal * 0.4f); at = p.f.at; age = 0; if (room != was) { uint64_t outside = 0; readable(base + 0x9E52030, &outside, 8); say(VISE_LOG_INFO, "PortalWorks: the exit is %s (%llX)", room == outside ? "outdoors" : "in a room", (unsigned long long)room); } return room;
}
// ---- quality ---- The pictures are the screen's size times a factor the game keeps for each of its reflection settings. It reads that factor when it
// makes the pictures and again for every frame, so ours is only taken up at the moment the pictures are made (at the start, or when graphics settings
// change). Kept in the process too, for when this file is swapped while the game runs.
static std::atomic<int> wanted{0}; static float inUse = 0; // percent, 0: the game's own; the factor the pictures were made with
typedef float *(*Factor)(uint32_t); static Factor factor; typedef void (*Make)(uint32_t); static Make makePictures;
static float *onFactor(uint32_t level) { return inUse > 0 ? &inUse : factor(level); }
static void onMake(uint32_t level) {
  const int q = alive ? wanted.load() : 0; inUse = q / 100.f; char t[16]; snprintf(t, sizeof t, "%d", q); SetEnvironmentVariableA("PORTALWORKS_QUALITY", t);
  makePictures(level); slot[0] = slot[1] = -1; say(VISE_LOG_INFO, "PortalWorks: pictures made at quality %d (game's level %u)", q, level);
}
static int allowed(int q) { return q <= 0 ? 0 : q < 30 ? 30 : q > 100 ? 100 : q; }
static void setQuality(int q) { char d[MAX_PATH + 20]; folder(d); strcat(d, "\\quality.txt"); wanted = allowed(q); if (FILE *f = fopen(d, "w")) { fprintf(f, "%d\n", wanted.load()); fclose(f); } }
static void loadQuality() {
  char d[MAX_PATH + 20], t[16]; folder(d); strcat(d, "\\quality.txt"); int q = 0; if (FILE *f = fopen(d, "r")) { if (fscanf(f, "%d", &q) != 1) q = 0; fclose(f); } wanted = allowed(q);
  if (GetEnvironmentVariableA("PORTALWORKS_QUALITY", t, sizeof t)) inUse = allowed(atoi(t)) / 100.f;
}
// "time": how long frames take, and our own part in them, since the last time it was asked.
static struct { long long last = 0; double sum = 0, worst = 0, own = 0, ownWorst = 0; int n = 0, slow = 0, views = 0; } took;
static double ms(long long t) { static LARGE_INTEGER f; if (!f.QuadPart) QueryPerformanceFrequency(&f); return t * 1000.0 / f.QuadPart; }
static long long tick() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static std::atomic<bool> wantTime{false};
// ---- both halves ---- What is half in a portal is drawn once more in each view, as seen by a camera carried through the portals:
// the same picture as moving the thing, whatever kind it is and however it is posed. The wall hides the part that isn't there.
static bool stillThere(pass::Id); static V3 placeOf(const uint8_t *); static SRWLOCK halfLock = SRWLOCK_INIT; static const int MOSTHALVES = 24; static pass::Half halfNow[MOSTHALVES]; static int halfCount = 0; static std::atomic<int> mostHalves{0}; // written by the script thread
struct Stick { uint8_t *who[8]; int n = 0, k = 0; V3 at; uint64_t id = 0; }; struct Sticks { uint32_t serial = 0; int n = 0; Stick s[MOSTHALVES]; Portal p[2]; V3 second; bool hasSecond = false, on = false; }; static Sticks sticks[2]; // for each of the two frames in the works
static std::atomic<bool> bothHalves{true}; static std::atomic<int> halfParts{7}; /* for finding faults: 1 drawn again in the picture, 2 through a portal, 4 marked as seen by both */ static std::atomic<uint32_t> halfMain{0}, halfSecond{0}, halfMissing{0}, halfFrames{0};
static void sentTick();
static void settleHalves(const Wish &w) { // which side each one is on in this very frame: it may have been moved since
  static uint32_t serial = 0; Sticks &t = sticks[frameIndex() & 1]; t.serial = ++serial; t.n = 0; t.on = false; sentTick(); if (!w.on || !w.has[0] || !w.has[1] || w.plain || w.entryIsMirror) return; t.p[0] = w.in; t.p[1] = w.out; t.on = true; if (!bothHalves) return;
  pass::Half h[MOSTHALVES]; AcquireSRWLockShared(&halfLock); const int n = halfCount; memcpy((void *)h, (void *)halfNow, sizeof h); ReleaseSRWLockShared(&halfLock);
  for (int i = 0; i < n; i++) { if (!stillThere(h[i].who[0])) continue; const V3 q = placeOf((uint8_t *)h[i].who[0].a); int k = h[i].k;
    if (len(q - h[i].at) > 2.5f) { if (!h[i].after || len(q - throughAt(t.p[k], t.p[1 - k], h[i].at)) > 2.5f) continue; k = 1 - k; }
    Stick &s = t.s[t.n++]; s.k = k; s.at = q; s.id = h[i].who[0].b; s.n = 0; for (int j = 0; j < h[i].n; j++) if (stillThere(h[i].who[j])) s.who[s.n++] = (uint8_t *)h[i].who[j].a; }
  if (t.n) halfFrames++;
}
static std::atomic<bool> blinking{false}; static std::atomic<int> coming{0}; static void comeTick(); static void missTick();
// These two only look, at records the game may just be throwing away: if a read ever fails, the looking ends for good and the game goes on.
static std::atomic<bool> lookOff{false}; static std::atomic<bool> lookFailed{false}; static void lookTick() { if (lookOff) return; __try { comeTick(); missTick(); } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { lookOff = lookFailed = true; } } static std::atomic<int> mainAt[2]{{-1}, {-1}}; static uint8_t *viewport() { uint8_t **t = (uint8_t **)__readgsqword(0x58); uint8_t *a = t ? t[*(uint32_t *)(base + 0x6E08B2C)] : nullptr; return a ? *(uint8_t **)(a + 0x12B8) : nullptr; }
// Every list of things of every view is drawn here (144FF4760). Inside, the game collects things and draws them together at the end, so the camera may only be changed
// between two of these calls, as the game does itself (140139790). Up to 0.21.3 we sat one step further in (140139BB0): whatever was still waiting there was then drawn
// with our camera, and was missing or black in the picture: the player, panels of cars that were in no portal. A list: +24h how many, +28h entries of 20h: +0 the thing, +8 what draws it.
typedef void (*DrawThings)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t); static DrawThings drawThings;
struct Entry { uint8_t *thing, *drawer; uint8_t more[16]; };
static std::atomic<uint32_t> fromOwn{0}, fromOther{0}, fromElse{0}, mostParts{0}; static std::atomic<int> secondAt[2]{{-1}, {-1}};
// The game keeps one list of what is seen (20h each: +0 the thing, +Ch bit 0 in use, +10h from bit 8 on a bit for each search) and then sorts each thing's parts
// into the lists of every view that sees it, by rules of that kind of view: 35 lists for the main one, 7 for some others, so parts can't be carried from one view
// to another ("skeletons"). Whatever is halfway in is marked as seen by both cameras before that, and the game gives each its full set. Runs once a frame.
typedef void (*Tidy)(); static Tidy tidy;
static uint64_t bitOf(int view) { if (view < 0) return 0; const uint8_t *t = base + 0xAB43088; uint64_t all = 0; for (int i = 0; i < 56; i++) if (*(int32_t *)(t + 0x1D0 + 4 * i) == view) all |= *(uint64_t *)(t + 8 + 8 * i); return all; }
static void onTidy() {
  tidy(); if (!alive || !bothHalves || !(halfParts & 4)) return; const uint32_t f = frameIndex() & 1; const Sticks &t = sticks[f]; if (!t.n) return; const int m = mainAt[f] >= 0 ? mainAt[f] : mainAt[1 - f], o = secondAt[f] >= 0 ? secondAt[f] : secondAt[1 - f]; const uint64_t bits = bitOf(m) | (t.hasSecond ? bitOf(o) : 0); if (!bits) return;
  uint8_t *e = base + 0x940BFF0, *end = *(uint8_t **)(base + 0x957F170); if (end < e || end > e + 0x20 * 0xB98C) return;
  for (int i = 0; i < t.n; i++) for (int j = 0; j < t.s[i].n; j++) { bool any = false, had = false; for (uint8_t *x = e; x < end; x += 0x20) if (*(uint8_t **)x == t.s[i].who[j] && x[0xC] & 1) { uint64_t &seen = *(uint64_t *)(x + 0x10); any = true; had |= ((seen >> 8) & bits) == bits; seen |= bits << 8; } (!any ? fromElse : had ? fromOwn : fromOther)++; }
}
// What draws a thing has a place of its own (+70h, as in the thing), filled in once a frame. Right after a thing was sent through it can still be the old one:
// then the picture shows it at the portal it went into, and its other half belongs at the other one. So the side is taken from what is really drawn.
static std::atomic<uint32_t> lateDrawn{0}, evenDrawn{0};
static int sideDrawn(const Stick &s, const Sticks &t, const uint8_t *drawer) { const V3 d = placeOf(drawer); if (len(d - s.at) < 2.5f) { evenDrawn++; return s.k; } if (len(d - throughAt(t.p[s.k], t.p[1 - s.k], s.at)) < 2.5f) { lateDrawn++; return 1 - s.k; } return s.k; }
// The same record keeps where the thing was in the picture before (+80h three axes, +B0h place, +BCh tiles), read while drawing to tell how it moved.
// Sent through a portal, that would be a jump of the whole way between the two, and what blends and makes up pictures from it smears the thing or loses it.
// So the place before is carried through the portals as well. Only for what has just been sent, and only if both places fit a passage.
struct Sent { std::atomic<uint8_t *> who{nullptr}; std::atomic<int> left{0}; }; static Sent sent[32]; static std::atomic<uint32_t> sentAt{0}, steadied{0}; static std::atomic<int> sentLeft{0};
static void justSent(uint8_t *who) { Sent &x = sent[sentAt++ % 32]; x.left = 0; x.who = who; x.left = 8; sentLeft = 8; }
static void sentTick() { if (sentLeft <= 0) return; int most = 0; for (Sent &x : sent) if (x.left > 0) most = max(most, --x.left); sentLeft = most; } // once a picture
static bool steady(uint8_t *d, const uint8_t *who, const Portal *p) {
  const V3 at = placeOf(d), was = placeOf(d + 0x40); if (!finite(at) || !finite(was) || len(at - placeOf(who)) > 6 || len(at - was) < 3) return false;
  for (int k = 0; k < 2; k++) { const V3 there = throughAt(p[k], p[1 - k], was); if (len(there - at) > 3) continue; V3 axis[3]; for (int i = 0; i < 3; i++) { memcpy(&axis[i], d + 0x80 + 0x10 * i, 12); axis[i] = through(p[k], p[1 - k], axis[i]); }
    for (int i = 0; i < 3; i++) memcpy(d + 0x80 + 0x10 * i, &axis[i], 12); const int16_t *t = (const int16_t *)(d + 0x7C); const V3 in{there.x - 32.f * t[0], there.y - 32.f * t[1], there.z}; memcpy(d + 0xB0, &in, 12); memcpy(d + 0xBC, t, 4); steadied++; return true; }
  return false; }
static void steadyList(const uint8_t *list, const Sticks &t) { const int32_t n = *(int32_t *)(list + 0x24); const Entry *x = *(Entry **)(list + 0x28); if (n <= 0 || n > 60000 || !x) return; uint8_t *who[64]; int m = 0; for (Sent &s : sent) if (s.left > 0) if (uint8_t *w = s.who) who[m++] = w; if (!m) return; const int own = m;
  for (int i = 0; i < t.n; i++) for (int j = 0; j < own; j++) if (t.s[i].who[0] == who[j]) { for (int q = 1; q < t.s[i].n && m < 64; q++) who[m++] = t.s[i].who[q]; break; } // whoever sits in it
  for (int i = 0; i < n; i++) for (int j = 0; j < m; j++) if (x[i].thing == who[j] && x[i].drawer) { steady(x[i].drawer, who[j], t.p); break; } }
static void onDrawThings(uint8_t *list, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint8_t *how, uint32_t g) {
  const uint32_t f = *(uint32_t *)(base + 0xA210D14) & 1; const Sticks &t = sticks[f]; if (alive && sentLeft > 0 && t.on) steadyList(list, t);
  drawThings(list, a, b, c, d, e, how, g); if (!alive || !bothHalves) return; const bool look_ = true; if (!t.n && !look_) return;
  uint8_t *vp = viewport(); if (!vp) return; const View v = viewOf(vp), m = viewOf(base + 0xA94BBB0 + 0x730 * (size_t)f);
  const bool first = len(v.at - m.at) < 0.02f && dot(v.ahead, m.ahead) > 0.9999f && std::fabs(v.tanX - m.tanX) < 0.01f, second = !first && t.hasSecond && len(v.at - t.second) < 0.02f; if (!first && !second) return; // shadows and the like: not
  uint8_t **views_ = (uint8_t **)(base + 0x97DFE58 + 0x548 * (size_t)f + 0x210); auto lists = [&](int i) { return views_[3 * i] ? *(uint32_t *)((uint8_t *)(views_ + 3 * i) - 4) : 0u; }; /* each view has its own number of lists */ int which = -1, at_ = -1; for (int i = 0; i < 34 && which < 0; i++) if (uint8_t *l = views_[3 * i]) if (list >= l && list < l + 0x30 * (size_t)lists(i) && (list - l) % 0x30 == 0) which = (int)((list - l) / 0x30), at_ = i; if (which < 0) return; (first ? mainAt : secondAt)[f] = at_; if (!t.n || !(halfParts & (first ? 1 : 2))) return;
  uint8_t *before = nullptr; const uint32_t cut0 = cutting; int set = -1; alignas(32) uint8_t mine[0x740];
  for (int i = 0; i < t.n; i++) { const Stick &s = t.s[i]; alignas(16) Entry pick[128]; int n = 0;
    for (int j = 0; j < s.n; j++) { const uint8_t *from = list;
      const int32_t many = *(int32_t *)(from + 0x24); const Entry *x = *(Entry **)(from + 0x28); if (many <= 0 || many > 60000 || !x) continue; for (int q = 0; q < many && n < 128; q++) if (x[q].thing == s.who[j] && x[q].drawer) pick[n++] = x[q]; }
    if ((uint32_t)n > mostParts) mostParts = n;
    if (!n) { if (!which) halfMissing++; continue; } const int side_ = sideDrawn(s, t, pick[0].drawer);
    if (set != side_) { memcpy(mine, vp, 0x730); alignas(32) float at[2][16]; for (int w = 0; w < 2; w++) { const float *r = (const float *)(vp + (w ? 0x1C0 : 0xC0)); memcpy(at[w], r, 64); for (int q = 0; q < 3; q++) put(at[w] + 4 * q, through(t.p[1 - side_], t.p[side_], get(r + 4 * q))); put(at[w] + 12, throughAt(t.p[1 - side_], t.p[side_], get(r + 12))); }
      ((void (*)(uint8_t *, const float *, const float *))(base + 0x24931B0))(mine, at[0], at[1]); void *was = camera(mine, 1); if (!before) before = (uint8_t *)was; set = side_; if (second && cut0) cutOn(0); }
    alignas(16) uint8_t few[0x30]; memcpy(few, list, 0x30); *(int32_t *)(few + 0x24) = n; *(Entry **)(few + 0x28) = pick; drawThings(few, a, b, c, d, e, how, g); (first ? halfMain : halfSecond) += n; }
  if (set >= 0) { camera(before, 1); if (second && cut0) cutOn(cut0); }
}
static void halfTell() { static double last = 0; const double t = seconds(); if (t - last < 3) return; last = t; { if (const uint32_t c = steadied.exchange(0)) say(VISE_LOG_INFO, "PortalWorks: %u times the place before was carried through the portals too", c); const uint32_t l = lateDrawn.exchange(0), e = evenDrawn.exchange(0); if (l) say(VISE_LOG_INFO, "PortalWorks: %u lists drew a thing still at its old place, %u at the right one; its other half went to the side it was missing from", l, e); } const uint32_t f = halfFrames.exchange(0), m = halfMain.exchange(0), s = halfSecond.exchange(0), x = halfMissing.exchange(0); if (f) say(VISE_LOG_INFO, "PortalWorks: both halves: %u frames, drawn again %u times in the picture and %u through a portal, %u times not found; seen by both cameras %u, marked so %u, not seen at all %u; most parts of one %u, most things at once %d", f, m, s, x, fromOwn.exchange(0), fromOther.exchange(0), fromElse.exchange(0), mostParts.exchange(0), mostHalves.exchange(0)); }
static std::atomic<int> blinkFor{0}; static bool aimingNow(); static bool gunIsOut(); static int kindOf(uint8_t *e);
// Which things come and go: what the game draws in the player's own view, picture by picture. Order "blinks N" (seconds). Only reads.
struct Blink { uint8_t *thing; uint32_t last, lost; float fade; }; static std::vector<Blink> blinks;
static void blinkTick() { // on the main thread, about the frame that is finished
  static double from = -1, until = 0; static uint32_t frame = 0, gone[4], frames = 0, sum = 0, many[4]; static V3 lastAhead, lastAt; static uint32_t still = 0, goneStill = 0; static std::vector<uint8_t *> now_; static char named[600];
  static uint32_t nearCars = 0, faint = 0; static int faintest = 255;
  { static double next = 40; static bool out = false; const double t = seconds(); if (gunIsOut() != out) out = !out, next = min(next, t + 4); if (false && from < 0 && t > next) blinkFor = 8, next = t + (out ? 30 : 90); } // for now by itself, to find what phases in and out: with the gun and without
  if (blinkFor > 0) { from = seconds(); until = from + blinkFor.exchange(0); frame = 100; frames = sum = still = goneStill = 0; memset(gone, 0, sizeof gone); memset(many, 0, sizeof many); named[0] = 0; blinks.clear(); blinking = true; } if (from < 0) return;
  const uint32_t f = 1 - (frameIndex() & 1); const int l = mainAt[f]; uint8_t **views_ = (uint8_t **)(base + 0x97DFE58 + 0x548 * (size_t)f + 0x210); if (l < 0 || l >= 34 || !views_[3 * l]) return; const uint32_t lists = *(uint32_t *)((uint8_t *)(views_ + 3 * l) - 4); if (lists > 64) return; now_.clear();
  for (uint32_t w = 0; w < lists; w++) { const uint8_t *q = views_[3 * l] + 0x30 * w; const int32_t n = *(int32_t *)(q + 0x24); const Entry *x = *(Entry **)(q + 0x28); if (n <= 0 || n > 60000 || !x) continue; for (int i = 0; i < n; i++) if (x[i].thing) now_.push_back(x[i].thing); }
  std::sort(now_.begin(), now_.end()); now_.erase(std::unique(now_.begin(), now_.end()), now_.end()); const View v = viewOf(base + 0xA94BBB0 + 0x730 * (size_t)f); const bool calm = len(v.at - lastAt) < 0.004f && dot(v.ahead, lastAhead) > 0.9999995f; lastAt = v.at; lastAhead = v.ahead; frame++; frames++; sum += (uint32_t)now_.size(); still += calm;
  size_t j = 0; std::vector<Blink> next; next.reserve(now_.size() + 256); auto kind = kindOf;
  for (uint8_t *e : now_) if (len(placeOf(e) - v.at) < 60 && kind(e) == 1) { nearCars++; if (e[0x90] < 250) faint++, faintest = min(faintest, (int)e[0x90]); }
  for (uint8_t *e : now_) { while (j < blinks.size() && blinks[j].thing < e) { if (frame - blinks[j].last < 20) next.push_back(blinks[j]); j++; } if (j < blinks.size() && blinks[j].thing == e) { const uint32_t away = frame - blinks[j].last - 1; if (away) { const int k = kind(e); gone[k]++; goneStill += calm; if (k < 3 && strlen(named) < 500) sprintf(named + strlen(named), " %c%.0fm/%u", "pct"[k], len(placeOf(e) - v.at), away); } j++; } next.push_back({e, frame, 0, 0}); }
  while (j < blinks.size()) { if (frame - blinks[j].last < 20) next.push_back(blinks[j]); j++; } blinks.swap(next);
  if (seconds() > until) { from = -1; blinking = false; say(VISE_LOG_INFO, "PortalWorks: cars within 60 m: %u looks, %u of them see-through, least %d of 255", nearCars, faint, faintest); nearCars = faint = 0; faintest = 255; say(VISE_LOG_INFO, "PortalWorks: blinks: gun out %d aimed %d, %u pictures (%u calm), %.0f things each; came back after a gap: people %u cars %u things %u other %u, %u of them while calm; tan %.3f;%s", gunIsOut(), aimingNow(), frames, still, sum / (double)max(1u, frames), gone[0], gone[1], gone[2], gone[3], goneStill, v.tanX, named); }
}
static void onUpdate2(uint8_t *phase);
static void onUpdate(uint8_t *phase) {
  const long long a = tick(); if (took.last) { const double d = ms(a - took.last); took.sum += d; took.n++; if (d > took.worst) took.worst = d; if (d > 25) took.slow++; } took.last = a;
  if (alive) { lookTick(); blinkTick(); settleHalves(now()); } onUpdate2(phase); if (alive) { Sticks &t = sticks[frameIndex() & 1]; t.hasSecond = live; t.second = lastCam; } const double own = ms(tick() - a); took.own += own; if (own > took.ownWorst) took.ownWorst = own; took.views += live;
  if (wantTime.exchange(false)) { say(VISE_LOG_INFO, "PortalWorks: %d frames, %.2f ms each (worst %.1f, %d over 25), the view's own work %.2f ms (worst %.2f), %d views", took.n, took.sum / (took.n ? took.n : 1), took.worst, took.slow, took.own / (took.n ? took.n : 1), took.ownWorst, took.views); took = {}; took.last = tick(); }
}
// ---- the portal device in the hand ----
struct Hand { bool on = false; pass::Id body; V3 off, ahead{0, 1, 0}; gun::Grip way; float aimed = 0; }; static Hand hand; static SRWLOCK handLock = SRWLOCK_INIT; // written by the script thread: where the hand is and how it is turned, in the body's own axes, so it turns with the body between two looks; aimed: how much it points where you look
struct Fit { float x = 0, y = 0, z = 0, tilt = 0, turn = 0, roll = 0, size = 1, light = 1, effects = 1; int arm = 1; }; static Fit fit; // dialled in from the menu; under handLock
static gun::Shot shots_[4]; static int shotAt = 0; static double lastShot = -100, lastFizzle = -100; static int lastWho = 0; static V3 pointing{0, 1, 0}, muzzleAt; static std::atomic<float> dayLight{6};
static void gunFrame(const View &v) { // once per picture, with that picture's camera and body, so it doesn't lag behind
  static double before = 0; static float spin = 0, level = 6; static bool was = false; const double t = seconds(); const float dt = (float)min(0.1, t - before); before = t; Shown &h = shown[frameIndex() & 1]; AcquireSRWLockExclusive(&handLock);
  const bool there = hand.on && stillThere(hand.body); h.on = true; h.v = v; h.t = t; h.light = (askedPower > 0 ? askedPower.load() : power.load()) * fit.effects; memcpy(h.shots, shots_, sizeof h.shots); gun::Look &l = h.l; l.on = there;
  if (there) { const V3 want = gun::aim(hand.ahead, v.ahead); const float k = was ? 1 - std::exp(-20 * dt) : 1; const V3 mix = pointing + (want - pointing) * k; pointing = len(mix) > 0.1f ? unit(mix) : want; const float since = (float)(t - lastShot), kick = since < 0 ? 0 : std::exp(-since * 9) * (since < 0.03f ? since / 0.03f : 1);
    spin = std::fmod(spin + dt * (1.1f + 16 * std::exp(-since * 2.5f)), 6.2831853f); level += (dayLight - level) * (was ? 1 - std::exp(-3 * dt) : 1);
    V3 right = cross(pointing, {0, 0, 1}); right = len(right) > 0.02f ? unit(right) : V3{1, 0, 0}; V3 up = cross(right, pointing); auto turned = [](V3 &a, V3 &b, float r) { const V3 c = a * std::cos(r) + b * std::sin(r); b = b * std::cos(r) - a * std::sin(r); a = c; };
    const uint8_t *o = (const uint8_t *)hand.body.a; const V3 ax = get((const float *)(o + 0x40)), ay = get((const float *)(o + 0x50)), az = get((const float *)(o + 0x60)); auto world = [&](V3 a) { return ax * a.x + ay * a.y + az * a.z; };
    gun::Grip held{world(hand.way.ahead), world(hand.way.up)}, look_{pointing, up}; held = gun::mix(held, look_, hand.aimed); right = cross(held.ahead, held.up); up = held.up;
    l.ahead = held.ahead; l.right = right; l.up = up; turned(l.ahead, l.up, fit.tilt + 0.10f * kick); turned(l.right, l.ahead, fit.turn); turned(l.right, l.up, fit.roll); l.size = fit.size; const V3 at = placeOf(o) + world(hand.off);
    l.at = at + l.right * fit.x + l.ahead * (fit.y - 0.05f * kick) + l.up * (fit.z + 0.002f * std::sin((float)std::fmod(t, 1000.0) * 1.7f)); l.spin = spin; l.who = lastWho; l.light = level * fit.light; const float dud = (float)(t - lastFizzle); l.hot = (1 + 0.12f * std::sin((float)std::fmod(t, 1000.0) * 4)) * (1 + 1.6f * std::exp(-max(0.f, since) * 6)) * (dud < 0.5f ? 0.35f + 0.65f * std::fabs(std::sin(dud * 40)) : 1); l.open = 0.06f + 0.03f * std::sin((float)std::fmod(t, 1000.0) * 1.3f) + 0.42f * std::exp(-max(0.f, since) * 5);
    muzzleAt = gun::place(l, model.muzzle); }
  was = there; ReleaseSRWLockExclusive(&handLock);
}
static void onUpdate2(uint8_t *phase) {
  cur = alive ? now() : Wish{}; const Wish all = cur; static Shot shots[2]; int who = -1; View v;
  if (alive) { v = viewOf(base + 0xA94BBB0 + 0x730 * (size_t)frameIndex()); AcquireSRWLockExclusive(&lock); eye = v; ReleaseSRWLockExclusive(&lock); who = choose(cur, v); seen = cur.on; whose[frameIndex() & 1] = -1; if (!all.on) { shots[0].there = shots[1].there = false; slot[0] = slot[1] = -1; } cur.plain = trying == 2; }
  if (cur.on && cur.entryIsMirror) {
    // Only while the game really shows a mirror. Its own record is read before the detour hands out the exit.
    if (!isActive() || !fromMirror(*getRecord(), cur.in)) cur.on = false;
    else { cur.out.halfW = cur.in.halfW; cur.out.halfH = cur.in.halfH; }
  }
  if (tracing == 2) tracing = 3; else if (tracing == 1) { noted = 0; tracing = 2; }
  P2 shape[12]; int points = 0;
  const bool own = cur.on && !cur.entryIsMirror;
  if (cur.on) {
    points = outline(eye, cur.in, shape);
    if (!cur.entryIsMirror) { seen = points > 0; if (!points) cur.on = false; } // the game fits the picture to the opening: never ask it for one that isn't there
  }
  if (cur.on) {
    V3 a[4], b[4]; corners(cur.in, a); for (int i = 0; i < 4; i++) b[i] = cur.plain ? a[i] : throughAt(cur.in, cur.out, a[i]);
    if (!cur.entryIsMirror) fill(entryRec, cur.in, a);
    const int next = 1 - exitAt; fill(exitRec[next], cur.plain ? cur.in : cur.out, b); if (!cur.plain) exitRec[next].interior = roomOf(cur.out); cullRec[next] = exitRec[next]; exitAt = next; asked++;
  }
  const uint32_t before = views; if (live) { const int g = groups(); if (g > most_) most_ = g; }
  if (own && !cur.on) { cur.entryIsMirror = false; live = false; } // not in sight: the update finds nothing active
  updating = true; update(phase); updating = false;
  if (cur.on && views != before) {
    // The numbers for this picture's shaders: main screen to mirror picture (turned round), and the three hiding planes.
    float *k = (float *)(base + 0x7658660 + 0x180 * (size_t) * (uint32_t *)(base + 0xA210D10));
    if (points) { // turned round about the middle of the opening on screen
      float l = 2, r = -1; for (int i = 0; i < points; i++) { l = shape[i].x < l ? shape[i].x : l; r = shape[i].x > r ? shape[i].x : r; }
      if (!cur.plain) { k[10] = (l + r) * k[8] + k[10]; k[8] = -k[8]; }
      if (!cur.entryIsMirror && who >= 0) { Shot &s = shots[who]; s.there = true; memcpy(s.k, k + 8, 16); s.from = v; s.p = cur.in; whose[frameIndex() & 1] = who;
        float *x = s.box; x[0] = x[1] = 2; x[2] = x[3] = -1; for (int i = 0; i < points; i++) { x[0] = min(x[0], shape[i].x); x[1] = min(x[1], shape[i].y); x[2] = max(x[2], shape[i].x); x[3] = max(x[3], shape[i].y); } x[0] += 0.002f; x[1] += 0.002f; x[2] -= 0.002f; x[3] -= 0.002f; }
      memcpy(lastK, k + 8, 16); memcpy(lastShape, shape, sizeof(P2) * 4);
    }
    if (!cur.plain) {
    const V3 from = origin(); apart = len(from - mainCam);
    const Plane world = planeOf(cur.out), byMain = planeOf(cur.out, from), byExit = planeOf(cur.out, lastCam);
    float *p = k + 0x150 / 4; const Plane *all[3] = {&world, &byMain, &byExit};
    for (int i = 0; i < 3; i++) { if (trying == 3) { put(p + 4 * i, {}); p[4 * i + 3] = 1; } else { put(p + 4 * i, all[i]->n); p[4 * i + 3] = all[i]->d; } }
    put(k, lastCam - from); }
    live = true;
  } else live = false;
  if (tellTurns > 0) say(VISE_LOG_INFO, "PortalWorks: update frame %u who %d live %d there %d %d", frameIndex(), who, live.load(), shots[0].there, shots[1].there);
  if (alive) { portals(all, v, shots); gunFrame(v); if (aiming) crosshair(); }
  if (alive && probe::frame()) if (HANDLE t = CreateThread(nullptr, 0, [](void *) -> DWORD { char d[MAX_PATH]; folder(d); probe::save(d); say(VISE_LOG_INFO, "PortalWorks: probe written"); return 0; }, nullptr, 0, nullptr)) CloseHandle(t);
}

// How much the mirror pass drew with one suspect taken out: the best of a few looks, since a look can fall between clearing and drawing.
static std::atomic<int> measuring{-1}; static float drew[4];
static DWORD WINAPI measure(void *) {
  static const uint32_t WHAT[3] = {0x76585E0, 0x76585E8, 0x76B8FF0}; float best[3] = {}; const char *why = ""; const int n = measuring;
  for (int go = 0; go < 6 && alive; go++) { for (int i = 0; i < 3; i++) if (uint8_t *t = *(uint8_t **)(base + WHAT[i])) if ((t = *(uint8_t **)(t + 8))) { float d = 0; if (const char *w = save::one(t, nullptr, 0, &d)) why = w; else if (d > best[i]) best[i] = d; } Sleep(60); }
  static const char *NAME[4] = {"nothing taken out", "no cutting plane", "a plain mirror", "no hiding planes"};
  say(VISE_LOG_INFO, "PortalWorks: try %d (%s): scenery %.1f%%, light %.1f%%, finished %.1f%%, up to %d groups, origin %.2f m from the camera %s", n, NAME[n], best[0], best[1], best[2], most_.load(), apart, why);
  drew[n] = best[0]; measuring = -1; return 0;
}
static void settle() { // keeps what draws, if the view as it should be draws nothing
  const int keep = drew[0] > 1 ? 0 : drew[3] > 5 ? 3 : drew[1] > 5 ? 1 : 0; trying = keep; say(VISE_LOG_INFO, "PortalWorks: tries done, keeping %d", keep);
}

// ---- the mouse wheel ---- Windows tells it to a hook with a thread of its own, only while the portal gun is out.
// Things touching: the game keeps up to so many contact points for a pair of things, and drops those with mark 2 at +8Fh right here, before they push.
typedef void (*Touch)(uint8_t *); static Touch touch;
static std::atomic<int> tellTouch{0}; static std::atomic<uint32_t> touches{0}; static uint8_t touchRaw[12][0x90 + 0xF0]; static uint32_t touchFrom[12];
static uint8_t *contact(const uint8_t *set, int i) { const uint8_t *pool = *(uint8_t **)(base + 0xA95DEE0) + 0x150; return *(uint8_t **)(pool + 8) + (size_t)*(uint16_t *)(set + 0x70 + 2 * i) * *(uint32_t *)(pool + 0x14); }
// For the log: contacts near something on its way out that were left to push it.
struct Left { double t; float f[24]; V3 c; int n; }; static Left lefts[256]; static std::atomic<uint32_t> leftAt{0};
static void leftTell(V3 at) { const double t = seconds(); int told = 0; const uint32_t e = leftAt; for (uint32_t i = 0; i < 256 && i < e && told < 8; i++) { const Left &l = lefts[(e - 1 - i) & 255]; if (t - l.t > 0.12 || len(l.c - at) > 3) continue; told++; const float *f = l.f; say(VISE_LOG_INFO, "PortalWorks: left to push: %.3f s ago, set of %d, a %.2f %.2f %.2f b %.2f %.2f %.2f way %.2f %.2f %.2f, more %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f, box at %.2f %.2f %.2f", t - l.t, l.n, f[0], f[1], f[2], f[4], f[5], f[6], f[16], f[17], f[18], f[3], f[7], f[12], f[13], f[14], f[15], f[19], f[20], l.c.x, l.c.y, l.c.z); } say(VISE_LOG_INFO, "PortalWorks: left to push: %d told, %u dropped so far", told, pass::dropped.load()); }
static void onTouch(uint8_t *set) {
  if (alive) { touches++; if (set[0x8B] && tellTouch > 0) { const int k = --tellTouch; if (k >= 0 && k < 12) { memcpy(touchRaw[k], set, 0x90); memcpy(touchRaw[k] + 0x90, contact(set, 0), 0xF0); touchFrom[k] = rva(_ReturnAddress()); } } }
  if (alive && pass::holes_[pass::holesAt].on) for (int i = 0; i < set[0x8B]; i++) { uint8_t *c = contact(set, i); const float *f = (const float *)c; if (pass::drops({f[0], f[1], f[2]}, {f[4], f[5], f[6]}, {f[16], f[17], f[18]})) c[0x8F] |= 2; else { const pass::Holes &h = pass::holes_[pass::holesAt]; for (int k = 0; k < h.n && k < pass::MOSTOWN; k++) if (h.own[k].out >= 0) { pass::Own w = h.own[k]; w.half = w.half + V3{0.7f, 0.7f, 0.7f}; if (!w.holds({f[0], f[1], f[2]}) && !w.holds({f[4], f[5], f[6]})) continue; Left &l = lefts[leftAt++ & 255]; memcpy(l.f, f, sizeof l.f); l.c = w.c; l.n = set[0x8B]; l.t = seconds(); break; } } }
  touch(set);
}
static std::atomic<int> notches{0}; static std::atomic<ULONGLONG> askedAt{0}; static HANDLE wheelThread; static DWORD wheelId;
static LRESULT CALLBACK onMouse(int code, WPARAM w, LPARAM l) {
  if (code == HC_ACTION && w == WM_MOUSEWHEEL && aiming && GetTickCount64() - askedAt < 1000) {
    DWORD id = 0; GetWindowThreadProcessId(GetForegroundWindow(), &id);
    if (id == GetCurrentProcessId()) { notches += (short)HIWORD(((MSLLHOOKSTRUCT *)l)->mouseData) / WHEEL_DELTA; return 1; } // not also the next weapon
  }
  return CallNextHookEx(nullptr, code, w, l);
}
static DWORD WINAPI wheel(void *) {
  HMODULE me; GetModuleHandleExA(6, (const char *)&wheel, &me); HHOOK h = SetWindowsHookExA(WH_MOUSE_LL, onMouse, me, 0);
  if (!h) say(VISE_LOG_WARN, "PortalWorks: no mouse wheel (%lu)", GetLastError());
  MSG m; while (GetMessageA(&m, nullptr, 0, 0) > 0) {} if (h) UnhookWindowsHookEx(h); return 0;
}
static void setAim(bool on) {
  aiming = on; notches = 0;
  if (on && !wheelThread) wheelThread = CreateThread(nullptr, 0, wheel, nullptr, 0, &wheelId);
  if (!on && wheelThread) { for (int i = 0; i < 20 && !PostThreadMessageA(wheelId, WM_QUIT, 0, 0); i++) Sleep(5); WaitForSingleObject(wheelThread, 500); CloseHandle(wheelThread); wheelThread = nullptr; }
}
// Day, night or indoors: the eye gets used to the light, so the same glow would blind at night and vanish in the sun.
static void feelLight() {
  static uint64_t last = 0, hash = 0; const uint64_t t = GetTickCount64(); if (t - last < 2000 || !host->invoke_native || !host->resolve_native_name) return; last = t;
  if (!hash && host->resolve_native_name(host->ctx, {"CLOCK::GET_CLOCK_HOURS", 22}, &hash) != VISE_OK) { hash = 0; return; }
  vise_native_ctx_v1 c{}; c.size = sizeof c; if (host->invoke_native(host->ctx, hash, &c) != VISE_OK || c.return_count < 1) return; const int h = (int)c.returns[0]; if (h < 0 || h > 23) return;
  uint8_t *me = nullptr, *in = nullptr; readable(base + 0x9F148D8, &me, 8); if (me) readable(me + 0xC8, &in, 8);
  const float now_ = in ? 4.f : h >= 8 && h < 18 ? 55.f : h == 7 || h == 18 ? 24.f : h == 6 || h == 19 ? 9.f : 4.f; static float was = 0; if (now_ != was) say(VISE_LOG_INFO, "PortalWorks: glow %.1f (%d o'clock%s)", now_, h, in ? ", indoors" : ""); was = now_; power = now_;
}
static void tellEye() { // answers "eye": the picture's own camera, so the ray goes exactly through the middle of the screen
  feelLight(); askedAt = GetTickCount64(); AcquireSRWLockShared(&lock); const View v = eye; ReleaseSRWLockShared(&lock);
  if (!finite(v.at) || !finite(v.ahead) || len(v.ahead) < 0.9f) return;
  char s[300]; const int n = snprintf(s, sizeof s, "{\"x\":%.4f,\"y\":%.4f,\"z\":%.4f,\"dx\":%.6f,\"dy\":%.6f,\"dz\":%.6f,\"wheel\":%d,\"quality\":%d,\"using\":%d}", v.at.x, v.at.y, v.at.z, v.ahead.x, v.ahead.y, v.ahead.z, notches.exchange(0), wanted.load(), (int)(inUse * 100 + 0.5f));
  if (host->emit_event) host->emit_event(host->ctx, text("portalworks.eye"), {s, (size_t)n}, 0);
}

// The game, as the crossing sees it. Script thread only.
struct Call { vise_native_ctx_v1 c{}; Call() { c.size = sizeof c; } Call &id(pass::Id i) { c.args[c.arg_count++] = i.a; c.args[c.arg_count++] = i.b; return *this; } Call &i(uint32_t v) { c.args[c.arg_count++] = v; return *this; } Call &f(float v) { uint32_t u; memcpy(&u, &v, 4); return i(u); }
  Call &v(V3 q) { float x[4] = {q.x, q.y, q.z, 0}; memcpy(&c.args[c.arg_count], x, 16); c.arg_count += 2; return *this; }
  bool go(const char *name) { static struct { const char *n; uint64_t h; } known[64]; static int k; uint64_t h = 0; for (int i = 0; i < k; i++) if (known[i].n == name) h = known[i].h;
    if (!h) { if (!host->resolve_native_name || !host->invoke_native || host->resolve_native_name(host->ctx, {name, strlen(name)}, &h) != VISE_OK || !h) { static int told = 0; if (told++ < 20) say(VISE_LOG_WARN, "PortalWorks: the game has no %s", name); return false; } if (k < 64) { known[k].n = name; known[k++].h = h; } }
    const vise_status_t r = host->invoke_native(host->ctx, h, &c); if (r != VISE_OK) { static int told = 0; if (told++ < 20) say(VISE_LOG_WARN, "PortalWorks: %s didn't work (%s)", name, vise_status_name(r)); } return r == VISE_OK; }
  V3 vec() { return get((const float *)c.returns); } bool yes() { return (uint32_t)c.returns[0] != 0; } float num() { float x; memcpy(&x, &c.returns[0], 4); return x; } pass::Id ent() { return {c.returns[0], c.returns[1]}; } };
// The game's own lists of people (3), cars (2) and things (4), read as they are. Asking VISE for them costs one of the game's few script handles per entry
// (all 6000 things: the game stopped itself, 2026-12-28), so a handle is only made for what really goes through. An Id: where it is, and its place and mark in the list.
struct List { uint8_t *first; uint32_t stride, most; uint8_t pad[0x18]; uint32_t *marks; uint32_t used; };
static List *listOf(int kind) { static const int type[] = {3, 2, 4}; List *l = *(List **)(base + 0xABBE7C0 + 8 * type[kind]); return l && l->first && l->marks && l->stride >= 0x80 && l->most < 200000 ? l : nullptr; }
static int kindOf(uint8_t *e) { for (int k = 0; k < 3; k++) if (List *t = listOf(k)) if (e >= t->first && e < t->first + (uint64_t)t->most * t->stride) return k; return 3; }
static bool stillThere(pass::Id i) { for (int k = 0; k < 3; k++) if (List *l = listOf(k)) { const uint64_t n = i.b >> 32; if (n < l->most && l->first + n * l->stride == (uint8_t *)i.a) return l->marks[n] == (uint32_t)i.b; } return false; }
static V3 placeOf(const uint8_t *e) { const float *f = (const float *)(e + 0x70); const int16_t *t = (const int16_t *)(e + 0x7C); return {f[0] + 32.f * t[0], f[1] + 32.f * t[1], f[2]}; }
static pass::Id handle(pass::Id i) { alignas(16) uint64_t h[2] = {0, 0}; if (stillThere(i)) ((void (*)(void *, void *, int))(base + 0x2A6520))((void *)i.a, h, 2); return {h[0], h[1]}; }
static pass::Id me() { Call c; return c.go("PLAYER::PLAYER_PED_ID") ? c.ent() : pass::Id{}; }
static std::atomic<bool> passing{true}; static std::atomic<int> tracing2{0};
static bool loosen(pass::Id h, uint32_t kind, int least, int most, uint32_t more = 0) { alignas(16) uint32_t ask[64] = {}; ask[0] = kind; ask[1] = least; ask[2] = most; ask[3] = more; Call c; c.id(h).c.args[c.c.arg_count++] = (uint64_t)ask; return c.go("PED::_REQUEST_RAGDOLL_FOR_PED") && c.yes(); }
static V3 bone(pass::Id h, int tag) { Call c; c.id(h).i(tag).v({}).go("PED::GET_PED_BONE_COORDS"); return c.vec(); }
static bool ask(pass::Id h, const char *what) { Call c; return c.id(h).go(what) && c.yes(); }
static const uint32_t FALL = 0x1D381118; // found by trying (2026-12-28): loose at once in the air, arms, legs and head keep moving, gets up by itself
// The player isn't hurt by a fall out of a portal: proof against knocks from the way out until a moment after landing. Only what wasn't set before is taken off again.
static struct { bool on = false; double since = 0, down = 0; } guard;
static uint32_t proofs(pass::Id h) { Call c; c.id(h).go("ENTITY::GET_ENTITY_PROOFS"); return (uint32_t)c.c.returns[0]; }
// Who has just come out: is it drawn from the first picture on? Followed for 45 pictures, told in one line. Only reads.
// What draws a car (its routine 1435B7040 leaves it out unless it is ready): +854h how many parts, +B14h what is still to be built, +B16h bit 3 ready, +70h where it is drawn, as in the thing itself.
static bool drawsCars(const uint8_t *d) { return d && *(uint64_t *)d == (uint64_t)base + 0x646F010; }
static bool ready(const uint8_t *d) { return d[0xB16] & 8 && *(uint32_t *)(d + 0x854); }
struct Come { int stale = 0, bare = 0; float off = 0; pass::Id id; int kind = 0, frames = 0, in = 0, drawn = 0, listed = 0, first = -1, inFirst = -1, faint = 255, other = 0; float away = 0; char row[48] = {}; }; static Come comes_[16]; static SRWLOCK comeLock = SRWLOCK_INIT;
static pass::Id passed_[64]; static int passedAt = 0;
static void cameOut(pass::Id id, int kind) { passed_[passedAt++ & 63] = id; if (lookOff || !TryAcquireSRWLockExclusive(&comeLock)) return; Come *best = nullptr; for (Come &c : comes_) if (c.id == id) best = &c; for (Come &c : comes_) if (!best && !c.id) best = &c; if (best) { if (!best->id) coming++; *best = {}; best->id = id; best->kind = kind; } ReleaseSRWLockExclusive(&comeLock); }
static void comeTick() {
  if (!coming) return; const uint32_t f = 1 - (frameIndex() & 1); uint8_t **views_ = (uint8_t **)(base + 0x97DFE58 + 0x548 * (size_t)f + 0x210); const View v = viewOf(base + 0xA94BBB0 + 0x730 * (size_t)f); static double from = 0; static int told = 0; const double t = seconds(); if (t - from > 10) from = t, told = 0;
  auto drawnIn = [&](int l, uint8_t *who) -> uint8_t * { if (l < 0 || l >= 34 || !views_[3 * l]) return nullptr; const uint32_t lists = *(uint32_t *)((uint8_t *)(views_ + 3 * l) - 4); if (lists > 64) return nullptr; for (uint32_t w = 0; w < lists; w++) { const uint8_t *q = views_[3 * l] + 0x30 * w; const int32_t n = *(int32_t *)(q + 0x24); const Entry *x = *(Entry **)(q + 0x28); if (n <= 0 || n > 60000 || !x) continue; for (int i = 0; i < n; i++) if (x[i].thing == who && x[i].drawer) return x[i].drawer; } return nullptr; };
  AcquireSRWLockExclusive(&comeLock); for (Come &c : comes_) if (c.id) { if (!stillThere(c.id)) { c = {}; coming--; continue; } uint8_t *e = (uint8_t *)c.id.a; const V3 q = placeOf(e), d = q - v.at; const float z = dot(d, v.ahead); const bool in = z > 1 && std::fabs(dot(d, v.right)) < z * v.tanX * 0.95f && std::fabs(dot(d, v.up)) < z * v.tanY * 0.95f;
    bool listed = false; { const uint8_t *x = base + 0x940BFF0, *end = *(uint8_t **)(base + 0x957F170); if (end >= x && end <= x + 0x20 * 0xB98C) for (; x < end && !listed; x += 0x20) listed = *(uint8_t **)x == e && x[0xC] & 1; }
    const uint8_t *by = drawnIn(mainAt[f], e); const bool drawn = by, other = drawnIn(secondAt[f], e); char how = 'D'; if (drawsCars(by)) { const float off = len(placeOf(by) - q); if (!ready(by)) how = 'n', c.bare++; else if (off > 1.5f) how = 'w', c.stale++, c.off = max(c.off, off); } if (in && c.inFirst < 0) c.inFirst = c.frames; if (drawn && c.first < 0) c.first = c.frames; c.in += in; c.drawn += drawn && in; c.listed += listed; c.other += other; c.faint = min(c.faint, (int)e[0x90]); c.away = len(d); if (c.frames < 45) c.row[c.frames] = drawn ? how : in ? (listed ? 'l' : 'x') : '.'; // D drawn, x in the picture's bounds but unknown to the game's search, l known but not in this view, . out of the picture
    if (++c.frames >= 45) { if (told++ < 12) say(VISE_LOG_INFO, "PortalWorks: came out: %s, %.0f m away: in the picture %d of 45, drawn in %d of those, first there %d, first drawn %d, listed %d, in the other view %d, least solid %d, not ready (n) %d, drawn elsewhere (w) %d by up to %.1f m: %s", c.kind == 1 ? "car" : c.kind ? "thing" : "someone", c.away, c.in, c.drawn, c.inFirst, c.first, c.listed, c.other, c.faint, c.bare, c.stale, c.off, c.row); c = {}; coming--; } }
  ReleaseSRWLockExclusive(&comeLock);
}
// Cars that ought to be in sight and aren't drawn for half a second or more, portal or not: found here, looked at once more by the script thread (is anything of the world in between?), then told. Only reads.
struct Gone { pass::Id id; float away; int looks; bool listed, handler; int solid, detail; }; static Gone gone_[16]; static int goneN = 0; static SRWLOCK goneLock = SRWLOCK_INIT; static uint32_t carLooks = 0;
static void missTick() {
  static uint32_t turn = 0; if (++turn % 5) return; List *l = listOf(pass::CAR); if (!l || !l->first) return; const uint32_t f = 1 - (frameIndex() & 1); const int m = mainAt[f]; uint8_t **views_ = (uint8_t **)(base + 0x97DFE58 + 0x548 * (size_t)f + 0x210); if (m < 0 || m >= 34 || !views_[3 * m]) return; const uint32_t lists = *(uint32_t *)((uint8_t *)(views_ + 3 * m) - 4); if (!lists || lists > 64) return;
  static struct { uint8_t *thing; uint32_t since, last, state; uint32_t model; } bare_[32]; static uint32_t looks = 0, bareLooks = 0; static double from = 0; static int told = 0; const uint32_t turn_ = turn;
  auto notReady = [&](uint8_t *who, const uint8_t *d) { for (auto &b : bare_) if (b.thing == who && turn_ - b.last <= 10) { if (b.last != turn_) bareLooks++; b.last = turn_; b.state |= *(uint16_t *)(d + 0xB14); return; } for (auto &b : bare_) if (!b.thing) { b = {who, turn_, turn_, *(uint16_t *)(d + 0xB14), *(uint32_t *)(d + 0x854)}; bareLooks++; return; } };
  static std::vector<uint8_t *> now_; now_.clear(); for (uint32_t w = 0; w < lists; w++) { const uint8_t *q = views_[3 * m] + 0x30 * w; const int32_t n = *(int32_t *)(q + 0x24); const Entry *x = *(Entry **)(q + 0x28); if (n <= 0 || n > 60000 || !x) continue; for (int i = 0; i < n; i++) { now_.push_back(x[i].thing); if (drawsCars(x[i].drawer)) { looks++; if (!ready(x[i].drawer)) notReady(x[i].thing, x[i].drawer); } } }
  for (auto &b : bare_) if (b.thing && turn - b.last > 10) { if (told++ < 8) { bool through_ = false; for (const pass::Id &p : passed_) through_ |= p.a == (uint64_t)b.thing; say(VISE_LOG_INFO, "PortalWorks: a car was in the lists but not ready to draw for %u pictures, still to build %04X, parts %u, went through a portal %d", b.last - b.since + 5, b.state, b.model, through_); } b = {}; }
  if (seconds() - from > 20) { say(VISE_LOG_INFO, "PortalWorks: car draw records in 20 s: %u looked at, %u times one wasn't ready", looks, bareLooks); from = seconds(); looks = bareLooks = 0; told = 0; } std::sort(now_.begin(), now_.end());
  static uint32_t miss[1024], mark[1024]; const View v = viewOf(base + 0xA94BBB0 + 0x730 * (size_t)f);
  for (uint32_t i = 0; i < l->most && i < 1024; i++) { const uint32_t k = l->marks[i]; if ((k & l->used) != l->used) { miss[i] = 0; continue; } if (mark[i] != k) mark[i] = k, miss[i] = 0; uint8_t *e = l->first + (size_t)i * l->stride; const V3 d = placeOf(e) - v.at; const float z = dot(d, v.ahead);
    if (z < 3 || z > 90 || std::fabs(dot(d, v.right)) > z * v.tanX * 0.85f || std::fabs(dot(d, v.up)) > z * v.tanY * 0.85f) { miss[i] = 0; continue; } carLooks++; if (std::binary_search(now_.begin(), now_.end(), e)) { miss[i] = 0; continue; }
    if (++miss[i] % 6) continue; bool listed = false; const uint8_t *x = base + 0x940BFF0, *end = *(uint8_t **)(base + 0x957F170); if (end >= x && end <= x + 0x20 * 0xB98C) for (; x < end && !listed; x += 0x20) listed = *(uint8_t **)x == e && x[0xC] & 1;
    AcquireSRWLockExclusive(&goneLock); if (goneN < 16) gone_[goneN++] = {{(uint64_t)e, (uint64_t)i << 32 | k}, len(d), (int)miss[i] * 5, listed, *(uint64_t *)(e + 0x28) != 0, e[0x90], e[0x96] & 15}; ReleaseSRWLockExclusive(&goneLock); }
}
static void setProofs(pass::Id h, uint32_t v) { Call c; c.id(h).i(v).i(0).go("ENTITY::SET_ENTITY_PROOFS"); }
static void guardTick(double now_) { if (!guard.on) return; const pass::Id h = me(); if (!h) return; if (ask(h, "PED::IS_PED_RAGDOLL") || ask(h, "ENTITY::IS_ENTITY_IN_AIR")) guard.down = now_; if (now_ - guard.down > 0.5 || now_ - guard.since > 20) { setProofs(h, proofs(h) & ~8u); guard.on = false; } }
static std::atomic<bool> tellFalls{false}; static pass::Id fell; static V3 fellAt; // "falls 1": whoever falls loose out of a portal is followed in the log
#include "ride.hpp"
static SRWLOCK rideLock = SRWLOCK_INIT; static ride::Ride view_; static pass::Id rideBody; static std::atomic<bool> riding{true}; static struct { int n = 0, through = 0; float step = 0; bool had = false, done = false; V3 at; V3 game, body; double t = 0; float age = 0, dt = 0, gameStep = 0, bodyStep = 0, turn = 0; V3 ahead; int state = 0; } rode;
struct Real : pass::Game { typedef pass::Id Id;
  bool limp(Id i) override { return ask(of(i), "PED::IS_PED_RAGDOLL"); }
  bool loosen(Id i, float t) override { const int ms = (int)(max(0.7f, min(8.f, t)) * 1000); const bool ok = ::loosen(of(i), FALL, ms, ms + 3000); if (of(i) == me()) { const uint32_t p = proofs(of(i)); if (!guard.on && !(p & 8)) { setProofs(of(i), p | 8); guard.on = true; } guard.since = guard.down = seconds(); } say(VISE_LOG_INFO, "PortalWorks: loose fall of about %.1f s%s", t, ok ? "" : ", refused"); return ok; }
  Id now_, h_; Id of(Id i) { if (!(i == now_)) { now_ = i; h_ = handle(i); } return h_; } // the one going through
  int list(int kind, Id *o, int most) override { List *l = listOf(kind); if (!l) return 0; const Portal *p = crossing_; int m = 0;
    for (uint32_t i = 0; i < l->most && m < most; i++) { const uint32_t k = l->marks[i]; if ((k & l->used) != l->used) continue; uint8_t *e = l->first + (size_t)i * l->stride; const V3 q = placeOf(e); if (len(q - p[0].f.at) < pass::near_to(kind) || len(q - p[1].f.at) < pass::near_to(kind)) o[m++] = {(uint64_t)e, (uint64_t)i << 32 | k}; } return m; }
  const Portal *crossing_ = nullptr; void fresh() { now_ = {}; }
  bool place(Id i, V3 &q) override { if (!stillThere(i)) return false; q = placeOf((uint8_t *)i.a); return true; }
  bool carried(Id i, int kind) override { if (!of(i)) return true; if (kind == pass::PED) { Call c; if (c.id(of(i)).i(0).i(0).i(0).go("PED::IS_PED_IN_ANY_VEHICLE") && c.yes()) return true; } Call a; return a.id(of(i)).go("ENTITY::IS_ENTITY_ATTACHED") && a.yes(); }
  V3 speed(Id i) override { Call c; c.id(of(i)).i(0).go("ENTITY::GET_ENTITY_VELOCITY"); return c.vec(); } V3 spin(Id i) override { Call c; c.id(of(i)).go("ENTITY::GET_ENTITY_ROTATION_VELOCITY"); return c.vec(); }
  V3 angles(Id i) override { Call c; c.id(of(i)).i(2).go("ENTITY::GET_ENTITY_ROTATION"); return c.vec(); } float heading(Id i) override { Call c; c.id(of(i)).go("ENTITY::GET_ENTITY_HEADING"); return c.num(); }
  // Never _PROCESS_VEHICLE_DUMMY_CONVERSION: it can freeze the game (ThighQuake 0.5.0).
  void real_(Id i, int yes) { Call a; a.id(of(i)).i(yes).go("VEHICLE::SET_DISABLE_SUPERDUMMY"); Call b; b.id(of(i)).i(yes).go("VEHICLE::_PROTECT_VEHICLE_SIMULATION_FLAGS"); }
  void rest(Id i, int kind) override { if (kind == pass::CAR) real_(i, 0); }
  void wake(Id i, int kind) override { if (kind == pass::CAR) real_(i, 1); Call d; d.id(of(i)).i(1).go("ENTITY::SET_ENTITY_DYNAMIC"); Call c; c.id(of(i)).go("PHYSICS::ACTIVATE_PHYSICS"); }
  void put(Id i, V3 q) override { Call c; c.id(of(i)).v(q).i(0).i(0).i(0).f(0).go("ENTITY::SET_ENTITY_COORDS_NO_OFFSET"); } void setSpeed(Id i, V3 q) override { Call c; c.id(of(i)).v(q).go("ENTITY::SET_ENTITY_VELOCITY"); }
  void setSpin(Id i, V3 q) override { Call c; c.id(of(i)).v(q).go("ENTITY::SET_ENTITY_ANGULAR_VELOCITY"); } void setAngles(Id i, V3 q) override { Call c; c.id(of(i)).v(q).i(2).i(1).go("ENTITY::SET_ENTITY_ROTATION"); } void setHeading(Id i, float q) override { Call c; c.id(of(i)).f(q).go("ENTITY::SET_ENTITY_HEADING"); }
  bool size(Id i, int, V3 &mid, V3 &half) override { Call m; if (!m.id(of(i)).go("ENTITY::GET_ENTITY_MODEL")) return false; alignas(16) float lo[8] = {}, hi[8] = {}; Call d; d.c.args[0] = m.c.returns[0]; d.c.args[1] = (uint64_t)lo; d.c.args[2] = (uint64_t)hi; d.c.arg_count = 3; if (!d.go("MISC::GET_MODEL_DIMENSIONS")) return false;
    const V3 a = get(lo), b = get(hi); mid = (a + b) * 0.5f; half = (b - a) * 0.5f; return finite(mid) && finite(half) && half.x > 0.005f && half.y > 0.005f && half.z > 0.005f && half.x < 20 && half.y < 20 && half.z < 20; }
  void nudge(Id i) override { Call c; c.id(of(i)).go("PHYSICS::ACTIVATE_PHYSICS"); }
  float floorAt(Id i, V3 a, float down) override { V3 at; return clear(i, a, a - V3{0, 0, down}, &at) || std::fabs(at.x - a.x) + std::fabs(at.y - a.y) > 0.05f || at.z > a.z || at.z < a.z - down - 0.05f ? -1e9f : at.z; }
  bool clear(Id i, V3 a, V3 b) override { return clear(i, a, b, nullptr); }
  bool clear(Id i, V3 a, V3 b, V3 *where) { Call t; if (!t.v(a).v(b).i(1).id(of(i)).i(7).go("SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE") || !(uint32_t)t.c.returns[0]) return true; alignas(16) uint8_t hit[16] = {}, at[32] = {}, n[32] = {}, e[32] = {};
    Call r; r.i((uint32_t)t.c.returns[0]); for (uint8_t *x : {hit, at, n, e}) r.c.args[r.c.arg_count++] = (uint64_t)x; r.i(0); const bool free_ = !r.go("SHAPETEST::GET_SHAPE_TEST_RESULT") || (uint32_t)r.c.returns[0] != 2 || !hit[0]; if (where) *where = get((const float *)at); return free_; }
  bool waits(Id i, int set) override { if (set < 0) return (*(uint32_t *)(i.a + 0xEC) & 0x40) != 0; Call c; c.id(of(i)).i(set).go("ENTITY::SET_ENTITY_SHOULD_FREEZE_WAITING_ON_COLLISION"); return false; }
  void went(const pass::Body &o, int from, V3 at, V3 v) override { if (o.kind != pass::PED) cameOut(o.id, o.kind); const bool mine_ = of(o.id) == me(); if (!mine_ && o.id.a != rideBody.a) justSent((uint8_t *)o.id.a); /* the player's own camera jumps along, those two already fit */ if (tellFalls && o.kind == pass::PED && o.asked > 0) fell = o.id, fellAt = at; static const char *what[] = {"someone", "a car", "a thing"}; say(VISE_LOG_INFO, "PortalWorks: %s went in at %s with %.1f m/s, out at %.2f %.2f %.2f with %.1f m/s, put down %.2f m off, into %d cars and %d things by %.2f m, rooms %d, up %.2f, id %llx", mine_ ? "the player" : what[o.kind], from ? "orange" : "blue", len(o.was_), at.x, at.y, at.z, len(v), o.kind == pass::PED ? 0.f : o.off, o.crowd, o.crowdThings, o.into, pass::holes_[pass::holesAt].n, o.exit.f.normal.z, (unsigned long long)o.id.a); if (o.id.a == rideBody.a) { const Wish w = now(); const Portal &a = from ? w.out : w.in, &b = from ? w.in : w.out; V3 d = v; bool told = false;
      AcquireSRWLockExclusive(&rideLock); if (riding) view_.cross(a, b, inPlace, at, seconds()); if (view_.had) d = view_.last.ahead, told = true; ReleaseSRWLockExclusive(&rideLock);
      if (!told) { AcquireSRWLockShared(&lock); d = through(a, b, eye.ahead); ReleaseSRWLockShared(&lock); }
      if (o.kind == pass::CAR && len(v) > 1) { const V3 m = through(a, b, o.was_); if (len(m) > 0.1f && dot(unit(m), unit(v)) < 0.95f) d = unit(v); } // the car was turned to the way out: look along with it
      if (std::fabs(d.z) > 0.6f) { d = std::sqrt(v.x * v.x + v.y * v.y) > 1 ? v : b.f.normal; d.z = -0.15f; if (std::fabs(d.x) + std::fabs(d.y) < 0.05f) d.x = 1; d = unit(d); } // not staring at the sky or the ground after a turn on end
      turnCamera(o.id, d); } }
  void saved(const pass::Body &o, const char *why, V3 at) override { if (strstr(why, "knocked")) { static int k = 0; if (k < 60 && o.kind == pass::CAR) leftTell(o.lostFrom); if (k++ < 400) say(VISE_LOG_INFO, "PortalWorks: knock: id %llx kind %d turned by %.1f degrees, into %d cars and %d things by %.2f m, %.3f s after", (unsigned long long)o.id.a, o.kind, o.tilt, o.crowd, o.crowdThings, o.into, o.lostFor); } static double from = 0; static int told = 0; const double t = seconds(); if (t - from > 20) from = t, told = 0; static const char *what[] = {"someone", "a car", "a thing"}; if (told++ < 12) say(VISE_LOG_INFO, "PortalWorks: made to come out: %s %s (try %d), at %.2f %.2f %.2f; it was at %.2f %.2f %.2f, %.2f in front, a step before at %.2f %.2f %.2f, %.3f s after, moving %.1f %.1f %.1f, should %.1f %.1f %.1f; wall %d, up %.2f", what[o.kind], why, o.tries, at.x, at.y, at.z, o.lostAt.x, o.lostAt.y, o.lostAt.z, side(o.exit, o.lostAt), o.lostFrom.x, o.lostFrom.y, o.lostFrom.z, o.lostFor, o.lostSpeed.x, o.lostSpeed.y, o.lostSpeed.z, o.leaves.x, o.leaves.y, o.leaves.z, o.inside, o.lostUp); }
  void goes(V3 q) override { inPlace = q; } V3 inPlace; // where the body was when it went in
  void turnCamera(Id body, V3 d) { Call h; h.id(of(body)).go("ENTITY::GET_ENTITY_HEADING"); float a = pass::headingOf(d) - h.num(); while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f;
    Call c; c.f(a).f(std::asin(max(-1.f, min(1.f, d.z)))).go("CAMERA::_CUT_GAMEPLAY_CAM_TO_RELATIVE_HEADING_AND_PITCH"); }
};
// The player's view, as it is mixed for each picture (140F603F0 checks it for a cut, then everything uses it).
typedef uint64_t (*Mix)(void *, uint8_t *, uint64_t, uint64_t); static Mix mix;
static std::atomic<uint32_t> mixed{0}, understood{0};
static uint64_t onMix(void *v, uint8_t *frame, uint64_t c, uint64_t d) {
  mixed++;
  const uint32_t from = rva(_ReturnAddress()); if (!alive || !riding || !frame || (from < 0xB000000 && from != 0xC6CB00)) return mix(v, frame, c, d);
  float *f = (float *)frame; ride::Pose p{get(f), get(f + 4), get(f + 8), get(f + 12)}; int16_t *tile = (int16_t *)(frame + 0x3C); p.at.x += 32.f * tile[0]; p.at.y += 32.f * tile[1]; // metres within a tile of 32 m, like all places in this game
  { AcquireSRWLockShared(&lock); const V3 e = eye.at; ReleaseSRWLockShared(&lock); if (len(p.at - e) > 400 && !view_.on) { AcquireSRWLockExclusive(&rideLock); view_ = {}; rode.had = false; ReleaseSRWLockExclusive(&rideLock); return mix(v, frame, c, d); } } // not a place it can be: hands off
  if (!finite(p.at) || std::fabs(len(p.right) - 1) > 0.02f || std::fabs(len(p.ahead) - 1) > 0.02f || len(cross(p.right, p.ahead) - p.up) > 0.05f) return mix(v, frame, c, d);
  understood++; const Wish w = now(); const bool open = w.on && w.has[0] && w.has[1] && !w.plain && !w.entryIsMirror; const Portal both[2] = {w.in, w.out}; bool changed = false;
  AcquireSRWLockExclusive(&rideLock); if (rideBody && stillThere(rideBody)) { const bool was = view_.on; const V3 game = p.at, bodyAt = placeOf((uint8_t *)rideBody.a); const double t = seconds(); changed = view_.show(p, placeOf((uint8_t *)rideBody.a), both, open, seconds());
    if (was || view_.on) { rode.n++; if (rode.had) { float s = len(p.at - rode.at); bool th = false; for (int k = 0; k < 2; k++) { const float m = len(p.at - throughAt(both[k], both[1 - k], rode.at)); if (m < s) s = m, th = true; } if (th) rode.through++; if (s > rode.step) { rode.step = s; rode.age = (float)(t - view_.since); rode.dt = (float)(t - rode.t); rode.gameStep = len(game - rode.game); rode.bodyStep = len(bodyAt - rode.body); rode.state = (view_.on ? 1 : 0) + (view_.passed ? 2 : 0) + (view_.mapped ? 4 : 0) + (view_.close_ ? 8 : 0); } } if (was && !view_.on) rode.done = true; }
    rode.at = p.at; rode.had = true; rode.game = game; rode.body = bodyAt; rode.t = t; } else view_ = {}, rode.had = false;
  ReleaseSRWLockExclusive(&rideLock);
  if (changed && finite(p.at) && finite(p.right) && finite(p.ahead) && finite(p.up)) { put(f, p.right); put(f + 4, p.ahead); put(f + 8, p.up); const int kx = (int)std::floor(p.at.x / 32 + 0.5f), ky = (int)std::floor(p.at.y / 32 + 0.5f); put(f + 12, {p.at.x - 32.f * kx, p.at.y - 32.f * ky, p.at.z}); tile[0] = (int16_t)kx; tile[1] = (int16_t)ky; }
  return mix(v, frame, c, d);
}
// Which body the camera follows: the player's own, or the car they sit in.
static void rideTick() {
  pass::Id h = me(); if (h) { Call in; if (in.id(h).i(0).i(0).i(0).go("PED::IS_PED_IN_ANY_VEHICLE") && in.yes()) { Call c; if (c.id(h).i(0).go("PED::GET_VEHICLE_PED_IS_USING") && c.ent()) h = c.ent(); } }
  pass::Id b{}; if (h) { alignas(16) uint64_t q[2] = {h.a, h.b}; if (uint8_t *e = ((uint8_t *(*)(void *))(base + 0x7BA630))(q)) for (int k = 0; k < 2; k++) if (List *l = listOf(k)) if (e >= l->first && e < l->first + (size_t)l->most * l->stride && (size_t)(e - l->first) % l->stride == 0) { const uint64_t n = (e - l->first) / l->stride; b = {(uint64_t)e, n << 32 | l->marks[n]}; } }
  AcquireSRWLockExclusive(&rideLock); if (!(b == rideBody)) { rideBody = b; if (!view_.on) view_ = {}, rode.had = false; } const auto r = rode; if (rode.done) rode.done = false, rode.n = rode.through = 0, rode.step = 0; ReleaseSRWLockExclusive(&rideLock);
  if (r.done) say(VISE_LOG_INFO, "PortalWorks: the view came through: %d pictures, at most %.2f m from one to the next, %d times through; that was %.2f s in, over %.0f ms, state %d, the game's own moved %.2f m, the body %.2f m", r.n, r.step, r.through, r.age, r.dt * 1000, r.state, r.gameStep, r.bodyStep);
}
static void goneTell(Real &g) { if (lookFailed.exchange(false)) say(VISE_LOG_WARN, "PortalWorks: looking at the game's draw records failed once and is off now"); if (lookOff) return; Gone h[16]; if (!TryAcquireSRWLockExclusive(&goneLock)) return; const int n = goneN; memcpy((void *)h, (void *)gone_, sizeof h); goneN = 0; ReleaseSRWLockExclusive(&goneLock); static double from = 0; static int told = 0, hidden_ = 0, bare = 0; const double t = seconds(); AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock);
  for (int i = 0; i < n; i++) { V3 q; if (!g.place(h[i].id, q)) continue; const V3 up{0, 0, 0.8f}; if (!g.clear(h[i].id, e.at, q + up)) { hidden_++; continue; } bare++; if (told++ >= 6) continue; bool through_ = false; for (const pass::Id &p : passed_) through_ |= p == h[i].id; Call m; m.id(g.of(h[i].id)).go("ENTITY::GET_ENTITY_MODEL"); Call vis; vis.id(g.of(h[i].id)).go("ENTITY::IS_ENTITY_VISIBLE");
    say(VISE_LOG_INFO, "PortalWorks: not drawn: car %08X, %.0f m away, for %d pictures, nothing in between; went through a portal %d, known to the search %d, has a model to draw %d, solid %d, detail %d, visible %d", (uint32_t)m.c.returns[0], h[i].away, h[i].looks, through_, h[i].listed, h[i].handler, h[i].solid, h[i].detail, (int)vis.yes()); }
  if (t - from > 20) { say(VISE_LOG_INFO, "PortalWorks: cars not drawn in 20 s: %d in plain sight, %d behind something, of %u looks", bare, hidden_, carLooks); from = t; told = hidden_ = bare = 0; carLooks = 0; } }
static Real real; static pass::Crossing crossing; static std::atomic<int> wantSend{-1}; static pass::Id follow; static int followKind;
// "limp <kind>": for trying. Someone close is let fall in front of the camera and asked to go loose in one of the game's ways; what their hands do is written down.
static std::atomic<int> wantLimp{-1};
static const uint32_t LOOSE[] = {0, 0x4349E22B, 0x1D381118, 0xE7A8CDF1}; // nothing, relax, one without a known name, script
static void limpTick() {
  static pass::Id who; static int left, kind; static V3 from; const int k = wantLimp.exchange(-1); AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock);
  static bool proof = false;
  if (k >= 0 && k < 5) { static pass::Id ids[1024]; real.fresh(); int n = 0; if (List *l = listOf(pass::PED)) for (uint32_t i = 0; i < l->most && n < 1024; i++) { const uint32_t m = l->marks[i]; if ((m & l->used) != l->used) continue; uint8_t *p = l->first + (size_t)i * l->stride; if (len(placeOf(p) - e.at) < 60) ids[n++] = {(uint64_t)p, (uint64_t)i << 32 | m}; } const pass::Id self = me(); float best = 60; who = {}; for (int i = 0; i < n; i++) { V3 q; if (real.place(ids[i], q) && len(q - e.at) < best && len(q - e.at) > 1 && !(real.of(ids[i]) == self) && !real.carried(ids[i], pass::PED)) best = len(q - e.at), who = ids[i]; }
    if (!who) { say(VISE_LOG_INFO, "PortalWorks: nobody to try"); return; } kind = k; left = 150; const V3 f = unit(V3{e.ahead.x, e.ahead.y, 0}); from = e.at + f * 9.f + V3{0, 0, 9}; real.waits(who, 0); real.put(who, from); real.setSpeed(who, V3{f.y, -f.x, 0} * 4.f); Call t; t.id(real.of(who)).go("PED::_GET_PED_FALL_HEIGHT_THRESHOLD");
    proof = k == 4; if (proof) setProofs(real.of(who), proofs(real.of(who)) | 8); const bool ok = k ? loosen(real.of(who), LOOSE[k == 4 ? 2 : k], 1500, 6000) : false; Call hp; hp.id(real.of(who)).go("ENTITY::GET_ENTITY_HEALTH"); Call pr; pr.id(real.of(who)).go("ENTITY::GET_ENTITY_PROOFS"); say(VISE_LOG_INFO, "PortalWorks: limp %d, asked %d, falls from %.2f m, health %d, proofs %X", k, ok, t.num(), (int)hp.c.returns[0], (unsigned)pr.c.returns[0]); }
  if (fell) { who = fell; from = fellAt; fell = {}; kind = 9; left = 150; proof = false; }
  if (left <= 0 || !who) return; left--; V3 q; if (!real.place(who, q)) { left = 0; return; } real.fresh(); if (kind == 4 && left > 130 && left < 143) real.setSpeed(who, V3{e.ahead.y, -e.ahead.x, -2.f} * 1.f + V3{e.ahead.y, -e.ahead.x, 0} * 4.f); if (!left && proof) setProofs(real.of(who), proofs(real.of(who)) & ~8u); if (left % 10) return; const pass::Id h = real.of(who); const V3 v = real.speed(who), l = bone(h, 34606) - q, r = bone(h, 22798) - q, d = bone(h, 21030) - q; Call hp; hp.id(h).go("ENTITY::GET_ENTITY_HEALTH");
  say(VISE_LOG_INFO, "PortalWorks: limp %d: fell %.2f, speed %.1f %.1f %.1f, loose %d falling %d air %d, left %.2f %.2f %.2f right %.2f %.2f %.2f head %.2f %.2f %.2f, health %d, proofs %X", kind, from.z - q.z, v.x, v.y, v.z, ask(h, "PED::IS_PED_RAGDOLL"), ask(h, "PED::IS_PED_FALLING"), ask(h, "ENTITY::IS_ENTITY_IN_AIR"), l.x, l.y, l.z, r.x, r.y, r.z, d.x, d.y, d.z, (int)hp.c.returns[0], proofs(h));
}
// Where the hand is, the arm raised to hold the device up, the light a shot throws on the street, and how light it is. Once a tick, on the script thread.
static std::atomic<bool> gunOut{false}; static bool gunIsOut() { return gunOut; }
static void loadGun() { char d[MAX_PATH]; folder(d); static gun::Model fresh; std::string why; const bool ok = gun::load(d, fresh, why); if (ok) { AcquireSRWLockExclusive(&handLock); AcquireSRWLockExclusive(&modelLock); model = fresh; ReleaseSRWLockExclusive(&modelLock); ReleaseSRWLockExclusive(&handLock); } say(ok ? VISE_LOG_INFO : VISE_LOG_WARN, "PortalWorks: gun model: %zu triangles, %zu parts, %.2f m long%s%s", fresh.faces.size(), fresh.parts.size(), fresh.length, why.empty() ? "" : ": ", why.c_str()); }
static V3 boneAt(pass::Id who, int tag) { Call c; return c.id(who).i(tag).v({}).go("PED::GET_PED_BONE_COORDS") ? c.vec() : V3{}; }
static void lamp(V3 at, int who, float range, float strength) { const V3 c = gun::colourOf(who); Call l; l.v(at).i((int)(c.x * 255)).i((int)(c.y * 255)).i((int)(c.z * 255)).f(range).f(strength).go("GRAPHICS::DRAW_LIGHT_WITH_RANGE"); }
// The hold: nothing real in the hand (a real pistol brought its aim walk, its shots and its zoom along). The arm mimics it and the device is drawn in the hand.
static pass::Id thingOf(const pass::Id &h) { if (!h) return {}; alignas(16) uint64_t q[2] = {h.a, h.b}; uint8_t *e = ((uint8_t * (*)(void *))(base + 0x4372D0))(q); List *l = listOf(2); if (!e || !l || e < l->first || e >= l->first + (uint64_t)l->most * l->stride || (e - l->first) % l->stride) return {}; const uint64_t n = (e - l->first) / l->stride; return {(uint64_t)e, n << 32 | l->marks[n]}; }
static struct Hold { bool on = false, empty = false, left = false; uint32_t had = 0, other = 0; double asked = -10, since = 0; } hold; static bool raised = false;
static bool aimingNow() { return raised; }
// Every shot of every gun goes through here; +50h of the order: who fires. While the portal gun is out the player never does: it is no real gun and there is none in the hand.
static std::atomic<uint64_t> noShots{0}; static std::atomic<uint32_t> kept{0}; typedef uint32_t (*FireGun)(void *, uint8_t *, uint64_t, uint64_t); static FireGun fireGun;
static uint32_t onFireGun(void *gun_, uint8_t *order, uint64_t a, uint64_t b) { const uint64_t w = noShots; if (alive && w && order && *(uint64_t *)(order + 0x50) == w) { kept++; return 0; } return fireGun(gun_, order, a, b); }
static uint32_t inHand(pass::Id who) { alignas(16) uint32_t h[4] = {}; Call c; c.id(who); c.c.args[c.c.arg_count++] = (uint64_t)h; c.i(0).i(0); return c.go("WEAPON::GET_CURRENT_PED_WEAPON") ? h[0] : 0; }
static uint32_t chosen(pass::Id who) { Call c; return c.id(who).go("WEAPON::GET_SELECTED_PED_WEAPON") ? (uint32_t)c.c.returns[0] : 0; }
static bool bare(uint32_t w) { return !w || w == 0x5595784F || w == 0xA2719263; } // nothing in the hand: also for a moment while one weapon is swapped for another
static void draw(pass::Id who, uint32_t weapon) { Call c; c.id(who).i(weapon).i(1).i(0).i(0).i(0).i(0).go("WEAPON::SET_CURRENT_PED_WEAPON"); }
static const uint32_t EMPTY = 0x5595784F;
static void letGo(pass::Id who) { if (hold.on && who && !hold.left && !bare(hold.had)) draw(who, hold.had); hold = {}; }
// The game's own camera work (standing still for a while): nobody is aiming then, so the arm goes down.
static bool filmed() { static double looked = -10, since = 0; static bool now = false; static int draws = 0; const double t = seconds(); if (t - looked < 0.1) return now; looked = t; Call a, b; const bool is = (a.go("CAMERA::IS_CINEMATIC_IDLE_CAM_RENDERING") && a.yes()) || (b.go("CAMERA::IS_CINEMATIC_CAM_RENDERING") && b.yes());
  if (is != now) { if (is) since = t, draws = gunDraws; else say(VISE_LOG_INFO, "PortalWorks: gun: the game's own camera was on for %.1f s, the gun drawn %d times", t - since, gunDraws - draws); now = is; } return now; }
static void holdTick(pass::Id who) { // on foot: an empty hand; the arm only mimics holding something. What was in it comes back afterwards
  const double t = seconds(); const uint32_t now = inHand(who), want = chosen(who); if (!hold.on) hold = {}, hold.on = true, hold.had = now, say(VISE_LOG_INFO, "PortalWorks: gun: nothing real in the hand from now on; it was %08X", now);
  { static uint32_t n0 = 0, w0 = 0; static int told = 0; if ((now != n0 || want != w0) && told < 60) told++, say(VISE_LOG_INFO, "PortalWorks: gun: in hand %08X, chosen %08X", now, want); n0 = now; w0 = want; }
  { Call p; if (p.go("PLAYER::PLAYER_ID")) { Call c; c.i((uint32_t)p.c.returns[0]).i(1).go("PLAYER::DISABLE_PLAYER_FIRING"); } }
  if (!hold.empty) { if (bare(now) && bare(want)) hold.empty = true; else if (t - hold.asked > 1) hold.asked = t, draw(who, EMPTY); return; }
  // A weapon was chosen: the portal gun goes away like any other, and that one stays in the hand.
  const uint32_t other = !bare(want) ? want : !bare(now) ? now : 0; if (other != hold.other) hold.other = other, hold.since = t;
  if (other && !hold.left && t - hold.since > 0.05) { hold.left = true; say(VISE_LOG_INFO, "PortalWorks: gun: %08X was chosen, the portal gun goes away", other); if (host->emit_event) host->emit_event(host->ctx, text("portalworks.away"), {"{}", 2}, 0); }
}
static void gunTick() {
  static double looked = -10, out = -1, before_ = 0; static bool told = false; const double t = seconds(); Hand h; AcquireSRWLockShared(&handLock); const Fit f = fit; const V3 way = pointing; gun::Shot s[4]; memcpy(s, shots_, sizeof s); ReleaseSRWLockShared(&handLock);
  for (const gun::Shot &q : s) { const float age = (float)(t - q.t), T = gun::flight(q); if (age < 0 || age > T + 0.45f) continue; const float k = f.effects; if (age < 0.12f) lamp(q.from, q.who, 6, 12 * k * (1 - age / 0.12f)); if (age < T) lamp(q.from + (q.to - q.from) * (age / T), q.who, 7, 9 * k); else lamp(q.to + q.n * 0.4f, q.who, q.hit ? 9.f : 4.f, (q.hit ? 16 : 6) * k * (1 - (age - T) / 0.45f)); }
  if (!gunOut) { out = -1; told = false; AcquireSRWLockExclusive(&handLock); hand.on = false; ReleaseSRWLockExclusive(&handLock); noShots = 0; raised = false; if (hold.on) letGo(me()); return; } if (out < 0) out = t;
  const pass::Id who = me(); Call car; const bool foot = who && rideBody && stillThere(rideBody) && car.id(who).i(0).i(0).i(0).go("PED::IS_PED_IN_ANY_VEHICLE") && !car.yes(); if (!foot) hold.empty = false, raised = false; // out of a car with a weapon in the hand: put away again
  noShots = foot ? rideBody.a : 0; { static uint32_t told_ = 0; static double at_ = 0; const uint32_t n = kept; if (n != told_ && t - at_ > 5) at_ = t, say(VISE_LOG_INFO, "PortalWorks: gun: %u shots of a real weapon kept in", n - told_), told_ = n; }
  if (foot) { 
    const V3 body = placeOf((uint8_t *)rideBody.a); const gun::Arm r = gun::arm(body, [&](int tag) { Call q; return q.id(who).i(tag).go("PED::GET_PED_BONE_INDEX") && (int)q.c.returns[0] >= 0; }, [&](int tag) { return boneAt(who, tag); }); const V3 palm = r.palm, elbow = r.elbow, shoulder = r.shoulder; Call c; const float turn = c.id(who).go("ENTITY::GET_ENTITY_HEADING") ? c.num() : 0; h.ahead = pass::turnOf({0, 0, turn}).ahead;
    h.on = true; h.body = rideBody; h.off = gun::beside(h.ahead); holdTick(who); const V3 left{-h.ahead.y, h.ahead.x, 0}, high{0, 0, 1};
    static V3 wasAt; static double wasT = 0; static float pace = 0; static bool quick = false; { const float dt = (float)(t - wasT); if (dt > 0.2f || dt <= 0) pace = 0; else { V3 d = body - wasAt; d.z = 0; const float u = len(d) / dt; if (u < 20) pace += (u - pace) * (1 - std::exp(-8 * dt)); } wasAt = body; wasT = t; quick = pace > (quick ? 2.2f : 2.9f); }
    double shot; AcquireSRWLockShared(&handLock); shot = lastShot; ReleaseSRWLockShared(&handLock); Call loose; const bool limp = loose.id(who).go("PED::IS_PED_RAGDOLL") && loose.yes(), firing = t - shot < 0.9;
    // Raised right after a shot, and while standing or walking; running, the arm swings freely with the gun in the hand. Nothing here slows the legs: it is the arm alone.
    raised = r.set >= 0 && !limp && !filmed() && (firing || (f.arm && !quick)); static float nearNow = 0, lookNow = 0; float closeTo = 0; const gun::Grip pose{unit(h.ahead * 0.97f - high * 0.22f), unit(high + h.ahead * 0.22f)}; gun::Grip in{h.ahead, high};
    if (r.set >= 0) { static const int tips[2][3] = {{58867, 58868, 58870}, {gun::bone("SKEL_R_FINGER10"), gun::bone("SKEL_R_FINGER20"), gun::bone("SKEL_R_FINGER40")}}; in = gun::grip(r, boneAt(who, tips[r.set][0]), boneAt(who, tips[r.set][1]), boneAt(who, tips[r.set][2]), h.ahead); h.off = palm + in.ahead * 0.07f - body;
      const V3 to = firing ? shoulder + way * 0.44f + left * 0.04f - high * 0.15f : shoulder + h.ahead * 0.33f + left * 0.05f - high * 0.27f; if (raised) { Call a; a.id(who).i(4).id({}).i(0).v(to).i(0).i(160).i(250).go("PED::SET_IK_TARGET"); closeTo = 1 - (len(palm - to) - 0.12f) / 0.25f; closeTo = closeTo < 0 ? 0 : closeTo > 1 ? 1 : closeTo; } // 4: right arm; no thing to follow: a place in the world
      if (!told && t - out > 2) say(VISE_LOG_INFO, "PortalWorks: gun: in the hand (bone numbers %s, fingers %d); the arm is %.2f m from where it should be; hand points %.2f %.2f %.2f, its top %.2f %.2f %.2f, body %.2f %.2f", r.set ? "by name" : "fixed", in.fingers, len(palm - to), in.ahead.x, in.ahead.y, in.ahead.z, in.up.x, in.up.y, in.up.z, h.ahead.x, h.ahead.y), told = true; }
    else if (!told && t - out > 2) say(VISE_LOG_WARN, "PortalWorks: gun: no arm found, it floats beside the shoulder"), told = true;
    const float dt = (float)min(0.1, t - before_), ease = 1 - std::exp(-12 * dt); nearNow += (closeTo - nearNow) * ease; lookNow += ((firing ? closeTo : 0) - lookNow) * ease; h.aimed = lookNow; h.way = gun::mix(in, pose, nearNow);
    { const uint8_t *o = (const uint8_t *)rideBody.a; const V3 ax = get((const float *)(o + 0x40)), ay = get((const float *)(o + 0x50)), az = get((const float *)(o + 0x60)); auto own = [&](V3 a) { return V3{dot(a, ax), dot(a, ay), dot(a, az)}; }; h.off = own(h.off); h.way.ahead = own(h.way.ahead); h.way.up = own(h.way.up); } }
  before_ = t;
  if (t - looked > 0.5) { looked = t; Call a, b, i; const float hour = a.go("CLOCK::GET_CLOCK_HOURS") ? (float)(int)a.c.returns[0] + (b.go("CLOCK::GET_CLOCK_MINUTES") ? (int)b.c.returns[0] / 60.f : 0) : 12; const bool inside = who && i.id(who).go("INTERIOR::GET_INTERIOR_FROM_ENTITY") && i.yes(); dayLight = gun::daylight(hour, 6.2f, 20.2f, inside); }
  AcquireSRWLockExclusive(&handLock); hand = h; ReleaseSRWLockExclusive(&handLock);
}
static void crossTick() {
  rideTick();
  guardTick(seconds());
  static double before = 0; float dt = (float)max(0.001, min(0.1, seconds() - before)); // the game's own clock where it has one: slow motion is slow for what is moved by hand too
  { static int told = 0; Call c; const bool ok = c.go("MISC::GET_FRAME_TIME"); const float t = ok ? c.num() : 0; if (told < 120 && ok && passing && ++told == 120) say(VISE_LOG_INFO, "PortalWorks: clock: the game says %.4f s, measured %.4f s", t, dt); if (t > 0.0005f && t < 0.1f) dt = t; }
  const Wish w = now(); crossing.p[0] = w.in; crossing.p[1] = w.out; const Portal both[2] = {w.in, w.out}; real.crossing_ = both; real.fresh(); crossing.tick(real, passing && w.on && w.has[0] && w.has[1] && !w.plain && !w.entryIsMirror, w.in, w.out, dt); before = seconds();
  goneTell(real); { static pass::Half h[MOSTHALVES]; const int n = bothHalves ? crossing.halves(real, h, MOSTHALVES) : 0; if (n > mostHalves) mostHalves = n; AcquireSRWLockExclusive(&halfLock); halfCount = n; memcpy((void *)halfNow, (void *)h, sizeof h); ReleaseSRWLockExclusive(&halfLock); halfTell(); }
  { static float told = 1; const float m = crossing.open.most(); if (m > told * 1.2f && crossing.big) say(VISE_LOG_INFO, "PortalWorks: needs %.1f by %.1f m (only for it, unseen) for kind %d, %.1f by %.1f by %.1f m, in %d out %d under %d falling %d", 2 * w.in.halfW * crossing.open.w, 2 * w.in.halfH * crossing.open.h, crossing.big->kind, 2 * crossing.big->half.x, 2 * crossing.big->half.y, 2 * crossing.big->half.z, crossing.big->in, crossing.big->leave, crossing.big->sink, crossing.big->falling), told = m; if (m <= 1) told = 1; }
  const int k = wantSend.exchange(-1); // for trying: the nearest one of a kind is thrown at the first portal
  if (k >= 0 && k < 3 && crossing.on) { static pass::Id ids[1024]; const int n = real.list(k, ids, 1024); const pass::Id self = me(); float best = 0, past = 0; follow = {};
    for (int t = 0; t < 8 && !follow; t++) { best = 60; pass::Id c; for (int i = 0; i < n; i++) { V3 q; if (!real.place(ids[i], q)) continue; const float d = len(q - w.in.f.at); if (d > past && d < best) best = d, c = ids[i]; } if (!c) break; past = best; if (!(real.of(c) == self) && !real.carried(c, k)) follow = c; }
    if (follow) { followKind = k; const float up = std::fabs(w.in.f.normal.z) > 0.7f ? 0.f : 0.3f; real.put(follow, w.in.f.at + w.in.f.normal * (k == 1 ? 4.f : 2.f) + V3{0, 0, up}); real.waits(follow, 0); if (k) real.wake(follow, k); real.setSpeed(follow, w.in.f.normal * -(k == 1 ? 9.f : 5.f)); tracing2 = 60; say(VISE_LOG_INFO, "PortalWorks: thrown, it was %.1f m away", best); crossing.wait = 0; } else say(VISE_LOG_INFO, "PortalWorks: nothing to throw"); }
  if (tracing2 > 0 && follow && w.on) { tracing2--; V3 q; if (real.place(follow, q)) { if (followKind == pass::CAR && tracing2 > 45) { real.wake(follow, followKind); if (len(real.speed(follow)) < 0.5f && side(w.in, q) > 1.5f) real.setSpeed(follow, w.in.f.normal * -9.f); } const V3 v = real.speed(follow), r = real.angles(follow); Call fw; fw.id(real.of(follow)).go("ENTITY::GET_ENTITY_FORWARD_VECTOR"); const float off = len(fw.vec() - pass::turnOf(r).ahead); if (tracing2 % 4 == 0) say(VISE_LOG_INFO, "PortalWorks: shown %.2f x %.2f at %.2f %.2f %.2f, speed %.2f %.2f %.2f, turned %.2f %.2f %.2f (off by %.3f), in front of blue %.2f, orange %.2f, let go %u", crossing.open.w, crossing.open.h, q.x, q.y, q.z, v.x, v.y, v.z, r.x, r.y, r.z, off, side(w.in, q), side(w.out, q), pass::dropped.load()); } }
}

static bool numbers(const char *c, float *v, int n) {
  for (int i = 0; i < n; i++) { char *e; v[i] = strtof(c, &e); if (e == c || !std::isfinite(v[i])) return false; c = e; }
  return true;
}
// "off" | "mirror <exit>" | "pair <entry> <exit>"; a portal: place, normal, up (9 numbers), half width, half height.
static std::atomic<bool> held{false}, watching{false}; static thread_local bool fromScript = true;
static void VISE_CALL onSet(void *, vise_str_view_t, vise_str_view_t p) {
  char s[900]; if (!p.len || p.len >= sizeof s) return;
  memcpy(s, p.data, p.len); s[p.len] = 0; const char *c = s; if (*c == '"') c++;
  if (!strncmp(c, "dim", 3)) { const int d = atoi(c + 3); if (d > 0 && d < 256) dim = d; return; }
  if (!strncmp(c, "picture", 7)) { const int p = atoi(c + 7); if (p >= 0 && p < PICTURES) pick = p; return; }
  if (!strncmp(c, "frame", 5)) { if (tracing != 2) tracing = 1; return; }
  if (!strncmp(c, "write", 5)) { if (tracing == 3 && !saving) { writeNotes(); tracing = 0; saving = true; album = atoi(c + 5); if (HANDLE t = CreateThread(nullptr, 0, savePictures, nullptr, 0, nullptr)) CloseHandle(t); else saving = false; } return; }
  if (!strncmp(c, "try", 3)) { const int n = atoi(c + 3); if (n >= 0 && n < 4) trying = n; most_ = 0; return; }
  if (!strncmp(c, "measure", 7)) { if (measuring < 0) { measuring = trying.load(); if (HANDLE t = CreateThread(nullptr, 0, measure, nullptr, 0, nullptr)) CloseHandle(t); else measuring = -1; } return; }
  if (!strncmp(c, "settle", 6)) { settle(); return; }
  if (!strncmp(c, "clear", 5)) { farClear = atoi(c + 5) != 0; return; }
  if (!strncmp(c, "touch", 5)) { say(VISE_LOG_INFO, "PortalWorks: %u sets of contacts", touches.exchange(0)); tellTouch = 12; Sleep(300); for (int k = tellTouch > 0 ? tellTouch.load() : 0; k < 12; k++) { const uint8_t *r = touchRaw[k]; char t[1400]; int n = 0; for (int i = 0; i < 0x90 + 0xF0; i += 4) { const float f = *(float *)(r + i); const uint32_t u = *(uint32_t *)(r + i); if (i % 16 == 0) n += snprintf(t + n, sizeof t - n, i == 0x90 ? " || " : "| "); if (u && std::fabs(f) > 1e-4f && std::fabs(f) < 1e5f) n += snprintf(t + n, sizeof t - n, "%.3f ", f); else n += snprintf(t + n, sizeof t - n, "%X ", u); } say(VISE_LOG_INFO, "PortalWorks: touch %d from %X: %.*s", k, touchFrom[k], n > 700 ? 700 : n, t); if (n > 700) say(VISE_LOG_INFO, "PortalWorks: ... %s", t + 700); } return; }
  if (!strncmp(c, "state", 5)) { tellState = 1; return; }
  if (!strncmp(c, "glow ", 5)) { askedPower = (float)atof(c + 5); say(VISE_LOG_INFO, "PortalWorks: glow drew %d pieces", glowPieces.load()); return; } // 0: by the light, -1: none
  if (!strncmp(c, "depth ", 6)) { depthMode = atoi(c + 6); return; } // 0: as it was up to 0.5.0, covering everything
  if (!strncmp(c, "scene ", 6)) { inScene = atoi(c + 6); say(VISE_LOG_INFO, "PortalWorks: drawn into the scene %d times", sceneDraws.load()); return; }
  if (!strncmp(c, "quality ", 8)) { setQuality(atoi(c + 8)); return; }
  if (!strncmp(c, "time", 4)) { wantTime = true; return; }
  if (!strncmp(c, "screen", 6)) { album = atoi(c + 6); if (HANDLE t = CreateThread(nullptr, 0, [](void *) -> DWORD { char d[MAX_PATH + 20], p[MAX_PATH + 80]; folder(d); strcat(d, "\\screens"); CreateDirectoryA(d, nullptr); // only the finished screen, from the frame written down last
      const int n = min(noted.load(), 3000); int k = 0; for (int i = 0; i < n; i++) { const Note &q = notes[i]; if (q.kind != 1 || !q.t[0] || (q.from != 0x1B9EFBB && q.from != 0x4ADE69) || q.w[0] < 1000) continue; snprintf(p, sizeof p, "%s\\%d-%d-%X.raw", d, album.load(), k++, q.from); float lit = 0; save::one(q.t[0], p, 0, &lit); } say(VISE_LOG_INFO, "PortalWorks: screens saved, %d", k); return 0; }, nullptr, 0, nullptr)) CloseHandle(t); return; }
  if (!strncmp(c, "burst", 5)) { if (HANDLE t = CreateThread(nullptr, 0, [](void *) -> DWORD { char d[MAX_PATH + 20], p[MAX_PATH + 80]; folder(d); strcat(d, "\\burst"); CreateDirectoryA(d, nullptr); // both portals' pictures, over and over
      for (int i = 0; i < 20 && alive; i++) for (int w = 0; w < 2; w++) if (uint8_t *x = pictureOf(w)) { snprintf(p, sizeof p, "%s\\%02d-%d.raw", d, i, w); float lit = 0; save::one(x, p, 0, &lit); } say(VISE_LOG_INFO, "PortalWorks: burst done"); return 0; }, nullptr, 0, nullptr)) CloseHandle(t); return; }
  if (!strncmp(c, "turns", 5)) { tellTurns = 160; return; }
  if (!strncmp(c, "tick", 4)) { crossTick(); limpTick(); gunTick(); return; }
  if (!strncmp(c, "view", 4)) { AcquireSRWLockShared(&rideLock); const pass::Id b = rideBody; const ride::Ride r = view_; ReleaseSRWLockShared(&rideLock); const uint32_t m = mixed.exchange(0), u = understood.exchange(0); AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock);
    say(VISE_LOG_INFO, "PortalWorks: view: mixed %u, understood %u, body %d at %.2f %.2f %.2f, camera %.2f %.2f %.2f, %.2f m from the picture's, turned %.3f, on %d", m, u, (bool)b, r.body.x, r.body.y, r.body.z, r.last.at.x, r.last.at.y, r.last.at.z, len(r.last.at - e.at), len(r.last.ahead - e.ahead), r.on); return; }
  if (!strncmp(c, "gun ", 4)) { const bool on = atoi(c + 4) != 0; if (on && model.faces.empty()) loadGun(); gunOut = on; if (!on) gunTick(); return; } // at once: the script may be on its way out
  if (!strncmp(c, "blinks ", 7)) { blinkFor = atoi(c + 7); return; }
  if (!strncmp(c, "gunload", 7)) { loadGun(); return; } // gun.obj was changed
  if (!strncmp(c, "gunset ", 7)) { Fit f; if (sscanf(c + 7, "%f %f %f %f %f %f %f %f %f %d", &f.x, &f.y, &f.z, &f.tilt, &f.turn, &f.roll, &f.size, &f.light, &f.effects, &f.arm) == 10 && finite({f.x, f.y, f.z}) && finite({f.tilt, f.turn, f.roll}) && f.size >= 0.1f && f.size <= 5 && f.light >= 0 && f.light <= 50 && f.effects >= 0 && f.effects <= 10) { AcquireSRWLockExclusive(&handLock); fit = f; ReleaseSRWLockExclusive(&handLock); } return; }
  if (!strncmp(c, "shot ", 5)) { gun::Shot q; int hit; if (sscanf(c + 5, "%d %d %f %f %f %f %f %f", &q.who, &hit, &q.to.x, &q.to.y, &q.to.z, &q.n.x, &q.n.y, &q.n.z) != 8 || !finite(q.to) || !finite(q.n) || len(q.n) < 0.5f) return; q.who &= 1; q.hit = hit != 0; q.t = seconds(); q.n = unit(q.n);
    AcquireSRWLockExclusive(&handLock); q.from = hand.on ? muzzleAt : V3{}; if (!hand.on) { ReleaseSRWLockExclusive(&handLock); AcquireSRWLockShared(&lock); q.from = eye.at + eye.ahead * 0.8f - eye.up * 0.3f; ReleaseSRWLockShared(&lock); AcquireSRWLockExclusive(&handLock); } shots_[shotAt++ & 3] = q; lastShot = q.t; lastWho = q.who; if (!q.hit) lastFizzle = q.t; ReleaseSRWLockExclusive(&handLock); return; }
  if (!strncmp(c, "points ", 7)) { pass::bothPoints = atoi(c + 7) != 0; return; }
  if (!strncmp(c, "lay ", 4)) { pass::Crossing::turnFirst() = atoi(c + 4) != 0; return; } // 0: put down first and turned after, as up to 0.21.5
  if (!strncmp(c, "halves ", 7)) { const int n = atoi(c + 7); bothHalves = n != 0; halfParts = n >= 10 ? n - 10 : 7; return; } // 0: what is halfway is only seen at one of the two
  if (!strncmp(c, "ride ", 5)) { riding = atoi(c + 5) != 0; return; } // 0: the view jumps, as up to 0.9.1
  if (!strncmp(c, "falls ", 6)) { tellFalls = atoi(c + 6) != 0; return; }
  if (!strncmp(c, "limp ", 5)) { wantLimp = atoi(c + 5); return; }
  if (!strncmp(c, "shoot ", 6)) { float v[6]; char j[200]; const bool two = c[6] == 'o'; const char *q = strchr(c + 6, ' '); if (q && numbers(q, v, 6)) { const int n = snprintf(j, sizeof j, "{\"which\":\"%s\",\"x\":%.4f,\"y\":%.4f,\"z\":%.4f,\"dx\":%.5f,\"dy\":%.5f,\"dz\":%.5f}", two ? "orange" : "blue", v[0], v[1], v[2], v[3], v[4], v[5]); if (host->emit_event) host->emit_event(host->ctx, text("portalworks.shoot"), {j, (size_t)n}, 0); } return; } // for trying: as if fired from there
  if (!strncmp(c, "pass ", 5)) { passing = atoi(c + 5) != 0; return; }
  if (!strncmp(c, "throw ", 6)) { wantSend = atoi(c + 6); return; }
  if (!strncmp(c, "eye", 3)) { tellEye(); return; }
  if (!strncmp(c, "probe", 5)) { probe::ask(); return; }
  if (!strncmp(c, "hold", 4)) { held = atoi(c + 4) != 0; return; } // the script's portals are left alone while I look at my own
  if (!strncmp(c, "window", 6)) { AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock); float away = 5; sscanf(c + 6, "%f", &away); V3 d = unit(V3{e.ahead.x, e.ahead.y, 0}); Wish o; o.on = o.has[0] = o.has[1] = true; o.in.f = frameOn(e.at + d * away, -d, {0, 0, 1}); o.out.f = frameOn(e.at + d * away, d, {0, 0, 1}); o.in.halfW = o.out.halfW = 1.8f; o.in.halfH = o.out.halfH = 1.2f; AcquireSRWLockExclusive(&lock); wish = o; ReleaseSRWLockExclusive(&lock); hidden = 0; return; }
  if (held && fromScript) return;
  if (!strncmp(c, "aim", 3)) { setAim(atoi(c + 3) != 0); return; }
  if (!strncmp(c, "dot", 3)) { dot_ = 0xFF000000u | (uint32_t)strtoul(c + 3, nullptr, 16); return; }
  if (!strncmp(c, "hide", 4)) { hidden = atoi(c + 4) & 3; return; }
  Wish w; float v[22]; auto read = [](const float *f) { Portal q; q.f = frameOn(get(f), get(f + 3), get(f + 6)); q.halfW = f[9]; q.halfH = f[10]; return q; };
  if (!strncmp(c, "mirror", 6) && numbers(c + 6, v, 11)) { w.on = w.entryIsMirror = true; w.out = read(v); }
  else if (!strncmp(c, "pair", 4) && numbers(c + 4, v, 22)) { w.on = w.has[0] = w.has[1] = true; w.in = read(v); w.out = read(v + 11); }
  else if (!strncmp(c, "sides", 5)) { AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock); const V3 d = unit(V3{e.ahead.x, e.ahead.y, 0}), r{d.y, -d.x, 0}; w.on = w.has[0] = w.has[1] = true; // for trying: one on the left and one on the right, turned to me
    w.in.f = frameOn(e.at + d * 2.6f - r * 0.95f, r * 0.5f - d, {0, 0, 1}); w.out.f = frameOn(e.at + d * 2.6f + r * 0.95f, r * -0.7f - d, {0, 0, 1}); w.in.halfW = w.out.halfW = 0.7f; w.in.halfH = w.out.halfH = 1.0f; }
  else if (!strncmp(c, "beyond", 6)) { float away = 5, up = -0.3f; sscanf(c + 6, "%f %f", &away, &up); AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock); const V3 d = unit(V3{e.ahead.x, e.ahead.y, 0}), r{d.y, -d.x, 0}, m = e.at + d * away + V3{0, 0, up}; w.on = w.has[0] = w.has[1] = true; // for trying: side by side, the left one turned to me, the right one away
    w.in.f = frameOn(m - r * 0.62f, r * 0.1f - d, {0, 0, 1}); w.out.f = frameOn(m + r * 0.62f, d + r * 0.1f, {0, 0, 1}); w.in.halfW = w.out.halfW = 0.6f; w.in.halfH = w.out.halfH = 1.1f; }
  else if (!strncmp(c, "through", 7) && numbers(c + 7, v, 11)) { AcquireSRWLockShared(&lock); const View e = eye; ReleaseSRWLockShared(&lock); w.on = w.has[0] = w.has[1] = true; w.out = read(v); w.in.f = frameOn(e.at + e.ahead * 2.f, -e.ahead, {0, 0, 1}); w.in.halfW = w.out.halfW; w.in.halfH = w.out.halfH; } // a look through any exit from where I stand
  else if (!strncmp(c, "blue", 4) && numbers(c + 4, v, 11)) { w.has[0] = true; w.in = read(v); w.out = w.in; }
  else if (!strncmp(c, "orange", 6) && numbers(c + 6, v, 11)) { w.has[1] = true; w.out = read(v); w.in = w.out; }
  else if (strncmp(c, "off", 3)) { say(VISE_LOG_WARN, "PortalWorks: not understood: %.60s", c); return; }
  for (const Portal *q : {&w.in, &w.out}) if ((w.on || w.has[0] || w.has[1]) && (q->halfW < 0.05f || q->halfW > 50 || q->halfH < 0.05f || q->halfH > 50)) return;
  AcquireSRWLockExclusive(&lock); wish = w; ReleaseSRWLockExclusive(&lock);
  static ULONGLONG last; const ULONGLONG t = GetTickCount64();
  if (t - last > 5000) { last = t; const uint32_t n = views.exchange(0), a = asked.exchange(0);
    if (w.on) { say(VISE_LOG_INFO, "PortalWorks: %u portal views set up (%u asked for), %u strips, seen %d, camera at %.1f %.1f %.1f", n, a, strips.exchange(0), (int)seen, lastCam.x, lastCam.y, lastCam.z);
      say(VISE_LOG_INFO, "PortalWorks: eye %.1f %.1f %.1f ahead %.2f %.2f %.2f tan %.3f %.3f, first corners %.3f %.3f / %.3f %.3f, picture %.3f %.3f %.3f %.3f", eye.at.x, eye.at.y, eye.at.z, eye.ahead.x, eye.ahead.y, eye.ahead.z, eye.tanX, eye.tanY, lastShape[0].x, lastShape[0].y, lastShape[1].x, lastShape[1].y, lastK[0], lastK[1], lastK[2], lastK[3]);
      saySearch();
      if (uint8_t *x = picture()) say(VISE_LOG_INFO, "PortalWorks: picture %d is %dx%d, kind %016llX %016llX", pick.load(), *(uint16_t *)(x + 0x38), *(uint16_t *)(x + 0x3A), *(unsigned long long *)(x + 0x30), *(unsigned long long *)(x + 0x40)); } }
}

// Lines in plugins\\PortalWorks\\do.txt are carried out as if the script had sent them, each time the file changes.
static DWORD WINAPI readOrders(void *) {
  char p[MAX_PATH + 20]; folder(p); strcat(p, "\\do.txt"); FILETIME was{}; WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExA(p, GetFileExInfoStandard, &a)) was = a.ftLastWriteTime; fromScript = false;
  while (alive) { Sleep(100); if (!GetFileAttributesExA(p, GetFileExInfoStandard, &a) || !CompareFileTime(&a.ftLastWriteTime, &was)) continue; Sleep(50); FILE *f = fopen(p, "r"); if (!f) continue; was = a.ftLastWriteTime;
    char s[900]; while (alive && fgets(s, sizeof s, f)) { s[strcspn(s, "\r\n")] = 0; if (!strncmp(s, "wait", 4)) { Sleep(atoi(s + 4)); continue; } if (*s) { say(VISE_LOG_INFO, "PortalWorks: order: %.80s", s); onSet(nullptr, {}, {s, strlen(s)}); } } fclose(f); }
  watching = false; return 0;
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1 *) { alive = false; live = false; setAim(false); for (int i = 0; i < 400 && (saving || measuring >= 0 || watching || probe::on == 100); i++) Sleep(10); }
VISE_PLUGIN_ENTRY(const vise_host_api_v1 *h, vise_plugin_info_v1 *info) {
  if (!vise_host_compatible(h)) return VISE_ERR_ABI_MISMATCH;
  host = h;
  info->size = sizeof *info; info->abi_major = 1; info->abi_minor = 10;
  info->name = text("PortalWorks"); info->version = text("0.22.5"); info->author = {"local", 5};
  vise_target_image_info_v1 image{}; image.size = sizeof image;
  if (h->target_image(h->ctx, &image) != VISE_OK) return VISE_ERR_UNAVAILABLE;
  base = probe::base = (uint8_t *)image.base_address; loadQuality();
  struct Hook { uint32_t rva; void *to; void **from; uint8_t first[16]; } hooks[] = {
    {0x50708C0, (void *)onGetRecord, (void **)&getRecord, {0x83,0x3d,0xe9,0x88,0x84,0x01,0x01,0x48,0x8d,0x0d,0xd2,0x7a,0x5e,0x02,0x48,0x8d}},
    {0x5070890, (void *)onIsActive, (void **)&isActive, {0x48,0x83,0xec,0x28,0x83,0x3d,0x15,0x89,0x84,0x01,0x00,0x74,0x0c,0xe8,0x1e,0x00}},
    {0x25E7500, (void *)onMatrix, (void **)&matrix, {0xc5,0xfc,0x10,0x01,0xc5,0xfc,0x10,0x49,0x20,0x8b,0x05,0x01,0x98,0xc2,0x07,0x48}},
    {0x540F340, (void *)onShear, (void **)&shear, {0x80,0xb9,0x14,0x07,0x00,0x00,0x01,0x75,0x17,0xc4,0xe3,0x71,0x21,0xc2,0x10,0xc5}},
    {0x2493170, (void *)onShearBoth, (void **)&shearBoth, {0x80,0xb9,0x14,0x07,0x00,0x00,0x01,0x75,0x2b,0xc5,0xfa,0x10,0x44,0x24,0x28,0xc5}},
    {0x329B720, (void *)onCull, (void **)&cull, {0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0xb8,0x01,0x00,0x00,0xc5,0x78,0x29,0xbc}},
    {0xCDFF20, (void *)onOutdoors, (void **)&outdoors, {0x8a,0x05,0xaa,0x12,0x85,0x06,0x24,0x40,0xc0,0xe8,0x06,0xc3,0xcc,0xcc,0xcc,0xcc}},
    {0x1336F70, (void *)onUpdate, (void **)&update, {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xc8,0x03,0x00,0x00,0xc5}}};
  for (Hook &k : hooks) {
    vise_hook_desc_v1 d{}; d.size = sizeof d; d.target_rva = k.rva; d.detour = k.to; d.original = k.from; d.expected = k.first; d.expected_len = 16;
    vise_handle_t t{}; const vise_status_t s = h->register_hook(h->ctx, &d, &t);
    if (s != VISE_OK) { say(VISE_LOG_ERROR, "PortalWorks: the game's function at %X can't be used (%s), no portals", k.rva, vise_status_name(s)); return VISE_ERR_NOT_SUPPORTED; }
  }
  Hook extra[] = {
    {0xF603F0, (void *)onMix, (void **)&mix, {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x88}},
    {0x51653A0, (void *)onTouch, (void **)&touch, {0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x8a,0x99,0x8b,0x00,0x00,0x00,0x84}},
    {0x20CF560, (void *)onCutOn, (void **)&cutOn, {0x56,0x48,0x83,0xec,0x20,0x8b,0x05,0xc1,0x95,0xd3,0x04,0x65,0x48,0x8b,0x14,0x25}},
    {0x25E6AF0, (void *)onWhole, (void **)&whole, {0xc5,0xfa,0x10,0x05,0xc8,0x4d,0x56,0x08,0xc5,0xf0,0x57,0xc9,0xc5,0xf8,0x2e,0xc1}},
    {0x4ADE10, (void *)onToScene, (void **)&toScene, {0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x50,0x44,0x89,0xcd,0x44,0x89,0xc3}},
    {0x7B4D50, (void *)onFactor, (void **)&factor, {0x48,0x83,0xec,0x28,0xe8,0xa7,0xfc,0x9d,0xff,0x89,0xc1,0x48,0x8d,0x04,0xc9,0x48}},
    {0x1EBC1E0, (void *)onMake, (void **)&makePictures, {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x08}},
    {0x25EED00, (void *)onFinish, (void **)&finish, {0x56,0x48,0x83,0xec,0x30,0x48,0x8d,0x74,0x24,0x2f,0x48,0x89,0xf1,0xe8,0x1e,0x95}},
    {0x1E9FF0, (void *)onDrawList, (void **)&drawList, {0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x20,0x83,0xb9,0x00,0x7d,0x00}},
    {0x52B8C20, (void *)onTargets, (void **)&targets, {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30,0x44,0x8a}},
    {0x5003F30, (void *)onCamera, (void **)&camera, {0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,0x8b,0x05,0xee,0x4b,0xe0,0x01,0x65,0x4c}},
    {0x4FF4760, (void *)onDrawThings, (void **)&drawThings, {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x48}},
    {0xD31110, (void *)onTidy, (void **)&tidy, {0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x48,0x8b,0x05,0x50,0xe0,0x84,0x08}},
    {0xE0A0A0, (void *)onFireGun, (void **)&fireGun, {0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x38,0x02,0x00,0x00,0x4c,0x8d,0x74,0x24}}};
  for (Hook &k : extra) { // portals work without: a frame late at worst
    // On some starts the loader writes the thread's slot number straight into the game's code ("rolling back ALL sections"): then only what comes before that can be compared.
    uint32_t same = 16; for (uint32_t i = 0; i + 1 < 16; i++) if (k.first[i] == 0x8B && (k.first[i + 1] & 0xC7) == 5) { const uint8_t *now_ = base + k.rva; if (i >= 5 && memcmp(now_, k.first, 16) && !memcmp(now_, k.first, i) && (now_[i] == 0x8B || now_[i] == 0x31 || now_[i] == 0x33 || (now_[i] & 0xF8) == 0xB8)) same = i; break; }
    vise_hook_desc_v1 d{}; d.size = sizeof d; d.target_rva = k.rva; d.detour = k.to; d.original = k.from; d.expected = k.first; d.expected_len = same;
    vise_handle_t t{}; const vise_status_t s = h->register_hook(h->ctx, &d, &t); if (s != VISE_OK) { *k.from = base + k.rva; const uint8_t *b_ = base + k.rva; say(VISE_LOG_WARN, "PortalWorks: can't use %X (%s), begins %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X", k.rva, vise_status_name(s), b_[0], b_[1], b_[2], b_[3], b_[4], b_[5], b_[6], b_[7], b_[8], b_[9], b_[10], b_[11], b_[12], b_[13], b_[14], b_[15]); } /* called by us too: then the game's own, never nothing */ else if (same < 16) say(VISE_LOG_INFO, "PortalWorks: %X was changed by the loader, used all the same", k.rva);
  }
  void *to[16]; probe::put(std::make_integer_sequence<int, probe::PASSN>{}, to); int could = 0;
  for (int i = 0; i < probe::PASSN + probe::DRAWN; i++) { const bool p = i < probe::PASSN; const int n = p ? i : i - probe::PASSN; if (n == 0 && !p) probe::put2(std::make_integer_sequence<int, probe::DRAWN>{}, to);
    vise_hook_desc_v1 d{}; d.size = sizeof d; d.target_rva = p ? probe::PASS[n] : probe::DRAW[n]; d.detour = to[n]; d.original = (void **)(p ? &probe::passWas[n] : &probe::drawWas[n]); d.expected = p ? probe::PASS1[n] : probe::DRAW1[n]; d.expected_len = 16;
    vise_handle_t t{}; const vise_status_t s = h->register_hook(h->ctx, &d, &t); if (s != VISE_OK) { could++; say(VISE_LOG_WARN, "PortalWorks: probe can't use %X (%s)", (uint32_t)d.target_rva, vise_status_name(s)); } }
  (void)could;
  vise_handle_t e{}; const vise_status_t s = h->subscribe_event(h->ctx, text("portalworks.set"), onSet, nullptr, &e);
  if (s != VISE_OK) return s;
  drawOne = (void (*)(uint8_t *, uint32_t, uint32_t))(base + 0x29E3220); alive = true; watching = true; if (HANDLE t = CreateThread(nullptr, 0, readOrders, nullptr, 0, nullptr)) CloseHandle(t); else watching = false;
  if (h->emit_event) h->emit_event(h->ctx, text("portalworks.hello"), {"{}", 2}, 0);
  say(VISE_LOG_INFO, "PortalWorks: ready");
  return VISE_OK;
}
