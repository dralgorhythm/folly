"use strict";
// The contents beside a long page, made from its own headings: a column where there is room, a bar at the bottom of a phone that opens the same list.
(() => {
  const all = (q, e = document) => [...e.querySelectorAll(q)], clean = (t) => t.replace(/\s+/g, " ").trim();
  const manual = !!document.querySelector(".doc .toc");
  const parts = [];   // [{title, items: [{id, title, el, subs: [{id, title, el}]}]}]
  if (manual) {
    let part;
    for (const el of all("main > .part, main > .ch")) {
      if (el.matches(".part")) { parts.push(part = { title: clean(el.textContent), items: [] }); continue; }
      const subs = all("h3[id]", el).filter((h) => h.offsetParent).map((h) => ({ id: h.id, title: clean(h.textContent), el: h }));
      part.items.push({ id: el.id, title: clean(el.querySelector("h2").textContent), el, subs });
    }
  } else {
    parts.push({ title: "", items: [] });
    for (const el of all("main > section[id]")) {
      const h2 = el.querySelector("h2"), list = parts[0].items;
      if (h2) list.push({ id: el.id, title: clean(h2.textContent), el, subs: [] });
      list.at(-1).subs.push(...all(".leaf:not(.open) h3, .stop h3", el).map((h) => {   // (a section without a name of its own goes on with the one before)
        const at = h.closest(".leaf") ?? h;
        at.id ||= clean(h.textContent).toLowerCase().replace(/[^a-z0-9]+/g, "-");
        return { id: at.id, title: clean(h.textContent), el: h };
      }));
    }
  }
  const items = parts.flatMap((p) => p.items);

  const side = document.createElement("nav");
  side.id = "side"; side.setAttribute("aria-label", "Contents"); side.setAttribute("popover", "auto");
  const list = document.createElement("div"); list.className = "side-list";
  const link = (it, cls) => { const a = document.createElement("a"); a.href = "#" + it.id; a.textContent = it.title; a.className = cls; it.a = a; return a; };
  for (const p of parts) {
    if (p.title) { const h = document.createElement("b"); h.textContent = p.title; list.append(h); }
    for (const it of p.items) {
      list.append(link(it, "c"));
      if (it.subs.length) { const d = document.createElement("div"); d.className = "subs"; it.subs.forEach((s) => d.append(link(s, "s"))); list.append(d); it.box = d; }
    }
  }
  side.append(list);

  const bar = document.createElement("div"); bar.id = "sidebar-bar";
  const open = document.createElement("button"); open.setAttribute("popovertarget", "side"); open.innerHTML = '<svg viewBox="0 0 20 16" aria-hidden="true"><path d="M1 2h18M1 8h18M1 14h18"/></svg><span>Contents</span><i></i>';
  bar.append(open);
  document.querySelector(".jump")?.remove();
  document.querySelector("main").before(side); document.body.append(bar);
  document.body.classList.add("has-side");
  side.addEventListener("click", (e) => { if (e.target.closest("a") && side.matches(":popover-open")) side.hidePopover(); });

  // where the reader is: the last heading above a third of the screen
  let now, sub;
  const mark = () => {
    const line = innerHeight / 3, last = (l) => l.filter((x) => x.el.getBoundingClientRect().top < line).pop();
    const it = last(items), s = it && last(it.subs);
    if (it === now && s === sub) return;
    now?.a.removeAttribute("aria-current"); now?.box?.classList.remove("on"); sub?.a.removeAttribute("aria-current");
    [now, sub] = [it, s];
    it?.a.setAttribute("aria-current", "true"); it?.box?.classList.add("on"); s?.a.setAttribute("aria-current", "true");
    open.querySelector("i").textContent = it?.title ?? "";
    const a = (s ?? it)?.a;
    if (a?.offsetParent) { const r = a.offsetTop - side.clientHeight / 2; side.scrollTop = Math.max(0, r); }
  };
  let queued;
  addEventListener("scroll", () => queued ||= requestAnimationFrame(() => { queued = 0; mark(); }), { passive: true });
  side.addEventListener("toggle", () => { const a = (sub ?? now)?.a; if (a?.offsetParent) side.scrollTop = Math.max(0, a.offsetTop - side.clientHeight / 2); });
  mark();

  // find: headings, knobs, and the words other machines use (the page's own table of them)
  if (!manual) return;
  const rows = [];
  for (const it of items) { rows.push([it.title, "", it.id, 0]); for (const s of it.subs) rows.push([s.title, it.title, s.id, 1]); }
  for (const it of items) all(".knobs li[id], .kl li[id]", it.el).forEach((li) => rows.push([clean(li.querySelector("b").textContent), "knob, " + it.title, li.id, 3]));
  all("#words table tr[id]").forEach((tr) => rows.push([clean(tr.cells[0].textContent), clean(tr.cells[1].textContent), tr.querySelector("a").hash.slice(1), 2]));
  const box = document.createElement("input");
  box.type = "search"; box.placeholder = "Find: LFO, sidechain, save"; box.setAttribute("aria-label", "Find in the manual");
  const found = document.createElement("div"); found.className = "side-found"; found.hidden = true;
  side.prepend(box, found);
  const look = () => {
    const q = clean(box.value).toLowerCase();
    found.hidden = !q; list.hidden = !!q;
    if (!q) return;
    const rank = (t) => { t = t.toLowerCase(); return t === q ? 0 : t.startsWith(q) ? 1 : t.split(/[^a-z0-9]+/).some((w) => w.startsWith(q)) ? 2 : t.includes(q) ? 3 : 9; };
    const seen = new Set(), own = (r) => r[3] === 2 ? Math.min(rank(r[0]) - .5, rank(r[1]) + 1.5) : rank(r[0]) + r[3] / 10;
    const hits = rows.map((r) => [own(r), r]).filter(([n]) => n < 4).sort((a, b) => a[0] - b[0])
      .filter(([, r]) => { const k = r[0] + r[1]; return !seen.has(k) && seen.add(k); }).slice(0, 14);
    if (!hits.length) hits.push(...items.map((it) => [it.el.textContent.toLowerCase().split(q).length - 1, it]).filter(([n]) => n).sort((a, b) => b[0] - a[0]).slice(0, 5).map(([, it]) => [0, [it.title, "says it in the text", it.id]]));
    found.replaceChildren(...hits.map(([, r]) => { const a = document.createElement("a"); a.href = "#" + r[2]; a.innerHTML = "<b></b><span></span>"; a.firstChild.textContent = r[0]; a.lastChild.textContent = r[1]; return a; }));
    if (!hits.length) found.innerHTML = "<p>Nothing by that name. Try another word for it.</p>";
  };
  box.addEventListener("input", look);
  box.addEventListener("keydown", (e) => { if (e.key === "Enter") found.querySelector("a")?.click(); });
})();
