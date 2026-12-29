// The picture saver on a real Direct3D texture with a known colour, found through a pretend game texture.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include "../src/save.hpp"
int main(int, char **a) {
  ID3D12Device *d = nullptr; if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d))) { puts("FAIL no device"); return 1; }
  D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT}; D3D12_RESOURCE_DESC r{}; r.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; r.Width = 1728; r.Height = 960; r.DepthOrArraySize = 1; r.MipLevels = 1; r.SampleDesc.Count = 1; r.Format = DXGI_FORMAT_R11G11B10_FLOAT; r.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  ID3D12Resource *t = nullptr; d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, __uuidof(ID3D12Resource), (void **)&t);
  D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1}; ID3D12DescriptorHeap *rtv = nullptr; d->CreateDescriptorHeap(&h, __uuidof(ID3D12DescriptorHeap), (void **)&rtv); d->CreateRenderTargetView(t, nullptr, rtv->GetCPUDescriptorHandleForHeapStart());
  D3D12_COMMAND_QUEUE_DESC qd{}; ID3D12CommandQueue *q; d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q); ID3D12CommandAllocator *al; d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&al); ID3D12GraphicsCommandList *l; d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&l);
  const float red[4] = {4, 0.5f, 0.25f, 1}; const D3D12_RECT half{0, 0, 864, 960}; const float none[4] = {}; auto v = rtv->GetCPUDescriptorHandleForHeapStart(); l->ClearRenderTargetView(v, none, 0, nullptr); l->ClearRenderTargetView(v, red, 1, &half); l->Close(); ID3D12CommandList *all[] = {l}; q->ExecuteCommandLists(1, all); Sleep(300);
  alignas(16) static uint8_t inner[0x100], tex[0x100]; *(void **)(inner + 0x18) = t; *(void **)(tex + 0x30) = inner; *(uint16_t *)(tex + 0x38) = 1728; *(uint16_t *)(tex + 0x3A) = 960;
  const char *why = save::one(tex, a[1]); if (why) { printf("FAIL %s\n", why); return 1; }
  FILE *f = fopen(a[1], "rb"); uint32_t g[4]; fread(g, 16, 1, f); uint32_t p[2]; fseek(f, 16 + 100 * 576 * 4 + 40, 0); fread(p, 4, 1, f); fseek(f, 16 + 100 * 576 * 4 + 500 * 4, 0); fread(p + 1, 4, 1, f); fclose(f);
  { // depth 1 with tag 7, and nearer things with tag 3 on the left half
    D3D12_CLEAR_VALUE cv{DXGI_FORMAT_D32_FLOAT_S8X24_UINT}; cv.DepthStencil = {1, 7}; r.Format = DXGI_FORMAT_R32G8X24_TYPELESS; r.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL; ID3D12Resource *z = nullptr; d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv, __uuidof(ID3D12Resource), (void **)&z);
    D3D12_DESCRIPTOR_HEAP_DESC dh{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1}; ID3D12DescriptorHeap *ds = nullptr; d->CreateDescriptorHeap(&dh, __uuidof(ID3D12DescriptorHeap), (void **)&ds); D3D12_DEPTH_STENCIL_VIEW_DESC vd{DXGI_FORMAT_D32_FLOAT_S8X24_UINT, D3D12_DSV_DIMENSION_TEXTURE2D}; auto c = ds->GetCPUDescriptorHandleForHeapStart(); if (!z) { puts("FAIL no depth texture"); return 1; } d->CreateDepthStencilView(z, &vd, c);
    al->Reset(); l->Reset(al, nullptr); const auto both = D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL; l->ClearDepthStencilView(c, both, 1, 7, 0, nullptr); l->ClearDepthStencilView(c, both, 0.5f, 3, 1, &half);
    D3D12_RESOURCE_BARRIER b{}; b.Transition = {z, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COMMON}; l->ResourceBarrier(1, &b); l->Close(); q->ExecuteCommandLists(1, all); Sleep(300);
    *(void **)(inner + 0x18) = z; float drawn = 0; int fmt = 0; const char *w = save::one(tex, a[1], 0, &drawn, &fmt); if (w || fabsf(drawn - 50) > 1 || fmt != 19) { printf("FAIL depth %s %f %d\n", w ? w : "", drawn, fmt); return 1; }
    w = save::one(tex, a[1], 1); uint8_t s[2] = {}; f = fopen(a[1], "rb"); uint32_t e[4]; fread(e, 16, 1, f); fseek(f, 16 + 100 * 576 + 40, 0); fread(s, 1, 1, f); fseek(f, 16 + 100 * 576 + 500, 0); fread(s + 1, 1, 1, f); fclose(f); if (w || e[3] != 1 || s[0] != 3 || s[1] != 7) { printf("FAIL tags %s %u %u %u\n", w ? w : "", e[3], s[0], s[1]); return 1; } }
  const bool ok = g[0] == 576 && g[1] == 320 && g[2] == 26 && p[0] && !p[1] && d->GetDeviceRemovedReason() == S_OK; printf(ok ? "saver: all checks passed\n" : "FAIL %u %u %u %X %X\n", g[0], g[1], g[2], p[0], p[1]); return !ok;
}
