// What the page says and does about the songs kept in this browser (keep.js keeps them, in the engine's worker): the line that says whether they are,
// the copy to save and the copy to open. A page without the line (the bench) keeps nothing.
import { $ } from "./app-dom.js";
import { download } from "./app-export.js";

const SAYS = {
  ready: "Your songs stay in this browser",
  kept: "Your songs stay in this browser",
  tab: "Not kept: Folly is open in another tab",
  browser: "Not kept: this browser won't store songs",
  full: "Not kept: this browser has no room left. Save a copy",
};

// send(m): to the engine
export function createKeeper({ send, toast, again = () => location.reload() }) {
  const line = $("#keptState");
  let asked = false;
  return {
    here: !!line,
    state(m) {
      line.textContent = SAYS[m.state];
      const kept = m.state === "ready" || m.state === "kept";
      $("#notKept").textContent = kept ? "" : SAYS[m.state];   // (what a player must know is not left in a menu)
      if (m.state === "kept" && !asked) { asked = true; navigator.storage?.persist?.().catch(() => {}); }   // (asked once there is something to lose)
      $("#copyOut").disabled = false;
      $("#copyIn").disabled = m.state === "browser" || m.state === "tab";
    },
    copy(m) { download(m.blob, "My Folly.folly"); },
    copied(m) {
      if (!m.why) { again(); return; }
      toast(m.why === "cut short" ? "That copy is cut short. Nothing here has changed." : "That file is not a copy of Folly's songs. Nothing here has changed.", 6000);
    },
    wire() {
      if (!line) return;
      const pick = $("#copyFile");
      $("#copyOut").onclick = () => send({ cmd: "copyOut" });
      $("#copyIn").onclick = () => pick.click();
      pick.onchange = async () => {
        const file = pick.files[0];
        pick.value = "";
        if (file && confirm("Open " + file.name + "? It replaces every song, sound and recording kept in this browser.")) send({ cmd: "copyIn", bytes: await file.arrayBuffer() });
      };
      document.addEventListener("visibilitychange", () => { if (document.hidden) send({ cmd: "keepNow" }); });
      window.addEventListener("pagehide", () => send({ cmd: "keepNow" }));
    },
  };
}
