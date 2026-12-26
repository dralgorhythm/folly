// A lesson to play along with, on the panel itself: a strip of the guide's paper has the step's words, and what to press or turn is lit until it has been.
// The steps are a film's script played once (web/film/play-it.film, written to lesson-play-it.json by web/tools/film.py --lessons), so the film, the manual
// and this can't tell it differently. It watches what the panel sends and what the firmware says; it presses nothing itself.
import { $, $$, esc } from "./app-dom.js";

const SEEN = "folly-lesson-play-it";
const PLAY = 1;                 // (app::Key)
const HELD_BARS = 0.5;          // a key to be held for a bar has been held by now
const FAR_ENOUGH = 0.6;         // of the way the film turns a knob: by here it is heard
const LAST = 'That was the first minute. Keep playing, or <a href="index.html#make-a-beat">make a first beat</a>.';

const seen = () => { try { return !!localStorage.getItem(SEEN); } catch { return false; } };   // (a browser that keeps nothing shows it each time)
const see = () => { try { localStorage.setItem(SEEN, "1"); } catch {} };
const keyEl = (k) => Object.values(plateKeys).find((key) => key.k === k).el;
const partOf = (goal) => ("knob" in goal ? $$("#plate .enc")[goal.knob] : "lane" in goal ? plateKeys["LAYER " + goal.lane].el : keyEl(goal.key));

// {key 13} is the key's cap and its name, {lane 2} the lane's number. BACK and ON are their arrows alone: the manual's names for them are not on a cap
function told(words) {
  return esc(words).replace(/\{(key|lane) (\d+)\}([.,]?)/g, (_, kind, n, stop) => {
    if (kind === "lane") return `<b>lane ${n}</b>${stop}`;
    const [, , , face, name] = KEYS.find((row) => row[0] === +n);
    return `<b class="press"><i class="cap">${face}</i>${name === "LEFT" || name === "RIGHT" ? "" : " " + label(name)}${stop}</b>`;
  });
}

export function createLesson({ toast }) {
  const box = $("#along");
  let lesson = null, at = -1, left = [], next = 0, down = 0, shown = "", lit = [], now = null, song = null;

  const say = (html) => { if (html !== shown) { shown = html; $("#alongSays").innerHTML = html; } };
  function light(els) {
    // (a key the folded phone keeps under "All keys" can't be seen: that button is the way to it)
    const all = els.map((el) => (el.offsetWidth ? el : $("#allKeys")));
    if (all.length === lit.length && all.every((el, i) => el === lit[i])) return;
    for (const el of lit) el.classList.remove("wanted");
    for (const el of all) el.classList.add("wanted");
    lit = all;
  }
  function step(i) {
    at = i; next = 0; down = 0;
    const last = i === lesson.steps.length;
    left = last ? [] : [...lesson.steps[i].do];
    box.classList.remove("done");
    $("#alongAt").textContent = last ? "" : `${i + 1} of ${lesson.steps.length}`;
    $("#alongSkip").textContent = last ? "Done" : "Skip";
    if (last) see();
    say(last ? LAST : told(lesson.steps[i].say));
  }
  function close() {
    at = -1;
    light([]);
    box.hidden = true;
    document.body.classList.remove("along");
  }
  // The strip is as tall as its longest words from the start, at this width and this reader's size of letters: the panel under it never moves
  function room() {
    if (at < 0) return;
    const p = $("#alongSays"), was = p.innerHTML;
    box.style.minHeight = "";
    let tall = 0;
    for (const words of [...lesson.steps.map((s) => told(s.say)), LAST]) { p.innerHTML = words; tall = Math.max(tall, box.offsetHeight); }
    p.innerHTML = was;
    box.style.minHeight = tall + "px";
  }
  // The strip's room, before its words are here: a slow phone draws the panel first, and it would be pushed down when they came (play.css has the height)
  function reserve() { box.hidden = false; document.body.classList.add("along"); }
  function open() { reserve(); step(0); room(); }

  const barMs = () => 240000 / now.bpm;
  const did = (what) => { left = left.filter((goal) => !what(goal)); };
  // what has to be pressed before the step's own key does what the step says: the music runs, the page is open
  function first() {
    if (at > 0 && !now.playing) return PLAY;
    const on = left[0]?.on;
    return on && on[0] !== now.mode ? on[1] : 0;
  }

  function look(knobs) {
    if (at < 0 || at === lesson.steps.length) return light([]);
    did((goal) => (goal.key === PLAY && now.playing) || ("knob" in goal && goal.on[0] === now.mode && knobs[goal.knob] >= goal.from + (goal.to - goal.from) * FAR_ENOUGH));
    if (!left.length) {
      box.classList.add("done");
      light([]);
      next ||= performance.now() + lesson.steps[at].bars * barMs();
      if (performance.now() >= next) step(at + 1);
      return;
    }
    const key = first();
    say(key ? told(`First, press {key ${key}}.`) : told(lesson.steps[at].say));
    light(key ? [keyEl(key)] : left.filter((goal, i) => i === 0 || ("lane" in goal && "lane" in left[0])).map(partOf));
  }

  return {
    async wire() {
      if (!box) return;
      $("#alongSkip").onclick = () => { see(); close(); };
      if (!seen()) reserve();
      try { lesson = await (await fetch("lesson-play-it.json")).json(); } catch (e) { close(); throw e; }
      addEventListener("resize", room);
      document.fonts?.ready.then(room);
      $("#alongAgain").onclick = () => {
        $("#menu").hidePopover();
        if (song === lesson.song) open();
        else toast("The first minute plays the song DEMO. Load it from Projects first: that is F on the right.", 6000);
      };
      if (box.hidden) return;   // (skipped meanwhile, or there is no engine to play it on)
      if (song === null || song === lesson.song) open(); else close();
    },
    // what the panel sends the firmware
    sent(m) {
      if (at < 0 || !now || first()) return;
      if (m.cmd === "layer" && m.down) did((goal) => goal.lane === m.i + 1);
      if (m.cmd !== "key") return;
      if (m.down) { down = performance.now(); did((goal) => goal.key === m.k && !goal.hold && m.k !== PLAY); }
      else did((goal) => goal.key === m.k && goal.hold && performance.now() - down >= HELD_BARS * barMs());
    },
    // what the firmware shows
    frame(m) {
      if (!box) return;
      now = readState(m.state);
      if (song !== m.song) { song = m.song; if (at === 0 && lesson && song !== lesson.song) close(); }
      if (lesson) look(m.knobs);
    },
    close: () => { if (box && !box.hidden) close(); },
  };
}
