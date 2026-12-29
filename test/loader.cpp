// The loader with a pretend host: the core starts, a newer file is swapped in, no hook of the old one stays, and a broken file doesn't crash.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include "../src/vise.h"
static std::map<uint64_t, vise_hook_desc_v1> hooks; static std::map<uint64_t, vise_event_fn> events; static uint64_t ids; static std::atomic<int> refused{0}, busy{2}; static int bad; static uint8_t *img; static SRWLOCK l = SRWLOCK_INIT; static char last[400];
#define CHECK(x) do { bool k_ = (x); printf("%s  %s\n", k_ ? "ok  " : "FAIL", #x); bad += !k_; } while (0)
static void VISE_CALL log_(void *, vise_log_level_t, vise_str_view_t s) { printf("      %.*s\n", (int)s.len, s.data); snprintf(last, sizeof last, "%.*s", (int)s.len, s.data); }
static vise_status_t VISE_CALL hook(void *, const vise_hook_desc_v1 *d, vise_handle_t *o) { static uint8_t dummy; AcquireSRWLockExclusive(&l); for (auto &h : hooks) if (h.second.target_rva == d->target_rva) refused++; o->id = ++ids; hooks[ids] = *d; *d->original = &dummy; ReleaseSRWLockExclusive(&l); return VISE_OK; }
static vise_status_t VISE_CALL unhook(void *, vise_handle_t h) { if (busy > 0) { busy--; return VISE_ERR_UNAVAILABLE; } return hooks.erase(h.id) ? VISE_OK : VISE_ERR_NOT_FOUND; }
static vise_status_t VISE_CALL sub(void *, vise_str_view_t, vise_event_fn f, void *, vise_handle_t *o) { o->id = ++ids; events[ids] = f; return VISE_OK; }
static vise_status_t VISE_CALL unsub(void *, vise_handle_t h) { return events.erase(h.id) ? VISE_OK : VISE_ERR_NOT_FOUND; }
static vise_status_t VISE_CALL emit_(void *, vise_str_view_t, vise_str_view_t, uint32_t) { return VISE_OK; }
static vise_status_t VISE_CALL target(void *, vise_target_image_info_v1 *i) { i->base_address = (uint64_t)img; i->image_size = 0xB000000; return VISE_OK; }
template <class F> static void until(F f) { for (int i = 0; i < 80 && !f(); i++) Sleep(50); Sleep(100); }
int main(int, char **a) { // .asi in its own folder, a second build of the core
  char core[MAX_PATH]; snprintf(core, sizeof core, "%s", a[1]); strcpy(strrchr(core, '\\'), "\\PortalWorks\\core.dll");
  img = (uint8_t *)VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
  vise_host_api_v1 h{}; h.size = sizeof h; h.abi_major = 1; h.abi_minor = 10; h.log = log_; h.emit_event = emit_; h.subscribe_event = sub; h.unsubscribe_event = unsub; h.target_image = target; h.register_hook = hook; h.unregister_hook = unhook;
  HMODULE m = LoadLibraryA(a[1]); auto init = (vise_plugin_entry_fn)GetProcAddress(m, "vise_plugin_init"); vise_plugin_info_v1 info{};
  CHECK(init(&h, &info) == VISE_OK && info.name.len == 11); const size_t n = hooks.size(); CHECK(n > 20 && events.size() == 1); const uint64_t first = hooks.begin()->first; void *was = (void *)events.begin()->second;
  Sleep(1100); CHECK(hooks.begin()->first == first); // nothing changed: nothing swapped
  auto touch = [&] { HANDLE f = CreateFileA(core, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr); FILETIME t; GetSystemTimeAsFileTime(&t); SetFileTime(f, nullptr, nullptr, &t); CloseHandle(f); };
  strcpy(last, ""); touch(); until([] { return strstr(last, "swapped") != nullptr; }); CHECK(hooks.size() == n && !refused && hooks.begin()->first > first && events.size() == 1 && (void *)events.begin()->second != was);
  { FILE *f = fopen(core, "wb"); fputs("not a program", f); strcpy(last, ""); fclose(f); } until([] { return strstr(last, "swapped") != nullptr; }); CHECK(hooks.empty() && events.empty());
  strcpy(last, ""); CopyFileA(a[2], core, FALSE); touch(); until([] { return strstr(last, "swapped") != nullptr; }); CHECK(hooks.size() == n && !refused);
  ((void(VISE_CALL *)(const vise_host_api_v1 *))GetProcAddress(m, "vise_plugin_shutdown"))(&h);
  puts(bad ? "loader: FAILED" : "loader: all checks passed"); return bad;
}
