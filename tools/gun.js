// Makes gun.obj and gun.mtl: an original hand-held portal device (no game assets, no logos). node tools/gun.js [folder]
// Metres. x right, y ahead (the way it shoots), z up; 0 0 0 is in the hand, on the grip. The body sits above the hand like a pistol's slide. Groups named claw* open when it fires, spin* turn.
const fs = require("fs"), path = require("path"), out = process.argv[2] || path.join(__dirname, "../package/plugins/PortalWorks");
const V = [], F = [], add = (x, y, z) => (V.push([x, y, z]), V.length), tri = (g, m, a, b, c) => F.push([g, m, a, b, c]), quad = (g, m, a, b, c, d) => { tri(g, m, a, b, c); tri(g, m, a, c, d); }, flip = (g, m, a, b, c, d) => quad(g, m, d, c, b, a);
const TAU = Math.PI * 2, S = Math.sin, C = Math.cos;
// A profile [y, r] turned round the barrel, from angle a to b (0 = right, a quarter = up), squashed by sx, sz, moved by dz(y).
function turn(g, m, prof, N, { a = 0, b = TAU, sx = 1, sz = 1, dz = () => 0, dx = 0 } = {}) {
  const full = Math.abs(b - a - TAU) < 1e-6, rows = prof.map(([y, r]) => { const row = []; for (let i = 0; i <= N - (full ? 1 : 0); i++) { const t = a + (b - a) * i / N; row.push(add(dx + C(t) * r * sx, y, S(t) * r * sz + dz(y))); } if (full) row.push(row[0]); return row; });
  for (let k = 0; k + 1 < rows.length; k++) for (let i = 0; i < N; i++) flip(g, m, rows[k][i], rows[k][i + 1], rows[k + 1][i + 1], rows[k + 1][i]);
}
// A closed plate with thickness: out along a profile and back a little further in.
const plate = (prof, t) => [...prof, ...prof.slice().reverse().map(([y, r]) => [y, Math.max(0.001, r - t)]), prof[0]];
function shell(g, m, prof, t, N, o) { const p = plate(prof, t); turn(g, m, p, N, o); if (o.b - o.a < TAU - 1e-6) for (const e of [o.a, o.b]) { const n = prof.length, at = ([y, r]) => add((o.dx || 0) + C(e) * r * (o.sx || 1), y, S(e) * r * (o.sz || 1) + (o.dz ? o.dz(y) : 0)); for (let i = 0; i + 1 < n; i++) { const q = [prof[i], prof[i + 1], [prof[i + 1][0], Math.max(0.001, prof[i + 1][1] - t)], [prof[i][0], Math.max(0.001, prof[i][1] - t)]].map(at); e === o.a ? flip(g, m, ...q) : quad(g, m, ...q); } } }
// A round tube along points.
function tube(g, m, pts, r, N = 7) {
  const sub = (a, b) => a.map((v, i) => v - b[i]), unit = a => { const l = Math.hypot(...a) || 1; return a.map(v => v / l); }, cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
  let side = null; const rows = pts.map((p, k) => { const d = unit(sub(pts[Math.min(k + 1, pts.length - 1)], pts[Math.max(k - 1, 0)])); side = unit(cross(d, side ? cross(side, d) : Math.abs(d[2]) < 0.9 ? [0, 0, 1] : [1, 0, 0])); if (k) side = side; const up = cross(side, d), rr = Array.isArray(r) ? r[k] : r, row = []; for (let i = 0; i < N; i++) { const t = TAU * i / N; row.push(add(...p.map((v, q) => v + (side[q] * C(t) + up[q] * S(t)) * rr))); } row.push(row[0]); return row; });
  for (let k = 0; k + 1 < rows.length; k++) for (let i = 0; i < N; i++) quad(g, m, rows[k][i], rows[k + 1][i], rows[k + 1][i + 1], rows[k][i + 1]);
  for (const [k, e] of [[0, 1], [rows.length - 1, 0]]) { const c = add(...pts[k]); for (let i = 0; i < N; i++) e ? tri(g, m, c, rows[k][i], rows[k][i + 1]) : tri(g, m, c, rows[k][i + 1], rows[k][i]); }
}
// A limb with a rectangular section: stations [y, distance from the barrel, half thickness, half width], at angle t round the barrel.
function limb(g, m, st, t) {
  const o = [C(t), S(t)], w = [-S(t), C(t)], rows = st.map(([y, r, h, b]) => [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([i, j]) => add(o[0] * (r + h * i) + w[0] * b * j, y, o[1] * (r + h * i) + w[1] * b * j)));
  for (let k = 0; k + 1 < rows.length; k++) for (let i = 0; i < 4; i++) { const j = (i + 1) % 4; flip(g, m, rows[k][i], rows[k][j], rows[k + 1][j], rows[k + 1][i]); }
  flip(g, m, rows[0][3], rows[0][2], rows[0][1], rows[0][0]); const e = rows[rows.length - 1]; flip(g, m, ...e);
}
const arc = (n, f) => Array.from({ length: n + 1 }, (_, i) => f(i / n));
// Back pod: egg-shaped. Two plates with a dark seam.
const pod = arc(13, s => [-0.215 + 0.30 * s, 0.088 * Math.pow(S(Math.PI * (0.02 + 0.70 * s)), 0.62) * (1 - 0.10 * s)]), lift = y => 0.012 - 0.10 * Math.max(0, -y) * 0.35;
shell("pod", "white", pod, 0.006, 22, { a: 0.06, b: Math.PI - 0.06, sx: 0.92, sz: 1.06, dz: lift });
shell("pod", "white", pod, 0.006, 22, { a: Math.PI + 0.06, b: TAU - 0.06, sx: 0.92, sz: 0.98, dz: lift });
for (const e of [0, Math.PI]) turn("seam", "dark", pod.map(([y, r]) => [y, r * 0.965]), 4, { a: e - 0.09, b: e + 0.09, sx: 0.92, dz: lift });
turn("pod", "grey", arc(3, s => [0.083 + 0.004 * s, 0.055 + 0.018 * (1 - s)]), 28, { sx: 0.95, dz: lift });
// Core: ribbed barrel, a glowing chamber behind bars, the muzzle.
const ribs = [[0.03, 0.058]]; for (let i = 0; i < 4; i++) { const y = 0.075 + i * 0.012; ribs.push([y, 0.057], [y + 0.002, 0.062], [y + 0.007, 0.062], [y + 0.009, 0.057]); } ribs.push([0.128, 0.054], [0.130, 0.044]);
turn("core", "dark", ribs, 26);
turn("chamber", "glow", [[0.128, 0.033], [0.135, 0.037], [0.165, 0.039], [0.195, 0.037], [0.202, 0.033]], 18);
for (let i = 0; i < 6; i++) limb("spinbars", "metal", [[0.127, 0.046, 0.003, 0.005], [0.165, 0.050, 0.003, 0.0045], [0.204, 0.046, 0.003, 0.005]], TAU * i / 6);
turn("core", "metal", [[0.198, 0.040], [0.200, 0.056], [0.206, 0.060], [0.222, 0.060], [0.228, 0.055]], 28);
turn("core", "dark", [[0.226, 0.055], [0.262, 0.050], [0.268, 0.053], [0.280, 0.053], [0.284, 0.047], [0.276, 0.040], [0.236, 0.034]], 28);
turn("eye", "glow", [[0.238, 0.034], [0.244, 0.022], [0.246, 0.0005]], 20);
// Front guard under the barrel, white, with a grey lip.
const guard = arc(9, s => [0.095 + 0.175 * s, 0.064 + 0.026 * S(Math.PI * (0.12 + 0.80 * s))]);
shell("guard", "white", guard, 0.006, 16, { a: Math.PI * 1.10, b: Math.PI * 1.90, sx: 0.96, sz: 1.04 });
limb("guard", "grey", [[0.13, 0.060, 0.012, 0.010], [0.20, 0.060, 0.012, 0.010]], Math.PI * 1.5);
// Three claws: one up, two down to the sides. Base joint, arm out, forearm in, a tip.
[Math.PI / 2, Math.PI * 7 / 6, Math.PI * 11 / 6].forEach((t, i) => { const g = "claw" + (i + 1), at = (y, r) => [C(t) * r, y, S(t) * r];
  limb("joints", "metal", [[0.206, 0.064, 0.007, 0.012], [0.226, 0.066, 0.007, 0.012]], t);
  limb(g, "dark", [[0.212, 0.072, 0.005, 0.008], [0.240, 0.094, 0.005, 0.0075], [0.278, 0.116, 0.0045, 0.0065], [0.292, 0.119, 0.0055, 0.0075]], t);
  limb(g, "metal", [[0.284, 0.118, 0.007, 0.0045], [0.292, 0.119, 0.007, 0.0095], [0.300, 0.117, 0.007, 0.0045]], t);
  limb(g, "dark", [[0.294, 0.118, 0.0045, 0.0065], [0.330, 0.098, 0.004, 0.0055], [0.362, 0.070, 0.003, 0.004], [0.374, 0.056, 0.0012, 0.002]], t);
  tube(g, "glow", [at(0.300, 0.110), at(0.318, 0.100), at(0.336, 0.088)], 0.0022, 5); });
// Two cables from the pod to the joints, and a round light on top.
for (const s of [-1, 1]) tube("cable", "rubber", arc(10, u => [s * (0.052 + 0.045 * S(Math.PI * u)), 0.045 + 0.165 * u, 0.050 * (1 - u) - 0.030 * u + 0.012 * S(Math.PI * u)]), 0.0042, 6);
tube("cable", "rubber", arc(9, u => [0, 0.040 + 0.170 * u, 0.078 - 0.012 * u + 0.030 * S(Math.PI * u)]), 0.0038, 6);
turn("lamp", "metal", [[-0.012, 0.078], [-0.008, 0.0855], [0.028, 0.0845], [0.032, 0.076]], 5, { a: Math.PI / 2 - 0.13, b: Math.PI / 2 + 0.13, sz: 1.06, sx: 0.92, dz: lift });
turn("lamp", "glow", [[-0.004, 0.0850], [-0.001, 0.0872], [0.021, 0.0866], [0.024, 0.0842]], 4, { a: Math.PI / 2 - 0.08, b: Math.PI / 2 + 0.08, sz: 1.06, sx: 0.92, dz: lift });
// Everything so far is the body: a bit smaller, up above the hand, its middle over the grip.
const UP = 0.112, SIZE = 0.80, FWD = 0.045; for (const v of V) { v[0] *= SIZE; v[1] = v[1] * SIZE + FWD; v[2] = v[2] * SIZE + UP; }
// The grip: an upright rounded handle leaning back like a pistol's, with finger grooves, a foot, a neck into the body, a trigger and its guard.
function post(g, m, st, N) { // stations [z, y, half length, half width]
  const rows = st.map(([z, y, l, w]) => { const row = []; for (let i = 0; i < N; i++) { const t = TAU * i / N, c = C(t), s = S(t), k = 1 / Math.pow(Math.pow(Math.abs(c), 2.8) + Math.pow(Math.abs(s), 2.8), 1 / 2.8); row.push(add(c * k * w, y + s * k * l, z)); } row.push(row[0]); return row; });
  for (let k = 0; k + 1 < rows.length; k++) for (let i = 0; i < N; i++) quad(g, m, rows[k][i], rows[k][i + 1], rows[k + 1][i + 1], rows[k + 1][i]);
  for (const [k, e] of [[0, 1], [rows.length - 1, 0]]) { const c = add(0, st[k][1], st[k][0]); for (let i = 0; i < N; i++) e ? tri(g, m, c, rows[k][i + 1], rows[k][i]) : tri(g, m, c, rows[k][i], rows[k][i + 1]); } }
const lean = z => 0.30 * z - 0.004;
post("grip", "rubber", arc(16, s => { const z = -0.074 + 0.106 * s; return [z, lean(z) - 0.0016 * Math.max(0, S(s * TAU * 3)), 0.0225 + 0.0016 * Math.max(0, S(s * TAU * 3)) + 0.003 * s, 0.0145 + 0.0015 * S(Math.PI * s)]; }), 18);
post("grip", "metal", [[-0.084, lean(-0.084), 0.022, 0.0135], [-0.082, lean(-0.082), 0.025, 0.0165], [-0.074, lean(-0.074), 0.0255, 0.017], [-0.071, lean(-0.071), 0.022, 0.0145]], 18);
post("grip", "grey", [[0.028, 0.006, 0.028, 0.0165], [0.036, 0.012, 0.048, 0.019], [0.050, 0.020, 0.075, 0.023], [0.066, 0.024, 0.080, 0.024]], 18);
tube("trigger", "metal", [[0, 0.076, 0.040], [0, 0.078, 0.020], [0, 0.070, 0.004], [0, 0.052, -0.004], [0, 0.034, -0.003], [0, 0.024, 0.002]], 0.0032, 7);
tube("trigger", "dark", [[0, 0.046, 0.040], [0, 0.049, 0.026], [0, 0.047, 0.014], [0, 0.052, 0.006]], [0.0042, 0.004, 0.0036, 0.0022], 7);
const mtl = { white: ["0.80 0.80 0.78", "0.35", 45], grey: ["0.28 0.29 0.30", "0.3", 30], dark: ["0.035 0.037 0.042", "0.45", 50], metal: ["0.22 0.23 0.25", "0.9", 70], rubber: ["0.02 0.02 0.02", "0.12", 12], glow: ["0.02 0.02 0.02", "0.2", 20, "1 1 1"] };
fs.mkdirSync(out, { recursive: true });
fs.writeFileSync(path.join(out, "gun.mtl"), Object.entries(mtl).map(([n, [kd, ks, ns, ke]]) => `newmtl ${n}\nKd ${kd}\nKs ${ks} ${ks} ${ks}\nNs ${ns}\n${ke ? `Ke ${ke}\n` : ""}`).join("\n"));
let text = "# PortalWorks's own portal device, made by tools/gun.js\nmtllib gun.mtl\n" + V.map(v => "v " + v.map(x => x.toFixed(5)).join(" ")).join("\n") + "\n", g0, m0;
F.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : a[1] < b[1] ? -1 : a[1] > b[1] ? 1 : 0);
for (const [g, m, a, b, c] of F) { if (g !== g0) text += `g ${g0 = g}\n`; if (m !== m0) text += `usemtl ${m0 = m}\n`; text += `f ${a} ${b} ${c}\n`; }
fs.writeFileSync(path.join(out, "gun.obj"), text); console.log(`${V.length} points, ${F.length} triangles`);
