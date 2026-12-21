// The note patterns the bench plays to judge a preset (a note, a chord, an arpeggio, a line, the device's own preview) and the piano's held notes.
// It sends notes to the engine and nothing else: the page's keys are lit through `lights`, and the preset it plays on is asked of `target`.
const REG = { KICK: 36, SNARE: 48, HAT: 60, RIDE: 60, PERC: 48, TOM: 43, BASS: 36, CHORD: 52, LEAD: 60, PAD: 48, ALL: 48 };   // by role (app/Roles.h)

// engine: {send}   audio: {started, start()}
// target: {category(), id()} of the selected preset   lights: {on(n), off(n), clear()} for the piano on the page
export function createPlayer({ engine, audio, target, lights }) {
  // what the controls say: mode "note" | "chord" | "arp" | "line" | "device", reg (octave shift, 0 = by category), vel
  const settings = { mode: "chord", reg: 0, vel: 100 };
  let timers = [], seq = 0;
  const held = new Map();   // piano key -> the note it started

  const send = (m) => engine.send(m);
  const root = () => (REG[target.category() || "ALL"] || 48) + settings.reg;
  const clearTimers = () => { for (const t of timers) clearTimeout(t); timers = []; };
  const at = (ms, fn) => timers.push(setTimeout(fn, ms));
  const noteOn = (n, v) => send({ cmd: "noteOn", note: n, vel: v || settings.vel });
  const noteOff = (n) => send({ cmd: "noteOff", note: n });
  // release every note of the pattern (its note-offs are cancelled with the timers)
  function stopAll(tell = true) { clearTimers(); held.clear(); lights.clear(); if (tell) send({ cmd: "allOff" }); }
  // a play still waiting for the audio must not start
  const cancel = () => { ++seq; };

  function schedule(mode) {
    const R = root(), v = settings.vel;
    const hit = (t, n, len) => { at(t, () => noteOn(n, v)); at(t + len, () => noteOff(n)); };
    if (mode === "note") { hit(0, R, 1300); return; }
    if (mode === "chord") { [0, 3, 7, 10].forEach((i, k) => hit(k * 6, R + i, 1800)); return; }
    if (mode === "arp") { [0, 3, 7, 12, 7, 3, 0, 10].forEach((i, k) => hit(k * 150, R + i, 130)); return; }
    if (mode === "line") { [[0, 0], [1, 0], [2, 7], [3, 5], [4, 3], [5, 0], [6, 10], [7, 7]].forEach(([k, i]) => hit(k * 200, R + i, 170)); return; }
  }
  async function play() {
    const mine = ++seq;
    if (!audio.started) await audio.start();
    if (seq !== mine) return;
    stopAll();
    if (settings.mode === "device") send({ cmd: "preview", id: target.id() }); else schedule(settings.mode);
  }

  function pressNote(n) {
    if (!audio.started) { audio.start().then(() => pressNote(n)); return; }
    if (held.has(n)) return;
    const note = root() + n - 12 + 12;
    held.set(n, note); noteOn(note, settings.vel);
    lights.on(n);
  }
  function releaseNote(n) { const note = held.get(n); if (note === undefined) return; held.delete(n); noteOff(note); lights.off(n); }
  const releaseAll = () => { for (const n of [...held.keys()]) releaseNote(n); };

  return { settings, play, stopAll, cancel, pressNote, releaseNote, releaseAll };
}
