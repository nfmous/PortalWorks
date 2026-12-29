// Runs the real script with a pretend VISE and a flat wall in front of the eye: node test/script.js
const fs = require("fs"), cp = require("child_process"), path = require("path"), root = path.join(__dirname, ".."), L = process.env.LUAU || "luau";
const stub = `
local G = {}
local sent, played, kept, keys, ticks, menus, on = {}, {}, {}, {}, {}, {}, {}
local moved = {}
local vise = { log = function() end, joaat = function(s) return s end,
  events = { emit = function(n, t) sent[#sent + 1] = t end, on = function(n, f) on[n] = f end }, on_tick = function(f) ticks[#ticks + 1] = f end, on_unload = function(f) on.unload = f end,
  input = { is_down = function(k) return keys[k] == true end }, storage = { get = function(k) return kept[k] end, set = function(k, v) kept[k] = v return true end },
  audio = { play_at = function(p) played[#played + 1] = p return 1 end },
  ui = { on_menu = function(f) menus[1] = f end, on_hud = function(f) on.hud = f end, window = function(t, f) f() end, text = function() end, button = function(l) return moved[l] == true end, checkbox = function(l, v) if moved[l] ~= nil then return moved[l], true end return v, false end, slider_int = function(l, v) if moved[l] then return moved[l], true end return v, false end, draw_text = function() end },
  native = { call = function(name, how, ...) local a = { ... }
    if name:find("START_EXPENSIVE") then G.r = a return 5 end
    if name:find("GET_SHAPE_TEST_RESULT") then local r = G.r local y0, y1 = r[2], r[5] if G.nowall or (y0 - 10) * (y1 - 10) > 0 or y0 == y1 then return 2 end local k = (10 - y0) / (y1 - y0) buffer.writeu32(a[2], 0, 1) for i = 0, 2 do buffer.writef32(a[3], 4 * i, r[1 + i] + (r[4 + i] - r[1 + i]) * k) end buffer.writef32(a[4], 0, 0) buffer.writef32(a[4], 4, -1) buffer.writef32(a[4], 8, 0) return 2 end
    if name:find("IS_CONTROL_PRESSED") then return G.pad == a[2] end
    if name:find("_CONTROL_ACTION") then G.act = G.act or {} G.act[a[2]] = a[3] end
    return nil end } }
`, end = `
local function run(n) for i = 1, n do for _, f in ticks do f(1 / 60) end end end
local function has(p, list) for _, s in list or sent do if s:find(p) then return true end end return false end
local eye = { x = 0, y = 0, z = 2, dx = 0, dy = 1, dz = 0, wheel = 0, quality = 0, using = 0 }
run(2) on["portalworks.eye"](eye) keys.SHIFT, keys.P = true, true run(1) keys.SHIFT, keys.P = false, false
assert(has("^gun 1$") and has("^gunset 0.0000 0.0000") and has("/out.wav$", played), "out") run(1100)
assert(not has("^pair ") and not has("^blue ") and not has("^orange ") and not has("^probe") and not has("^shot "), "no test portals, no shot when it comes out")
G.pad = "INPUT_ATTACK" run(1) G.pad = nil run(2) assert(has("^shot 0 1 ") and has("^blue "), "R2 = blue") sent = {} eye.dx, eye.dy = 0.6, 0.8 G.pad = "INPUT_AIM" run(1) G.pad = nil run(2) assert(has("^shot 1 1 ") and has("^pair "), "L2 = orange") eye.dx, eye.dy = 0, 1
keys.R = true run(1) keys.R = false run(1) sent, played = {}, {}
keys.SHIFT = true run(1) assert(G.act.INPUT_FRONTEND_PAUSE == false, "no pause with shift") keys.SHIFT = false run(1) assert(G.act.INPUT_FRONTEND_PAUSE == true, "pause back")
menus[1]() keys[1] = true run(1) assert(not has("^shot "), "a click in the menu is no shot") menus[1]() run(20) assert(not has("^shot "), "still held when it closes") keys[1] = false run(1)
moved["Portal gun out (Shift+P)"] = false menus[1]() assert(not has("^gun 0$"), "only on the tick") moved = {} menus[1]() run(1) assert(has("^gun 0$"), "menu puts it away") sent = {} moved["Portal gun out (Shift+P)"] = true menus[1]() moved = {} run(1) assert(has("^gun 1$") and not has("^pair "), "menu takes it out") run(30) sent, played = {}, {}
keys.SHIFT, keys.K = true, true run(1) keys.SHIFT, keys.K = false, false run(1) assert(not has("^gun "), "Shift+K does nothing now")
keys[1] = true run(1) keys[1] = false run(2) assert(has("^shot 0 1 0.0000 10.0000 2.0000 0.00000 %-1.00000") and has("^blue ") and has("shot_blue", played) and not has("fizzle", played), "blue")
eye.dx, eye.dy = 0.6, 0.8 keys[2] = true run(1) keys[2] = false run(2) assert(has("^shot 1 1 ") and has("^pair "), "orange") sent, played = {}, {}
keys[2] = true eye.dx, eye.dy = 0, 1 run(1) keys[2] = false run(2) assert(has("^shot 1 0 ") and has("fizzle", played) and not has("^pair 7"), "too close")
G.nowall = true run(2) keys[1] = true run(1) keys[1] = false run(2) assert(has("^shot 0 0 0.0000 40.0000"), "nothing there") G.nowall = false
moved["Size (%)"] = 150 menus[1]() run(60) assert(has("1.500 1.000 1.000 1$") and kept.gun2.size == 150, "slider") moved = { ["Hold it up when standing or walking (off: only when shooting)"] = false, ["Read gun.obj again"] = true } menus[1]() run(60) assert(kept.gun2.arm == 0 and has("^gunload$"), "arm")
moved = { ["Back to how it was"] = true } menus[1]() run(60) assert(kept.gun2.size == 100 and kept.gun2.arm == 1, "back") sent = {} on["portalworks.hello"]() assert(has("^gun 1$") and has("^gunset "), "hello") on.hud()
sent = {} on["portalworks.away"]() assert(has("^gun 0$"), "away") sent = {} on["portalworks.away"]() assert(#sent == 0, "already away") keys.SHIFT, keys.P = true, true run(1) keys.SHIFT, keys.P = false, false run(1) assert(has("^gun 1$"), "again") keys.SHIFT, keys.P = true, true run(1) assert(has("^gun 0$")) on.unload() print("script: all checks passed")
`;
// Every event name in the plugin stands in the script too, and none has its length counted by hand.
const cpp = fs.readFileSync(path.join(root, "src/portal.cpp"), "utf8"), luau = fs.readFileSync(path.join(root, "package/scripts/PortalWorks.luau"), "utf8"), names = [...cpp.matchAll(/text\("(portalworks\.\w+)"\)/g)].map(m => m[1]);
if (names.length < 5 || names.some(n => !luau.includes(`"${n}"`)) || /\{"portalworks\.\w+", \d+\}/.test(cpp)) { console.log("FAIL event names", names); process.exit(1); }
const f = path.join(root, ".build", "script-test.luau"); fs.writeFileSync(f, stub + fs.readFileSync(path.join(root, "package/scripts/PortalWorks.luau"), "utf8").replace("--!nonstrict", "") + end);
const r = cp.spawnSync(L, [f], { encoding: "utf8" }); process.stdout.write(r.stdout + r.stderr); process.exit(/all checks passed/.test(r.stdout) ? 0 : 1);
