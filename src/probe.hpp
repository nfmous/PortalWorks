// What the mirror pass really sends to the card, for a few frames: its command bytes, its draws and the state each was made with.
// The game skips a draw without a word when it has no pipeline for it ([context + 32148h] is 0).
#pragma once
#include <atomic>
#include <cstdio>
#include <utility>
#include <vector>
namespace probe {
typedef uint64_t U; typedef U (*Any)(U, U, U, U, U, U, U, U);
struct Pass { int what; uint32_t thread; uint8_t *ctx, *from, *to; std::vector<uint8_t> bytes; };
struct Draw { int pass, what; uint32_t thread; U a[8]; void *pipe, *effect; float view[6]; int32_t cut[4]; uint32_t stencil, moved; uint16_t raster, depth; uint8_t blend, formats[9]; };
static const uint32_t PASS[] = {0x329C030, 0x25EB040, 0x25E85F0, 0x25EB500, 0x25ED190, 0x25EEA00, 0x25EA640, 0x25EDB90};
static const char *const PASSES[] = {"solid objects", "mask", "depth copy", "25EB500", "lights", "25EEA00", "sky and fog", "finish"};
static const uint32_t DRAW[] = {0x00BFA70, 0x0274750, 0x248C2A0, 0x248CE00, 0x248D000, 0x248D1B0, 0x4E33E10, 0x555E640, 0x0139BB0}; // the last: a list of objects
static const uint8_t PASS1[][16] = {{0x56,0x48,0x83,0xec,0x30,0x48,0x89,0xce,0x48,0x8d,0x4c,0x24,0x2f,0xe8,0xee,0xc1},{0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x50,0x8b,0x05,0xdc,0xda,0x81,0x04},{0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x40,0x8b,0x05,0x2c,0x05,0x82,0x04},{0x56,0x57,0x53,0x48,0x83,0xec,0x60,0x8b,0x05,0x1f,0xd6,0x81,0x04,0x65,0x48,0x8b},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x58},{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x58,0x48,0x8d,0x4c,0x24,0x4f,0xe8,0x1d},{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x50,0x8b,0x05},{0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0xe8,0xdd}};
static const uint8_t DRAW1[][16] = {{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x40,0x48},{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x38,0x48,0x8b,0xb9},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x40,0x48},{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0xc4,0xe2,0x79,0x59,0x41,0x20,0x89},{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x88}};
static const int PASSN = 8, DRAWN = 9;
static Any passWas[PASSN], drawWas[DRAWN]; static std::atomic<int> on{0}; // 1 asked, 2.. frames being written, 100 done
static SRWLOCK lock = SRWLOCK_INIT; static std::vector<Pass> passes; static std::vector<Draw> draws; static std::atomic<uint32_t> total[PASSN][DRAWN], empty[PASSN][DRAWN];
static thread_local int in = -1;
static uint8_t *base; static uint8_t *context() { uint8_t **t = (uint8_t **)__readgsqword(0x58); uint8_t *a = t ? t[*(uint32_t *)(base + 0x6E08B2C)] : nullptr; return a ? *(uint8_t **)(a + 0x12A8) : nullptr; } // the loader moves the slot from 0
static uint8_t *place(uint8_t *ctx) { uint8_t *l = ctx ? *(uint8_t **)(ctx + 0x127C8) : nullptr; return l ? *(uint8_t **)(l + 0x18) : nullptr; }
template <int N> static U pass(U a, U b, U c, U d, U e, U f, U g, U h) {
  if (on < 2 || on > 90 || in >= 0) return passWas[N](a, b, c, d, e, f, g, h);
  in = N; Pass p{}; p.what = N; p.thread = GetCurrentThreadId(); p.ctx = context(); p.from = place(p.ctx);
  const U r = passWas[N](a, b, c, d, e, f, g, h); in = -1; p.to = place(p.ctx);
  if (p.from && p.to > p.from && p.to - p.from < (4 << 20)) { p.bytes.resize(p.to - p.from); SIZE_T n = 0; ReadProcessMemory(GetCurrentProcess(), p.from, p.bytes.data(), p.bytes.size(), &n); p.bytes.resize(n); }
  AcquireSRWLockExclusive(&lock); if (passes.size() < 80) passes.push_back(std::move(p)); ReleaseSRWLockExclusive(&lock); return r;
}
template <int N> static U draw(U a, U b, U c, U d, U e, U f, U g, U h) {
  if (in < 0 || !context()) return drawWas[N](a, b, c, d, e, f, g, h);
  uint8_t *x = N == DRAWN - 1 ? context() : (uint8_t *)a, *was = place(x); const U r = drawWas[N](a, b, c, d, e, f, g, h);
  Draw k{}; k.pass = in; k.what = N; k.thread = GetCurrentThreadId(); const U v[8] = {a, b, c, d, e, f, g, h}; memcpy(k.a, v, 64); if (N == DRAWN - 1) k.a[7] = *(uint32_t *)(a + 0x24);
  k.pipe = *(void **)(x + 0x32148); k.effect = *(void **)(x + 0x12330); memcpy(k.view, x + 0x12338, 24); memcpy(k.cut, x + 0x12350, 16); k.stencil = *(uint32_t *)(x + 0x12368); k.raster = *(uint16_t *)(x + 0x1236E); k.depth = *(uint16_t *)(x + 0x12378); k.blend = x[0x1236C]; memcpy(k.formats, x + 0x12410, 9); k.moved = (uint32_t)(place(x) - was);
  total[in][N]++; if (N < DRAWN - 1 ? !k.pipe : !k.moved) empty[in][N]++;
  AcquireSRWLockExclusive(&lock); if (draws.size() < 6000) draws.push_back(k); ReleaseSRWLockExclusive(&lock); return r;
}
static void ask() { AcquireSRWLockExclusive(&lock); passes.clear(); draws.clear(); ReleaseSRWLockExclusive(&lock); for (auto &a : total) for (auto &b : a) b = 0; for (auto &a : empty) for (auto &b : a) b = 0; on = 1; }
static bool frame() { const int n = on; if (n >= 1 && n < 5) on = n + 1; else if (n == 5) { on = 100; return true; } return false; } // true: written, save it
static void save(const char *dir) {
  Sleep(200); char path[MAX_PATH + 40]; snprintf(path, sizeof path, "%s\\probe.txt", dir); FILE *f = fopen(path, "w"); if (!f) { on = 0; return; }
  AcquireSRWLockExclusive(&lock);
  for (int i = 0; i < PASSN; i++) for (int k = 0; k < DRAWN; k++) if (total[i][k]) fprintf(f, "%-14s %07X: %u calls, %u %s\n", PASSES[i], DRAW[k], total[i][k].load(), empty[i][k].load(), k < DRAWN - 1 ? "without a pipeline" : "wrote nothing");
  int n = 0; for (Pass &p : passes) { fprintf(f, "pass %d %s t%u ctx %p commands %p..%p %zu bytes\n", n, PASSES[p.what], p.thread, p.ctx, p.from, p.to, p.bytes.size());
    snprintf(path, sizeof path, "%s\\probe-%02d.bin", dir, n++); if (FILE *b = fopen(path, "wb")) { fwrite(p.bytes.data(), 1, p.bytes.size(), b); fclose(b); } }
  for (Draw &d : draws) { fprintf(f, "%s t%u %07X args", PASSES[d.pass], d.thread, DRAW[d.what]); for (U a : d.a) fprintf(f, " %llX", (unsigned long long)a);
    fprintf(f, " pipe %p effect %p view %.1f %.1f %.1f %.1f %.2f %.2f cut %d %d %d %d stencil %u raster %u depth %u blend %u formats", d.pipe, d.effect, d.view[0], d.view[1], d.view[2], d.view[3], d.view[4], d.view[5], d.cut[0], d.cut[1], d.cut[2], d.cut[3], d.stencil, d.raster, d.depth, d.blend); for (uint8_t b : d.formats) fprintf(f, " %u", b); fprintf(f, " wrote %u\n", d.moved); }
  ReleaseSRWLockExclusive(&lock); fclose(f); on = 0;
}
template <int... I> static void put(std::integer_sequence<int, I...>, void **p) { void *a[] = {(void *)&pass<I>...}; memcpy(p, a, sizeof a); }
template <int... I> static void put2(std::integer_sequence<int, I...>, void **p) { void *a[] = {(void *)&draw<I>...}; memcpy(p, a, sizeof a); }
}
