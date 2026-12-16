// The bench's preset list: the presets the engine reports, what is known of each (data/info.json: the lean voice's grades and tags), the category and search filters, and the selected preset's details.
// It draws the list and the details and keeps which one is selected. What happens when one is chosen (loading it, playing it) is not here: a click is handed to `choose`.
import { $, $$ } from "./app-dom.js";

const CATS = ["ALL", "BASS", "LEAD", "PAD", "PLUCK", "STAB", "POLY", "KEYS", "FX", "SEQ", "TEXTURE", "BELL"];
const GAP_TAGS = new Set(["PD", "RING", "SYNC", "FILTER2", "GRIT", "WIDTH"]);   // what the lean voice does not have yet

// choose(id, play): a row was clicked.   verdicts: {verdictOf(id) -> "approved" | "rejected" | "none"..., markHtml(id)} for the filter and the mark in each row
export function createLibrary({ choose, verdicts }) {
  let list = [], info = {}, filtered = [], sel = -1, selId, cat = "ALL";

  const grade = (id) => {
    const g = (info[id] || {}).grade;
    if (!g) return "N";
    const order = "ABC";
    return Object.values(g).reduce((w, x) => (order.indexOf(x) > order.indexOf(w) ? x : w), "A");
  };
  const tagsOf = (id) => (info[id] || {}).tags || [];

  function buildCats() {
    const el = $("#cats");
    el.innerHTML = "";
    for (const c of CATS) { const b = document.createElement("span"); b.className = "chip" + (c === cat ? " on" : ""); b.textContent = c; b.onclick = () => { cat = c; buildCats(); buildList(); }; el.appendChild(b); }
  }
  function buildList() {
    const q = $("#search").value.trim().toLowerCase(), onlyA = $("#onlyA").checked;
    filtered = list.filter((p) => {
      if (cat !== "ALL" && p.cat !== cat) return false;
      if (onlyA && grade(p.id) !== "A") return false;
      const vf = $("#vfilter").value, vd = verdicts.verdictOf(p.id);
      if (vf && vd !== vf) return false;
      if (!q) return true;
      return (p.name + " " + p.id + " " + p.cat + " " + tagsOf(p.id).join(" ")).toLowerCase().includes(q);
    });
    const el = $("#list");
    el.innerHTML = "";
    const frag = document.createDocumentFragment();
    filtered.forEach((p) => {
      const d = document.createElement("div");
      d.className = "row-p" + (p.id === selId ? " sel" : "");
      d.dataset.id = p.id;
      const g = grade(p.id);
      d.innerHTML = `<span class="id">${String(p.id).padStart(4, "0")}</span><span>${p.name}</span><span class="cat">${p.cat}</span><span class="muted">${p.voices || ""}</span><span class="g ${g}" title="lean voice match: ${g}">${g === "N" ? "·" : g}</span>${verdicts.markHtml(p.id)}`;
      d.onclick = () => choose(p.id, true);
      frag.appendChild(d);
    });
    el.appendChild(frag);
    $("#count").textContent = filtered.length + " of " + list.length;
  }
  // the selected preset's name, tags and grades
  function showDetails(p) {
    $("#dName").textContent = p.name;
    $("#dSub").textContent = `#${p.id} · ${p.cat} · ${p.voices || 4} voice${(p.voices || 4) > 1 ? "s" : ""}`;
    const tags = tagsOf(p.id);
    $("#dTags").innerHTML = tags.map((t) => `<span class="tag${GAP_TAGS.has(t) ? " gap" : ""}" title="${GAP_TAGS.has(t) ? "the lean voice does not have this yet" : ""}">${t}</span>`).join("");
    const gi = (info[p.id] || {}).grade, sp = (info[p.id] || {}).spec;
    $("#dGrades").innerHTML = gi ? Object.keys(gi).map((n) => `<span><span class="g ${gi[n]}">${gi[n]}</span> note ${n}: level ${sp[n][0] >= 0 ? "+" : ""}${sp[n][0].toFixed(1)} dB, spectrum ${sp[n][1].toFixed(1)} dB mean / ${sp[n][2].toFixed(1)} dB p95</span>`).join("") + `<span>(lean vs full engine, host renders)</span>` : "";
  }

  return {
    CATS,
    setList(l) { list = l; },
    setInfo(j) { info = j; },
    buildCats, buildList,
    grade,
    get count() { return list.length; },
    get sel() { return sel; },
    get selId() { return selId; },
    current: () => list[sel],
    at: (idx) => list[idx],
    ensureSelection() { if (sel < 0) sel = 0; },
    // select the preset at index idx: false if there is none
    show(idx) {
      const p = list[idx];
      if (!p) return false;
      sel = idx; selId = p.id;
      for (const r of $$(".row-p")) r.classList.toggle("sel", +r.dataset.id === p.id);
      const row = $(".row-p.sel"); if (row) row.scrollIntoView({ block: "nearest" });
      showDetails(p);
      return true;
    },
    indexOf: (id) => list.findIndex((x) => x.id === id),
    // the id of the preset `delta` rows from the selected one in the list as filtered, kept inside it
    step(delta) {
      const i = filtered.findIndex((p) => p.id === selId), j = Math.max(0, Math.min(filtered.length - 1, i + delta));
      return filtered[j]?.id;
    },
    // the id of the preset after `id` in the list as filtered (undefined at the end)
    after(id) { return filtered[filtered.findIndex((x) => x.id === id) + 1]?.id; },
  };
}
