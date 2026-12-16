// The listening verdicts: approve / reject a preset with reasons and a comment. They are kept in the browser and the server writes them to web/feedback/verdicts.json for Claude to pick up.
import { $, esc } from "./app-dom.js";

const REASONS = ["too dark", "too bright / harsh", "thin", "too quiet", "too loud", "level differs from full", "clicks / glitches", "wrong pitch", "tail / release", "missing movement", "reverb / fx", "other"];

// library: {current(), selId, grade(id), after(id), buildList()}   context(): {engine, mode, register} as the controls stand (sent with a verdict)
// choose(id, play): select a preset   toast(msg)
export function createVerdicts({ library, context, choose, toast }) {
  let verdicts = {}, timer = null, pending;   // pending: the id whose verdict is waiting to be sent

  const get = (id) => verdicts[id] || {};
  function markHtml(id) {
    const v = verdicts[id];
    if (!v) return '<span class="vm"></span>';
    if (v.verdict === "rejected") return `<span class="vm rejected" title="rejected: ${esc(v.comment || "")}">✗</span>`;
    if (v.verdict === "approved") return `<span class="vm approved" title="approved">✓</span>`;
    return `<span class="vm note" title="${esc(v.comment || "")}">✎</span>`;
  }
  function load() {
    let local = {};
    try { local = JSON.parse(localStorage.getItem("verdicts") || "{}"); } catch (e) {}
    verdicts = local;
    fetch("/api/verdicts").then((r) => r.json()).then((j) => { verdicts = { ...local, ...j }; library.buildList(); show(); }).catch(() => {});
  }
  function show() {
    const p = library.current();
    if (!p) return;
    const v = verdicts[p.id] || {};
    $("#verdict").className = "card " + (v.verdict === "none" ? "" : v.verdict || "");
    $("#vOk").classList.toggle("on", v.verdict === "approved");
    $("#vNo").classList.toggle("on", v.verdict === "rejected");
    const have = new Set(v.reasons || []);
    $("#vReasons").innerHTML = "";
    for (const r of REASONS) { const c = document.createElement("span"); c.className = "chip" + (have.has(r) ? " on" : ""); c.textContent = r; c.onclick = () => { const cur = new Set((verdicts[p.id] || {}).reasons || []); cur.has(r) ? cur.delete(r) : cur.add(r); set(p, { reasons: [...cur], verdict: (verdicts[p.id] || {}).verdict && verdicts[p.id].verdict !== "none" ? verdicts[p.id].verdict : "rejected" }); }; $("#vReasons").appendChild(c); }
    if (document.activeElement !== $("#vText")) $("#vText").value = v.comment || "";
    $("#vState").textContent = v.time ? "· saved " + v.time.slice(11, 16) : "";
  }
  function set(p, patch) {
    const cur = verdicts[p.id] || { id: p.id, name: p.name, verdict: "none", reasons: [], comment: "" };
    verdicts[p.id] = { ...cur, ...patch };
    show(); updateMark(p.id);
    clearTimeout(timer); timer = setTimeout(flush, 500); pending = p.id;
  }
  function updateMark(id) { const row = $(`.row-p[data-id="${id}"]`); if (row) { const m = row.querySelector(".vm"); if (m) m.outerHTML = markHtml(id); } }
  function flush() {
    clearTimeout(timer);
    const id = pending; if (id === undefined) return; pending = undefined;
    const v = verdicts[id]; if (!v) return;
    const c = context();
    const body = { id, name: v.name, verdict: v.verdict, reasons: v.reasons, comment: v.comment, engine: c.engine, mode: c.mode, register: c.register, grade: library.grade(id) };
    try { localStorage.setItem("verdicts", JSON.stringify(verdicts)); } catch (e) {}
    fetch("/api/verdict", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) })
      .then((r) => r.json()).then((j) => { if (!j.ok) throw new Error(j.error); if (v.verdict === "none" && !v.comment.trim()) delete verdicts[id]; else { v.time = j.time; v.engine = context().engine; } if (library.selId === id) $("#vState").textContent = j.time ? "· saved " + j.time.slice(11, 16) : "· cleared"; })
      .catch(() => { if (library.selId === id) $("#vState").textContent = "· NOT saved to disk (server?)"; });
  }
  function wire() {
    const cur = () => library.current();
    $("#vOk").onclick = () => {
      const p = cur(); if (!p) return;
      const was = get(p.id).verdict === "approved";
      set(p, { verdict: was ? "none" : "approved" });
      if (was) return;
      const nx = library.after(p.id);   // approving moves on to the next preset in the list
      if (nx !== undefined) choose(nx, true); else toast("last preset in the list");
    };
    $("#vNo").onclick = () => { const p = cur(); if (!p) return; const rej = get(p.id).verdict === "rejected"; set(p, { verdict: rej ? "none" : "rejected" }); if (!rej) $("#vText").focus(); };
    $("#vText").oninput = (e) => { const p = cur(); if (p) set(p, { comment: e.target.value, verdict: get(p.id).verdict || "none" }); };
    $("#vText").onkeydown = (e) => { if (e.key === "Escape") e.target.blur(); e.stopPropagation(); };
    $("#vfilter").onchange = library.buildList;
    window.addEventListener("beforeunload", flush);
  }

  return {
    load, show, flush, wire, markHtml,
    verdictOf: (id) => get(id).verdict || "none",
    isRejected: (id) => get(id).verdict === "rejected",
  };
}
