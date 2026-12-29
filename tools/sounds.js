// The device's own sounds, worked out from scratch: node tools/sounds.js [folder]
const fs = require("fs"), path = require("path"), out = process.argv[2] || path.join(__dirname, "../package/scripts/portalworks_sounds"), R = 44100, T = Math.PI * 2; fs.mkdirSync(out, { recursive: true });
let seed = 7; const noise = () => (seed = (seed * 1103515245 + 12345) & 0x7fffffff, seed / 0x3fffffff - 1);
function make(name, secs, f) { const n = Math.floor(secs * R), x = new Float64Array(n); f(x, n); let m = 0; for (const v of x) m = Math.max(m, Math.abs(v)); const b = Buffer.alloc(44 + 2 * n); b.write("RIFF", 0); b.writeUInt32LE(36 + 2 * n, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22); b.writeUInt32LE(R, 24); b.writeUInt32LE(2 * R, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(2 * n, 40);
  for (let i = 0; i < n; i++) { const edge = Math.min(1, i / 60, (n - 1 - i) / 600); b.writeInt16LE(Math.round(x[i] / m * 0.5 * 32767 * edge), 44 + 2 * i); } fs.writeFileSync(path.join(out, name + ".wav"), b); console.log(name, secs); }
// Soft on purpose: round tones, every one swells in and dies away slowly, a gentle low pass over all of it, no buzz, no bare noise.
const swell = (t, up, down) => (t < up ? 0.5 - 0.5 * Math.cos(Math.PI * t / up) : Math.exp(-(t - up) / down));
const tone = (x, a, b, over, amp) => { let p = 0; for (let i = 0; i < x.length; i++) { const t = i / R, k = Math.min(1, t / over), f = a * Math.pow(b / a, k * k * (3 - 2 * k)); p += T * f / R; x[i] += amp(t) * (Math.sin(p) + 0.12 * Math.sin(2 * p)); } };
const breath = (x, f, amp) => { let a = 0, b = 0, c = 0; const k = 1 - Math.exp(-T * f / R); for (let i = 0; i < x.length; i++) { a += k * (noise() - a); b += k * (a - b); c += k * (b - c); x[i] += amp(i / R) * c * 6; } };
const soften = (x, f) => { const k = 1 - Math.exp(-T * f / R), n = x.length; for (let q = 0; q < 2; q++) { let l = 0; for (let i = 0; i < n; i++) x[i] = l += k * (x[i] - l); } for (let i = 0; i < n; i++) x[i] *= Math.min(1, (n - i) / (0.12 * R)); };
const shot = (name, up) => make(name, 0.8, x => { tone(x, 300 * up, 110 * up, 0.22, t => 0.8 * swell(t, 0.018, 0.11)); tone(x, 165 * up, 247 * up, 0.35, t => 0.28 * swell(t, 0.12, 0.17)); breath(x, 650, t => 0.35 * swell(t, 0.03, 0.09)); soften(x, 1400); });
shot("shot_blue", 1.12); shot("shot_orange", 0.94);
make("fizzle", 0.5, x => { tone(x, 196, 147, 0.2, t => 0.6 * swell(t, 0.02, 0.08)); tone(x, 147, 110, 0.2, t => t < 0.13 ? 0 : 0.5 * swell(t - 0.13, 0.03, 0.1)); soften(x, 900); });
make("out", 0.8, x => { tone(x, 147, 220, 0.3, t => 0.6 * swell(t, 0.09, 0.18)); tone(x, 220, 330, 0.35, t => 0.22 * swell(t, 0.16, 0.17)); soften(x, 1200); });
make("away", 0.6, x => { tone(x, 220, 131, 0.3, t => 0.6 * swell(t, 0.05, 0.14)); soften(x, 900); });
