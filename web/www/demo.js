"use strict";
// The start page's title screen is the board's start-up picture (design doc section 18; drawn by the firmware's own code, web/tools/make_splash.py):
// the stone word by the pond, a moon at a phase picked at random, and the arch of the eight world emblems lighting one stone at a time, as the
// board lights them while it starts. Once the arch is closed it rests, then the stones go dark and it starts again under another moon. The
// picture is 320 x 180 art pixels on a canvas scaled up by a whole number; past its edges the night and the grass carry on. It only runs while it can be
// seen, at most 30 times a second, and it holds the finished picture for people who ask for less motion.
(() => {
  const cv = document.getElementById("demo");
  if (!cv) return;
  const g = cv.getContext("2d", { alpha: false });
  const still = matchMedia("(prefers-reduced-motion:reduce)").matches;
  const load = (src) => new Promise((res) => { const i = new Image(); i.onload = () => res(i); i.onerror = () => res(null); i.src = src; });
  const DARK = 0.8, REST = 7, DIM = 0.7;   // seconds: before the first stone, with the arch closed, to go dark
  const pic = document.createElement("canvas"), p = pic.getContext("2d");
  let PW = 320, PH = 180, W = 320, H = 180, ox = 0, oy = 0, info = null, atlas = null, phase = -1, lit = 0, at = [], t0 = 0;

  function size() {
    const r = cv.parentElement.getBoundingClientRect();
    // a whole number, so every art pixel is the same size: as big as fits, trimming at most a tenth off each side
    const zoom = Math.max(1, Math.floor(Math.min(r.width / (PW * 0.8), r.height / PH)));
    W = Math.ceil(r.width / zoom); H = Math.ceil(r.height / zoom);
    cv.width = W; cv.height = H;
    cv.style.width = W * zoom + "px"; cv.style.height = H * zoom + "px";
    g.imageSmoothingEnabled = false;
    ox = Math.round((W - PW) / 2); oy = Math.round((H - PH) * 0.4);   // on a tall screen, a little above the middle: PRESS START sits below it
  }

  // when each stone lights: as on the board, the start-up's stages are not evenly spaced
  function schedule() {
    let s = DARK;
    at = Array.from({ length: info.stones }, () => (s += 0.25 + Math.random() * 0.45));
  }
  async function begin() {
    const others = info.phases.filter((_, i) => i !== phase);
    const next = others[Math.floor(Math.random() * others.length)];
    phase = info.phases.indexOf(next);
    atlas = null; at = [];
    p.fillStyle = "#000"; p.fillRect(0, 0, PW, PH);   // dark until the next moon is here
    atlas = await load(next.src);
    if (!atlas) return;
    p.drawImage(atlas, 0, 0, PW, PH, 0, 0, PW, PH);
    lit = 0;
    schedule();
  }
  function light(k) {
    for (const [ax, ay, w, h, x, y] of info.phases[phase].steps[k]) p.drawImage(atlas, ax, ay, w, h, x, y, w, h);
  }

  function frame(t) {
    if (atlas) {
      while (lit < at.length && t - t0 >= at[lit]) light(lit++);
      if (lit === at.length && t - t0 >= at[lit - 1] + REST) { t0 = t; begin(); }
    }
    g.drawImage(pic, ox, oy);
    // past the picture's edges: each row carries on to the sides; the night above, the grass below
    if (ox > 0) { g.drawImage(pic, 0, 0, 1, PH, 0, oy, ox, PH); g.drawImage(pic, PW - 1, 0, 1, PH, ox + PW, oy, W - ox - PW, PH); }
    if (oy > 0) { g.drawImage(pic, 0, 0, 1, 1, 0, 0, W, oy); g.drawImage(pic, 0, PH - 1, 1, 1, 0, oy + PH, W, H - oy - PH); }   // the night above, the grass below
    // the stones going dark before the next moon
    const left = at.length && lit === at.length ? t - t0 - at[lit - 1] - (REST - DIM) : -1;
    if (left > 0) { g.globalAlpha = Math.min(1, left / DIM); g.fillStyle = "#000"; g.fillRect(0, 0, W, H); g.globalAlpha = 1; }
    cv.dataset.lit = String(lit);
    cv.dataset.frames = String(+(cv.dataset.frames || 0) + 1);
  }

  let seen = true, running = false, last = 0, clock = 0;
  function tick(ms) {
    if (!seen || document.hidden) { running = false; return; }
    requestAnimationFrame(tick);
    if (ms - last < 32) return;
    clock += Math.min(ms - last, 100) / 1000;   // the clock stops while the picture is hidden, so no stone lights unseen
    last = ms;
    frame(clock);
  }
  const go = () => {
    if (still) { if (atlas && !lit) { while (lit < info.stones) light(lit++); frame(0); } return; }   // drawn once, when it is all there
    if (!running && seen && !document.hidden) { running = true; requestAnimationFrame((ms) => { last = ms; tick(ms); }); }
  };
  new IntersectionObserver((e) => { seen = e[e.length - 1].isIntersecting; go(); }).observe(cv);
  document.addEventListener("visibilitychange", go);
  let resizing = 0;
  addEventListener("resize", () => { clearTimeout(resizing); resizing = setTimeout(() => { size(); if (still) frame(0); }, 120); });

  fetch("img/folly/splash.json").then((r) => r.json()).then(async (j) => {
    info = j; PW = j.w; PH = j.h;
    pic.width = PW; pic.height = PH;
    size();
    await begin();
    go();
  }).catch(() => null);
  size();
  // Enter, as on a title screen, while nothing else has the keyboard
  addEventListener("keydown", (e) => { if (e.key === "Enter" && seen && document.activeElement === document.body) document.getElementById("stages").scrollIntoView(); });
})();
