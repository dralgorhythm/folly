// The panel on the page: the level meter, the screen's pictures and the plate's keys, knobs and LEDs (panel.js draws and handles the plate; this feeds it what the engine says).
import { $ } from "./app-dom.js";

const mb = (n) => (n / 1e6).toFixed(1);

// engine: {send, ready, requestFrame()}   startAudio(): the first key press starts the sound   sent(m): what the panel told the firmware
export function createPanel({ engine, startAudio, sent }) {
  const mctx = $("#meter").getContext("2d");
  let peakHold = 0;

  let playWhenReady = false, dead = false;

  const screen = (px) => $("#screen").getContext("2d").putImageData(new ImageData(new Uint8ClampedArray(px), 960, 540), 0, 0);

  // A press before the engine is up has nothing to work on. PLAY is kept, as whoever pressed it is waiting to hear something, until STOP or a second PLAY takes it back.
  function send(m) {
    if (engine.ready) { engine.send(m); sent(m); return; }
    if (dead || m.cmd !== "key" || !m.down) return;
    if (m.k === plateKeys.PLAY.k) playWhenReady = !playWhenReady;
    else if (m.k === plateKeys.STOP.k) playWhenReady = false;
    else return;
    plateKeys.PLAY.el.classList.toggle("kept", playWhenReady);
  }

  function drawMeter(m) {
    const v = Math.max(m.peakL, m.peakR);
    peakHold = Math.max(v, peakHold * 0.92);
    mctx.clearRect(0, 0, 90, 14);
    const css = getComputedStyle(document.documentElement);
    const w = Math.min(90, Math.sqrt(peakHold) * 90);
    mctx.fillStyle = peakHold > 0.9 ? css.getPropertyValue("--c") : css.getPropertyValue("--a");
    mctx.fillRect(0, 2, w, 10);
    mctx.strokeStyle = css.getPropertyValue("--line"); mctx.strokeRect(0.5, 1.5, 89, 11);
    $("#audioState").title = "voices " + m.voices;
  }
  return {
    stats(m) { drawMeter(m); plateBars(m.peakL, m.peakR); },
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
      screen(m.px);
      plateLeds(m.leds);
      plateKnobs(m.knobs);
      plateState(m.state);
    },
    buildKeys() { buildPlate({ send, startAudio, master: () => $("#master") }); },
    tick() {
      if (!$("#tab-panel").classList.contains("on") || !engine.ready) return;
      engine.requestFrame();
    },
  };
}
