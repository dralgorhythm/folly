// The panel on the page: the level meter, the screen's pictures and the plate's keys, knobs and LEDs (panel.js draws and handles the plate; this feeds it what the engine says).
import { $ } from "./app-dom.js";

const mb = (n) => (n / 1e6).toFixed(1);

// engine: {send, ready}   startAudio(): the first key press starts the sound   sent(m): what the panel told the firmware
export function createPanel({ engine, startAudio, sent }) {
  const mctx = $("#meter").getContext("2d");
  let screen = null;   // the plate's canvas, once it is built
  let playWhenReady = false, dead = false;

  // A press before the engine is up has nothing to work on. PLAY is kept, as whoever pressed it is waiting to hear something, until STOP or a second PLAY takes it back.
  function send(m) {
    if (engine.ready) { engine.send(m); sent(m); return; }
    if (dead || m.cmd !== "key" || !m.down) return;
    if (m.k === plateKeys.PLAY.k) playWhenReady = !playWhenReady;
    else if (m.k === plateKeys.STOP.k) playWhenReady = false;
    else return;
    plateKeys.PLAY.el.classList.toggle("kept", playWhenReady);
  }

  let held = 0;
  function drawMeter(peak) {   // (in the menu)
    held = Math.max(peak, held * 0.97);
    if (!$("#menu").matches(":popover-open")) return;
    const css = getComputedStyle(document.documentElement);
    mctx.clearRect(0, 0, 90, 14);
    mctx.fillStyle = css.getPropertyValue(held > 0.9 ? "--c" : "--a");
    mctx.fillRect(0, 2, Math.min(90, Math.sqrt(held) * 90), 10);
    mctx.strokeStyle = css.getPropertyValue("--line"); mctx.strokeRect(0.5, 1.5, 89, 11);
  }
  return {
    ready() {
      plateNote("");
      if (!playWhenReady) return;
      playWhenReady = false;
      plateKeys.PLAY.el.classList.remove("kept");
      plateKeys.PLAY.send(true); plateKeys.PLAY.send(false);
    },
    loading(m) { plateNote("Loading " + mb(m.got) + (m.total ? " of " + mb(m.total) : "") + " MB"); },
    // nothing will come: say why, and light nothing
    failed(why) { dead = true; plateKeys.PLAY.el.classList.remove("kept"); plateNote(why); },
    frame(m) {
      if (m.px) screen.putImageData(new ImageData(m.px, 960, 540), 0, 0);   // (none when nothing changed)
      drawMeter(m.peak);
      plateBar(m.peak);
      plateLeds(m.leds);
      plateKnobs(m.knobs);
      platePage(m.page);
    },
    buildKeys() { screen = buildPlate({ send, startAudio, master: () => $("#master") }).canvas.getContext("2d", { alpha: false }); },
  };
}
