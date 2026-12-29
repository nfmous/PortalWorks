// Saves what is really in the game's pictures, for finding faults: every third pixel, raw, one file each. tools/view.js turns them into PNGs.
// Finds the Direct3D object behind a game texture, copies it on a queue of its own and never touches the game's own commands.
#pragma once
#include <d3d12.h>
#include <psapi.h>
#include <vector>
namespace save {
static const int STEP = 3;
struct Want { uint8_t *texture; uint32_t from; };
inline bool readable(const void *p, size_t n) {
  MEMORY_BASIC_INFORMATION m; if ((uintptr_t)p < 0x10000 || ((uintptr_t)p & 7) || !VirtualQuery(p, &m, sizeof m)) return false;
  return m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (uintptr_t)p + n <= (uintptr_t)m.BaseAddress + m.RegionSize;
}
// Only objects of Direct3D itself (or the frame generation layer in front of it) are ever called.
inline bool isD3D(void *o) {
  if (!readable(o, 8)) return false; void *table = *(void **)o; if (!readable(table, 24)) return false;
  HMODULE m; if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const char *)table, &m)) return false;
  char n[MAX_PATH]; if (!GetModuleBaseNameA(GetCurrentProcess(), m, n, sizeof n)) return false; _strlwr(n);
  return strstr(n, "d3d12") || strstr(n, "sl.interposer");
}
inline ID3D12Resource *asResource(void *o, int w, int h) {
  if (!isD3D(o)) return nullptr; ID3D12Resource *r = nullptr;
  __try { if (FAILED(((IUnknown *)o)->QueryInterface(__uuidof(ID3D12Resource), (void **)&r)) || !r) return nullptr;
    const D3D12_RESOURCE_DESC d = r->GetDesc(); if ((int)d.Width == w && (int)d.Height == h && d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.SampleDesc.Count == 1) return r; r->Release();
  } __except (EXCEPTION_EXECUTE_HANDLER) {} return nullptr;
}
inline ID3D12Resource *find(uint8_t *t, int w, int h) {
  if (!readable(t, 0x80)) return nullptr;
  // The loader's own stand-in for the console's object: +20h of the texture, its record at +B0h, the real one at +20h of that.
  if (uint8_t *own = *(uint8_t **)(t + 0x20); readable(own, 0xC0)) if (uint8_t *rec = *(uint8_t **)(own + 0xB0); readable(rec, 0x40)) if (ID3D12Resource *r = asResource(*(void **)(rec + 0x20), w, h)) return r;
  for (int i = 1; i < 16; i++) if (ID3D12Resource *r = asResource(((void **)t)[i], w, h)) return r;
  for (int i = 1; i < 16; i++) { void **p = ((void ***)t)[i]; if (!readable(p, 0x100)) continue; for (int k = 0; k < 32; k++) if (ID3D12Resource *r = asResource(p[k], w, h)) return r; }
  return nullptr;
}
inline int bytesOf(DXGI_FORMAT f) { switch ((int)f) { case 1: case 2: case 3: case 4: return 16; case 9: case 10: case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18: return 8; case 53: case 54: case 55: case 56: case 57: case 58: case 59: case 48: case 49: case 50: case 51: case 52: return 2; case 60: case 61: case 62: case 63: case 64: return 1; default: return ((int)f >= 23 && (int)f <= 47) || (int)f == 67 || ((int)f >= 87 && (int)f <= 93) ? 4 : 0; } }
// Saves one; gives nullptr when it went well, else what went wrong.
// plane 1: the tags (stencil) of a depth picture. drawn: percent of the pixels that hold something, neither all zero nor depth 1.
inline const char *one(uint8_t *t, const char *path, int plane = 0, float *drawn = nullptr, int *format = nullptr) {
  const int w = *(uint16_t *)(t + 0x38), h = *(uint16_t *)(t + 0x3A); ID3D12Resource *r = find(t, w, h); if (!r) return "no Direct3D object found";
  const char *why = nullptr; ID3D12Device *dev = nullptr; ID3D12CommandQueue *q = nullptr; ID3D12CommandAllocator *a = nullptr; ID3D12GraphicsCommandList *l = nullptr; ID3D12Resource *b = nullptr; ID3D12Fence *f = nullptr;
  D3D12_RESOURCE_DESC d = r->GetDesc(); if (format) *format = d.Format; if (plane && d.Format != 19 && d.Format != 20 && d.Format != 44 && d.Format != 45) { r->Release(); return "are missing: this depth picture has no room for them"; }
  const UINT sub = plane ? d.MipLevels * d.DepthOrArraySize : 0; D3D12_PLACED_SUBRESOURCE_FOOTPRINT foot{}; UINT64 total = 0; bool left = false;
  if (FAILED(r->GetDevice(__uuidof(ID3D12Device), (void **)&dev))) why = "no device"; else {
    dev->GetCopyableFootprints(&d, sub, 1, 0, &foot, nullptr, nullptr, &total); const int px = bytesOf(foot.Footprint.Format);
    D3D12_COMMAND_QUEUE_DESC qd{}; D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK}; D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (!px || !total || total > (128u << 20)) why = "a format I don't know";
    else if (FAILED(dev->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q)) || FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&a)) || FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&l)) ||
             FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&b)) || FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&f))) why = "Direct3D refused";
    else {
      D3D12_TEXTURE_COPY_LOCATION to{b, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, from{r, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; to.PlacedFootprint = foot; from.SubresourceIndex = sub;
      l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      if (FAILED(l->Close())) why = "the copy was refused"; else {
        ID3D12CommandList *all[] = {l}; q->ExecuteCommandLists(1, all); q->Signal(f, 1);
        for (int i = 0; i < 300 && f->GetCompletedValue() < 1; i++) Sleep(10);
        uint8_t *m = nullptr; const UINT64 got = f->GetCompletedValue();
        if (got != 1) { why = got ? "the graphics device is gone" : "the copy never finished"; left = !got; }
        else if (FAILED(b->Map(0, nullptr, (void **)&m)) || !m) why = "can't read the copy";
        else {
          const uint32_t W = foot.Footprint.Width / STEP, H = foot.Footprint.Height / STEP; std::vector<uint8_t> out((size_t)W * H * px);
          for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W; x++) memcpy(&out[((size_t)y * W + x) * px], m + (size_t)y * STEP * foot.Footprint.RowPitch + (size_t)x * STEP * px, px);
          b->Unmap(0, nullptr);
          if (drawn) { size_t n = 0; for (size_t i = 0; i < out.size(); i += px) { uint32_t v = 0; bool any = false; for (int k = 0; k < px; k++) any |= out[i + k] != 0; if (px == 4) memcpy(&v, &out[i], 4); n += any && v != 0x3F800000; } *drawn = 100.f * n / max((size_t)1, out.size() / px); }
          FILE *o = path ? fopen(path, "wb") : nullptr;
          if (!path) {} else if (!o) why = "can't write the file"; else { const uint32_t head[4] = {W, H, (uint32_t)foot.Footprint.Format, (uint32_t)px}; fwrite(head, 16, 1, o); fwrite(out.data(), 1, out.size(), o); fclose(o); }
        }
      }
    }
  }
  if (!left) { if (f) f->Release(); if (b) b->Release(); if (l) l->Release(); if (a) a->Release(); if (q) q->Release(); } // still in use: better left alone
  if (dev) dev->Release(); r->Release(); return why;
}
}
