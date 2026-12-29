// PortalWorks.asi: holds the real plugin (plugins\PortalWorks\core.dll) and swaps it for a newer one while the game runs.
// The core runs from a copy, so the file can be replaced. An old copy is never unloaded: a thread may still be inside it.
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>
#include "vise.h"
static const vise_host_api_v1 *real; static vise_host_api_v1 ours; // the same calls, but what the core registers is remembered
static std::vector<vise_handle_t> hooks, events; static SRWLOCK lock = SRWLOCK_INIT;
static char dir[MAX_PATH]; static HANDLE stop, watcher; static HMODULE core; static FILETIME have;
static void say(vise_log_level_t l, const char *f, ...) { char s[300]; va_list a; va_start(a, f); vsnprintf(s, sizeof s, f, a); va_end(a); real->log(real->ctx, l, {s, strlen(s)}); }
static vise_status_t VISE_CALL addHook(void *c, const vise_hook_desc_v1 *d, vise_handle_t *o) { vise_handle_t t{}; const vise_status_t s = real->register_hook(c, d, &t); if (s == VISE_OK) { AcquireSRWLockExclusive(&lock); hooks.push_back(t); ReleaseSRWLockExclusive(&lock); } if (o) *o = t; return s; }
static vise_status_t VISE_CALL addEvent(void *c, vise_str_view_t n, vise_event_fn f, void *u, vise_handle_t *o) { vise_handle_t t{}; const vise_status_t s = real->subscribe_event(c, n, f, u, &t); if (s == VISE_OK) { AcquireSRWLockExclusive(&lock); events.push_back(t); ReleaseSRWLockExclusive(&lock); } if (o) *o = t; return s; }
static bool stamp(const char *p, FILETIME &t) { WIN32_FILE_ATTRIBUTE_DATA a; if (!GetFileAttributesExA(p, GetFileExInfoStandard, &a) || !a.nFileSizeLow) return false; t = a.ftLastWriteTime; return true; }
static vise_status_t start(vise_plugin_info_v1 *info) {
  char from[MAX_PATH + 40], to[MAX_PATH + 60]; snprintf(from, sizeof from, "%s\\core.dll", dir); snprintf(to, sizeof to, "%s\\running-%llu.dll", dir, (unsigned long long)GetTickCount64());
  if (!stamp(from, have) || !CopyFileA(from, to, FALSE)) { say(VISE_LOG_WARN, "PortalWorks: core.dll can't be read (%lu)", GetLastError()); return VISE_ERR_UNAVAILABLE; }
  core = LoadLibraryA(to); auto init = core ? (vise_plugin_entry_fn)GetProcAddress(core, "vise_plugin_init") : nullptr;
  if (!init) { say(VISE_LOG_WARN, "PortalWorks: core.dll doesn't load (%lu)", GetLastError()); return VISE_ERR_UNAVAILABLE; }
  return init(&ours, info);
}
static bool end() {
  auto off = core ? (void(VISE_CALL *)(const vise_host_api_v1 *))GetProcAddress(core, "vise_plugin_shutdown") : nullptr;
  for (int go = 0; go < 400; go++) { // a hook can be busy for a moment
    std::vector<vise_handle_t> left; for (vise_handle_t t : hooks) if (real->unregister_hook(real->ctx, t) != VISE_OK) left.push_back(t);
    hooks = left; if (hooks.empty()) break; Sleep(10); }
  for (vise_handle_t t : events) real->unsubscribe_event(real->ctx, t); events.clear();
  if (off) off(&ours);
  core = nullptr; return hooks.empty();
}
static DWORD WINAPI watch(void *) {
  char p[MAX_PATH + 40]; snprintf(p, sizeof p, "%s\\core.dll", dir); FILETIME last = have;
  while (WaitForSingleObject(stop, 500) == WAIT_TIMEOUT) { FILETIME t; if (!stamp(p, t)) continue;
    const bool still = !CompareFileTime(&t, &last); last = t; if (!still || !CompareFileTime(&t, &have)) continue; // copied to its end: the same twice
    have = t; if (!end()) { say(VISE_LOG_WARN, "PortalWorks: %d hooks can't be taken back, restart the game", (int)hooks.size()); return 0; }
    vise_plugin_info_v1 i{}; const vise_status_t s = start(&i); say(s == VISE_OK ? VISE_LOG_INFO : VISE_LOG_WARN, "PortalWorks: core swapped, %s", vise_status_name(s)); }
  return 0;
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1 *) { if (stop) SetEvent(stop); if (watcher) WaitForSingleObject(watcher, 6000); if (core) if (auto off = (void(VISE_CALL *)(const vise_host_api_v1 *))GetProcAddress(core, "vise_plugin_shutdown")) off(&ours); }
VISE_PLUGIN_ENTRY(const vise_host_api_v1 *h, vise_plugin_info_v1 *info) {
  if (!vise_host_compatible(h)) return VISE_ERR_ABI_MISMATCH;
  real = h; ours = {}; memcpy(&ours, h, h->size < sizeof ours ? h->size : sizeof ours); ours.size = sizeof ours; ours.register_hook = addHook; ours.subscribe_event = addEvent;
  HMODULE me; GetModuleHandleExA(6, (const char *)&watch, &me); GetModuleFileNameA(me, dir, sizeof dir); char *s = strrchr(dir, '\\'); if (!s || s - dir > MAX_PATH - 30) return VISE_ERR_UNAVAILABLE;
  // The host may run the plugin from a shadow folder; the core lives beside the installed file.
  strcpy(s, "\\PortalWorks"); if (GetFileAttributesA(dir) == INVALID_FILE_ATTRIBUTES) { char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, sizeof exe); if (char *e = strrchr(exe, '\\')) *e = 0; snprintf(dir, sizeof dir, "%s\\plugins\\PortalWorks", exe); }
  char old[MAX_PATH + 40]; snprintf(old, sizeof old, "%s\\running-*.dll", dir); WIN32_FIND_DATAA d; HANDLE f = FindFirstFileA(old, &d); if (f != INVALID_HANDLE_VALUE) { do { char p[2 * MAX_PATH]; snprintf(p, sizeof p, "%s\\%s", dir, d.cFileName); DeleteFileA(p); } while (FindNextFileA(f, &d)); FindClose(f); }
  const vise_status_t r = start(info); if (r != VISE_OK) return r;
  stop = CreateEventA(nullptr, TRUE, FALSE, nullptr); watcher = CreateThread(nullptr, 0, watch, nullptr, 0, nullptr);
  return VISE_OK;
}
