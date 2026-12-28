"use strict";
// The start page's films and sounds: nothing sounds until it is tapped, and one thing sounds at a time.
// Two screens (.moves) run without their sound while they are in sight, and not at all for someone who asks for less motion.
(() => {
  const all = (q, e = document) => [...e.querySelectorAll(q)];
  const sound = new Audio();
  let lit = null;   // the engine that is sounding
  const hush = () => { lit?.classList.remove("on"); lit = null; };
  sound.onpause = sound.onended = hush;
  const still = matchMedia("(prefers-reduced-motion: reduce)"), seen = new Set();
  const av1 = document.createElement("video").canPlayType('video/mp4; codecs="av01.0.04M.08"') !== "";
  function load(v, aloud) {   // a moving screen has a smaller film without sound: the one with it comes when it is asked for
    const from = !aloud && av1 && v.dataset.quiet || v.dataset.src;
    if (!v.src || aloud && v.getAttribute("src") !== from) v.src = from;
  }
  const roll = (v) => { load(v); v.play().catch(() => {}); };
  function quiet(v) {   // no sound from this one: a moving screen goes on without it
    if (!v.matches(".moves")) return v.pause();
    v.muted = v.loop = true;
    if (still.matches || !seen.has(v)) v.pause();
  }

  function engine(tile) {
    const again = lit === tile;
    sound.pause();
    hush();
    if (again) return;
    all("video").forEach(quiet);
    lit = tile;
    tile.classList.add("on");
    sound.src = tile.dataset.a;
    sound.play().catch(hush);
  }
  function film(video) {
    if (!video.paused && !video.muted) return video.pause();
    all("video").forEach((v) => v !== video && quiet(v));
    sound.pause();
    load(video, true);
    if (video.muted) { video.currentTime = 0; video.muted = video.loop = false; }   // from the start, once
    const lesson = video.closest(".les");   // a lesson opens to its whole width, with its steps
    if (lesson) {
      all(".les.open").forEach((l) => l !== lesson && l.classList.remove("open"));
      lesson.classList.add("open");
      const y = lesson.getBoundingClientRect().top;
      if (y < 0 || y > innerHeight / 2) scrollTo({ top: scrollY + y - 12 });
    }
    video.play().catch(() => {});
  }
  document.addEventListener("click", (e) => {
    const pic = e.target.closest("button.pic"), tile = e.target.closest("button.tile"), hear = e.target.closest("button.hear");
    if (pic) film(pic.querySelector("video"));
    if (tile) engine(tile);
    if (hear) film(hear.parentElement.querySelector("video"));
  });
  const near = new IntersectionObserver((list) => {   // a film's picture comes when it is a screen away, as the page's other pictures do
    for (const { target: v, isIntersecting } of list) if (isIntersecting) { v.poster = v.dataset.poster; near.unobserve(v); }
  }, { rootMargin: "100% 0px" });
  for (const v of all("video[data-poster]")) near.observe(v);
  const eyes = new IntersectionObserver((list) => {
    for (const { target: v, isIntersecting } of list) {
      if (isIntersecting) { seen.add(v); if (v.muted && !still.matches) roll(v); }
      else { seen.delete(v); if (v.muted) v.pause(); }
    }
  }, { threshold: 0.5 });
  for (const v of all("video.moves")) {
    const button = v.parentElement.querySelector("button.hear");
    v.onplay = v.onpause = v.onvolumechange = () => button.setAttribute("aria-pressed", String(!v.paused && !v.muted));
    v.onended = () => { quiet(v); if (seen.has(v) && !still.matches) roll(v); };
    eyes.observe(v);
  }
  for (const v of all(".pic video")) {
    const button = v.closest("button"), steps = v.closest(".les") ? all("li", v.closest(".les")) : [];
    const from = steps.map((s) => +s.dataset.t);
    v.onplay = () => button.setAttribute("aria-pressed", "true");
    v.onpause = () => button.setAttribute("aria-pressed", "false");
    v.onended = () => { v.currentTime = 0; };
    v.ontimeupdate = () => {
      const now = v.paused ? -1 : from.findLastIndex((t) => t <= v.currentTime);
      steps.forEach((s, i) => s.classList.toggle("now", i === now));
    };
  }
})();
