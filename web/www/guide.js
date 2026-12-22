"use strict";
// The start page's films and sounds: nothing plays until it is tapped, and one thing plays at a time.
(() => {
  const all = (q, e = document) => [...e.querySelectorAll(q)];
  const sound = new Audio();
  let lit = null;   // the engine that is sounding
  const hush = () => { lit?.classList.remove("on"); lit = null; };
  sound.onpause = sound.onended = hush;

  function engine(tile) {
    const again = lit === tile;
    sound.pause();
    hush();
    if (again) return;
    all("video").forEach((v) => v.pause());
    lit = tile;
    tile.classList.add("on");
    sound.src = tile.dataset.a;
    sound.play().catch(hush);
  }
  function film(video) {
    if (!video.paused) return video.pause();
    all("video").forEach((v) => v !== video && v.pause());
    sound.pause();
    if (!video.src) video.src = video.dataset.src;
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
    const pic = e.target.closest("button.pic"), tile = e.target.closest("button.tile");
    if (pic) film(pic.querySelector("video"));
    if (tile) engine(tile);
  });
  for (const v of all("video")) {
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
