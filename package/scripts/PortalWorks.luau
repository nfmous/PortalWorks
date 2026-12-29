--!nonstrict
-- PortalWorks 0.22.4: two portals on the surfaces you aim at. Needs PortalWorks.asi; the gun is plugins\PortalWorks\gun.obj, set up in the menu under PortalWorks.
-- Shift+P, or the switch in the menu under PortalWorks: portal gun out or away. While it is out: fire (R2) = blue portal, aim (L2) = orange portal,
-- reload (R) = remove both,
-- mouse wheel = size. The dot turns red and a line says why when a portal doesn't fit.
-- For finding faults: Shift+J a test window in front of you on or off, Shift+I another of the game's pictures (0 is the right one), Shift+U darker, Shift+T saves what is in the pictures.
-- People, cars and loose things go through; PortalWorks.asi does that, once a tick.

local HALF_W, HALF_H = 0.6, 1.1 -- metres, at size 1
local SMALL, BIG, STEP = 0.4, 3, 1.1
local REACH = 120
local PICTURES = 13
local ACTIONS = { blue = "INPUT_ATTACK", orange = "INPUT_AIM", clear = "INPUT_RELOAD" }
local BLOCK = { "ATTACK", "ATTACK2", "AIM", "ACCURATE_AIM", "RELOAD", "MELEE_ATTACK", "MELEE_ATTACK_LIGHT", "MELEE_ATTACK_HEAVY",
    "NEXT_WEAPON", "PREV_WEAPON", "SELECT_NEXT_WEAPON", "SELECT_PREV_WEAPON" }

type V = { number } -- x, y, z
type Portal = { at: V, normal: V, up: V }
local portals: { [string]: Portal } = {}
local size, equipped = 1, false
local eye: any = nil
local was: { [string]: boolean } = {}
local red, look_wait, write_in, waited = 0, 0, 0, 0
local hidden, picture, dims, dim = 0, 0, { 255, 160, 90, 45 }, 1
local line, line_for = "", 0
local window, album = false, 0
local menu_for, toggle, pause_off = 0, false, false -- seconds the menu still counts as open; the menu's switch was used; P is kept from the game

local function add(a: V, b: V, k: number): V return { a[1] + b[1] * k, a[2] + b[2] * k, a[3] + b[3] * k } end
local function dot(a: V, b: V): number return a[1] * b[1] + a[2] * b[2] + a[3] * b[3] end
local function cross(a: V, b: V): V return { a[2] * b[3] - a[3] * b[2], a[3] * b[1] - a[1] * b[3], a[1] * b[2] - a[2] * b[1] } end
local function unit(a: V): V? local l = math.sqrt(dot(a, a)) if not (l > 1e-4) then return nil end return { a[1] / l, a[2] / l, a[3] / l } end

local function emit(text: string) vise.events.emit("portalworks.set", text) end
local function tell(text: string)
    vise.log("PortalWorks: " .. text)
    line, line_for = text, 3
end
local function native(name: string, how: string, ...: any): ...any
    local got = table.pack(pcall(vise.native.call, name, how, ...))
    if not got[1] then return nil end
    return table.unpack(got, 2, got.n)
end

-- The gun: where it sits in the hand (cm and degrees), how it looks, and its sounds. Kept between games.
local SOUNDS = "portalworks_sounds/"
local GUN: { { key: string, label: string, low: number, high: number, start: number } } = {
    { key = "x", label = "Right (cm)", low = -30, high = 30, start = 0 },
    { key = "y", label = "Forward (cm)", low = -30, high = 40, start = 0 },
    { key = "z", label = "Up (cm)", low = -30, high = 30, start = 0 },
    { key = "tilt", label = "Tilt up (degrees)", low = -90, high = 90, start = 0 },
    { key = "turn", label = "Turn (degrees)", low = -180, high = 180, start = 0 },
    { key = "roll", label = "Roll (degrees)", low = -180, high = 180, start = 0 },
    { key = "size", label = "Size (%)", low = 30, high = 250, start = 100 },
    { key = "light", label = "Brightness (%)", low = 5, high = 400, start = 100 },
    { key = "effects", label = "Effects (%)", low = 0, high = 300, start = 100 },
    { key = "volume", label = "Sounds (%)", low = 0, high = 200, start = 40 },
}
local gun: { [string]: number } = { arm = 1 }
do
    local ok, kept = pcall(vise.storage.get, "gun2")
    for _, g in GUN do
        local v = if ok and type(kept) == "table" then kept[g.key] else nil
        gun[g.key] = if type(v) == "number" and v == v then math.clamp(v, g.low, g.high) else g.start
    end
    if ok and type(kept) == "table" and kept.arm == 0 then gun.arm = 0 end
end
local gun_save = 0
local function send_gun()
    emit(string.format("gunset %.4f %.4f %.4f %.4f %.4f %.4f %.3f %.3f %.3f %d", gun.x / 100, gun.y / 100, gun.z / 100, math.rad(gun.tilt), math.rad(gun.turn), math.rad(gun.roll),
        gun.size / 100, gun.light / 100, gun.effects / 100, gun.arm))
end
local function play(name: string)
    if gun.volume > 0 then pcall(vise.audio.play_at, SOUNDS .. name .. ".wav", 0, 0, 0, { volume = gun.volume / 100, near = 50, far = 100 }) end
end

-- One ray against the world (not people or cars). Gives the place and the way that surface faces.
local hit, at, normal, entity = buffer.create(16), buffer.create(32), buffer.create(32), buffer.create(16)
local function ray(from: V, to: V): (V?, V?)
    local me = native("PLAYER::PLAYER_PED_ID", "->h") or 0
    local t = native("SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE", "v3,v3,i32,h,i32->i32", from[1], from[2], from[3], to[1], to[2], to[3], 1, me, 7)
    if type(t) ~= "number" or t == 0 then return nil end
    buffer.writeu32(hit, 0, 0)
    local result = native("SHAPETEST::GET_SHAPE_TEST_RESULT", "i32,buf,buf,buf,buf,b->u32", t, hit, at, normal, entity, false)
    if result ~= 2 or buffer.readu8(hit, 0) == 0 then return nil end
    local n = unit({ buffer.readf32(normal, 0), buffer.readf32(normal, 4), buffer.readf32(normal, 8) })
    return { buffer.readf32(at, 0), buffer.readf32(at, 4), buffer.readf32(at, 8) }, n
end

-- Eight points round the rim and the middle must lie on the same flat surface with room in front. Moves the portal a little when it hangs over an edge.
local function fit(place: V, n: V, up: V, scale: number): (V?, string?)
    local right = cross(n, up)
    local w, h = HALF_W * scale, HALF_H * scale
    for _ = 1, 12 do
        local bad, mx, my, why = 0, 0, 0, "the surface isn't flat or big enough here"
        for i = 0, 7 do
            local c, s = math.cos(i * math.pi / 4), math.sin(i * math.pi / 4)
            local p = add(add(place, right, c * w), up, s * h)
            local ok = false
            local q, qn = ray(add(p, n, 0.25), add(p, n, -0.15))
            if q and qn then
                local off = dot(add(q, place, -1), n)
                ok = math.abs(off) < 0.08 and dot(qn, n) > 0.95
            end
            if ok and ray(add(place, n, 0.12), add(p, n, 0.12)) then
                ok, why = false, "something is in the way here"
            end
            if not ok then
                bad += 1
                mx -= c
                my -= s
            end
        end
        if bad == 0 then return place end
        if bad == 8 or math.abs(mx) + math.abs(my) < 0.1 then return nil, why end
        local l = math.sqrt(mx * mx + my * my)
        place = add(add(place, right, mx / l * 0.15 * scale), up, my / l * 0.15 * scale)
    end
    return nil, "there isn't enough room for this size"
end
local function overlap(a: V, an: V, b: Portal, scale: number): boolean
    local d = add(a, b.at, -1)
    return dot(an, b.normal) > 0.9 and math.abs(dot(d, an)) < 0.3 and math.sqrt(dot(d, d)) < 2 * (HALF_W + 0.15) * scale
end

local function send()
    local function one(p: Portal): string
        return string.format("%.4f %.4f %.4f %.6f %.6f %.6f %.6f %.6f %.6f %.4f %.4f", p.at[1], p.at[2], p.at[3], p.normal[1], p.normal[2], p.normal[3], p.up[1], p.up[2], p.up[3], HALF_W * size, HALF_H * size)
    end
    local a, b = portals.blue, portals.orange
    if a and b then emit("pair " .. one(a) .. " " .. one(b))
    elseif a then emit("blue " .. one(a))
    elseif b then emit("orange " .. one(b))
    else emit("off") end
end
-- A window: the way out is its own back, so the view in it has to match what is really behind it.
local function test_window(on: boolean): boolean
    window = false
    if not on then send() return true end
    local e = eye
    local d = e and unit({ e.dx, e.dy, 0 })
    if not d then return false end
    local p = string.format("%.4f %.4f %.4f", e.x + d[1] * 5, e.y + d[2] * 5, e.z)
    emit("hide 0")
    hidden, window = 0, true
    emit(string.format("pair %s %.6f %.6f 0 0 0 1 1.8 1.2 %s %.6f %.6f 0 0 0 1 1.8 1.2", p, -d[1], -d[2], p, d[1], d[2]))
    return true
end
local function refuse(why: string)
    red = 0.6
    emit("dot 2020FF") -- blue, green, red
    tell(why)
end
local function shoot(which: string, aim: any)
    local e = aim or eye
    if not e then refuse("no camera yet") return end
    local from: V, dir: V = { e.x, e.y, e.z }, { e.dx, e.dy, e.dz }
    local q, n = ray(from, add(from, dir, REACH))
    local function fire(opens: boolean, to: V, way: V)
        emit(string.format("shot %d %d %.4f %.4f %.4f %.5f %.5f %.5f", if which == "blue" then 0 else 1, if opens then 1 else 0, to[1], to[2], to[3], way[1], way[2], way[3]))
        play("shot_" .. which)
        if not opens then play("fizzle") end
    end
    if not q or not n then
        fire(false, add(from, dir, 40), { -dir[1], -dir[2], -dir[3] })
        refuse("nothing to put a portal on")
        return
    end
    if dot(n, dir) > 0 then n = { -n[1], -n[2], -n[3] } end
    -- On a wall up is up; on a floor or ceiling it is the way you look.
    local hint: V = if math.abs(n[3]) < 0.7 then { 0, 0, 1 } else { dir[1], dir[2], 0 }
    local up = unit(add(hint, n, -dot(hint, n)))
    if not up then fire(false, q, n) refuse("can't tell which way is up here") return end
    local place, why = fit(q, n, up, size)
    if not place then fire(false, q, n) refuse(why or "doesn't fit") return end
    local other = portals[if which == "blue" then "orange" else "blue"]
    if other and overlap(place, n, other, size) then fire(false, q, n) refuse("too close to the other portal") return end
    fire(true, place, n)
    window = false
    portals[which] = { at = add(place, n, 0.02), normal = n, up = up }
    send()
    vise.log(string.format("PortalWorks: %s portal at %.2f %.2f %.2f facing %.2f %.2f %.2f, size %.2f, %.1f m away", which, place[1], place[2], place[3], n[1], n[2], n[3], size, math.sqrt(dot(add(place, from, -1), add(place, from, -1)))))
end
local function resize(steps: number)
    local want = math.clamp(size * STEP ^ steps, SMALL, BIG)
    if math.abs(want - size) < 1e-3 then return end
    local moved = {}
    for which, p in portals do
        local place = fit(add(p.at, p.normal, -0.02), p.normal, p.up, want)
        if not place then refuse("the " .. which .. " portal has no room to change size") return end
        moved[which] = { at = add(place, p.normal, 0.02), normal = p.normal, up = p.up }
    end
    local a, b = moved.blue, moved.orange
    if a and b and overlap(a.at, a.normal, b, want) then refuse("the portals would touch") return end
    size, portals = want, moved
    send()
    tell(string.format("size %d%%", math.round(size * 100)))
end

-- Not drawn while a wall is between you and all of it.
local function look()
    local e, bits = eye, 0
    if not e then return end
    local from: V = { e.x, e.y, e.z }
    for i, which in { "blue", "orange" } do
        local p = portals[which]
        if p then
            local seen = false
            for _, s in { 0, 0.8, -0.8 } do
                if not ray(from, add(add(p.at, p.normal, 0.1), p.up, s * HALF_H * size)) then seen = true break end
            end
            if not seen then bits += i end
        end
    end
    if bits ~= hidden then
        hidden = bits
        emit("hide " .. bits)
    end
end

local function edge(name: string, down: boolean): boolean
    local new = down and not was[name]
    was[name] = down
    return new
end
local function shifted(key: string): boolean return edge("shift" .. key, vise.input.is_down("SHIFT") and vise.input.is_down(key)) end
local function action(name: string, allow: boolean)
    native(if allow then "PAD::ENABLE_CONTROL_ACTION" else "PAD::DISABLE_CONTROL_ACTION", "i32,u32,b->", 0, vise.joaat(name), allow)
end
local function held(name: string): boolean return native("PAD::IS_CONTROL_PRESSED", "i32,u32->b", 0, vise.joaat(name)) == true end
local function equip(out: boolean)
    equipped = out
    emit(if out then "aim 1" else "aim 0")
    if out then
        send_gun()
    end
    emit(if out then "gun 1" else "gun 0")
    play(if out then "out" else "away")
    emit("dot FFFFFF")
    tell(if out then "portal gun out: fire (R2) = blue, aim (L2) = orange, wheel = size, R = clear" else "portal gun away")
    if not out then for _, name in BLOCK do action("INPUT_" .. name, true) end end
end

vise.events.on("portalworks.eye", function(p: any)
    if type(p) == "table" and type(p.dz) == "number" then eye = p end
end)
vise.events.on("portalworks.shoot", function(p: any)
    if type(p) == "table" and type(p.dz) == "number" then shoot(p.which, p) end
end)
vise.events.on("portalworks.away", function() if equipped then equip(false) end end) -- another weapon was chosen
vise.events.on("portalworks.hello", function() -- the plugin was swapped for a newer one: tell it again
    send_gun()
    if equipped then emit("aim 1") emit("gun 1") end
    emit("dot FFFFFF")
    emit("hide " .. hidden)
    if window then test_window(true) else send() end
end)
vise.on_tick(function(dt: number)
    emit("tick")
    menu_for = math.max(0, menu_for - dt)
    local shift = vise.input.is_down("SHIFT")
    if shift or pause_off then -- P alone pauses the game: not while Shift is held
        pause_off = shift
        action("INPUT_FRONTEND_PAUSE", not shift)
    end
    if shifted("P") or toggle then
        toggle = false
        equip(not equipped)
    end
    if equipped or portals.blue or portals.orange then emit("eye") end
    if shifted("J") then
        test_window(not window)
        tell(if window then "test window on" else "test window off")
    end
    if equipped then
        for _, name in ACTIONS do action(name, true) end -- a blocked action reads as not pressed
        local blue = edge("blue", vise.input.is_down(1) or held(ACTIONS.blue))
        local orange = edge("orange", vise.input.is_down(2) or held(ACTIONS.orange))
        local clear = edge("clear", (vise.input.is_down("R") and not vise.input.is_down("SHIFT")) or held(ACTIONS.clear))
        for _, name in BLOCK do action("INPUT_" .. name, false) end
        if menu_for > 0 then blue, orange, clear = false, false, false end -- clicks in the menu are not shots
        if blue then shoot("blue") elseif orange then shoot("orange") end
        if clear and (portals.blue or portals.orange) then
            play("fizzle")
            portals, window = {}, false
            send()
            tell("both portals removed")
        end
        local e = eye
        if e and type(e.wheel) == "number" and e.wheel ~= 0 then
            local steps = e.wheel
            e.wheel = 0
            resize(steps)
        end
    end
    look_wait += dt
    if look_wait > 0.1 then
        look_wait = 0
        look()
    end
    if red > 0 then
        red -= dt
        if red <= 0 then emit("dot FFFFFF") end
    end
    if shifted("U") then
        dim = dim % #dims + 1
        emit("dim " .. dims[dim])
        tell("brightness " .. dims[dim])
    end
    if shifted("I") then
        picture = (picture + 1) % PICTURES
        emit("picture " .. picture)
        tell("picture " .. picture)
    end
    local save = shifted("T")
    if save then album = 0 end
    if save then
        emit("frame")
        write_in = 1
        vise.log("PortalWorks: saving what is in the pictures")
    end
    if write_in > 0 then
        write_in -= dt
        if write_in <= 0 then emit("write " .. album) end
    end
    line_for = math.max(0, line_for - dt)
    waited += dt
    if waited > 6 then -- lets the plugin write down how many views it made
        waited = 0
        if portals.blue and portals.orange and not window then send() end
    end
end)
-- Quality: how sharp the views are, in percent of the screen; 0 = follow the game's reflection setting.
local quality_wait: number, quality_want: number = 0, 0
vise.ui.on_menu(function() -- runs only while the menu is open
    menu_for = 0.25
    vise.ui.window("PortalWorks gun", function()
        local changed = false
        for _, g in GUN do
            local v = vise.ui.slider_int(g.label, math.round(gun[g.key]), g.low, g.high)
            if v ~= math.round(gun[g.key]) then gun[g.key], changed = v, true end
        end
        local arm = vise.ui.checkbox("Hold it up when standing or walking (off: only when shooting)", gun.arm == 1)
        if arm ~= (gun.arm == 1) then gun.arm, changed = if arm then 1 else 0, true end
        if vise.ui.button("Back to how it was") then
            for _, g in GUN do gun[g.key] = g.start end
            gun.arm, changed = 1, true
        end
        if vise.ui.button("Read gun.obj again") then gun_save = math.max(gun_save, 0.01) gun.reload = 1 end
        if changed then gun_save = 0.4 gun.fresh = 1 end
    end)
    vise.ui.window("PortalWorks", function()
        local shown_out = equipped ~= toggle
        if vise.ui.checkbox("Portal gun out (Shift+P)", shown_out) ~= shown_out then toggle = not toggle end -- done on the next tick
        local e = eye
        if not e or type(e.quality) ~= "number" then
            vise.ui.text("Take the portal gun out once to change the quality.")
            return
        end
        local shown = if quality_wait > 0 then quality_want else e.quality
        local own = vise.ui.checkbox("Follow the game's reflection setting", shown == 0)
        local want = if own then 0 elseif shown == 0 then 75 else shown
        if not own then want = math.round(vise.ui.slider_int("Portal quality (%)", want, 30, 100)) end
        if want ~= shown then quality_want, quality_wait = want, 0.5 end
        local using = if e.using == 0 then "the game's setting" else e.using .. "%"
        vise.ui.text("In use now: " .. using)
        if shown ~= e.using then vise.ui.text("The change starts with the next game start.") end
    end)
end)
vise.on_tick(function(dt: number) -- the gun follows the slider at once, and is written down when it is let go
    if gun.fresh then gun.fresh = nil :: any send_gun() end
    if gun.reload then gun.reload = nil :: any emit("gunload") end
    if gun_save <= 0 then return end
    gun_save -= dt
    if gun_save <= 0 then
        local keep: { [string]: number } = { arm = gun.arm }
        for _, g in GUN do keep[g.key] = gun[g.key] end
        pcall(vise.storage.set, "gun2", keep)
    end
end)
vise.on_tick(function(dt: number) -- waits until the slider is let go
    if quality_wait <= 0 then return end
    quality_wait -= dt
    if quality_wait <= 0 then
        emit("quality " .. quality_want)
        if eye then eye.quality = quality_want end
    end
end)
vise.ui.on_hud(function()
    if line_for > 0 then vise.ui.draw_text(60, 60, "Portal: " .. line, 1, 1, 1, 1) end
    if equipped then vise.ui.draw_text(60, 84, "PORTAL GUN", 0.45, 0.8, 1, 0.9) end
end)
vise.on_unload(function()
    pcall(emit, "off")
    pcall(emit, "aim 0")
    pcall(emit, "gun 0")
    if equipped then for _, name in BLOCK do pcall(action, "INPUT_" .. name, true) end end
    if pause_off then pcall(action, "INPUT_FRONTEND_PAUSE", true) end
end)
vise.log("PortalWorks: script loaded")
