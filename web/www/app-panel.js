// The panel on the page: the level meter, the screen's pictures and the plate's keys, knobs and LEDs (panel.js draws and handles the plate; this feeds it what the engine says).
import { $ } from "./app-dom.js";

// engine: {send, ready, requestFrame()}   startAudio(): the first key press starts the sound   onState(state): each frame's firmware state (the tutorial's lessons read it)
export function createPanel({ engine, startAudio, onState }) {
  const mctx = $("#meter").getContext("2d");
  let peakHold = 0;

  const screen = (px) => $("#screen").getContext("2d").putImageData(new ImageData(new Uint8ClampedArray(px), 960, 540), 0, 0);

  function drawMeter(m) {
    const v = Math.max(m.peakL, m.peakR);
    peakHold = Math.max(v, peakHold * 0.92);
    mctx.clearRect(0, 0, 90, 14);
    const css = getComputedStyle(document.documentElement);
    const w = Math.min(90, Math.sqrt(peakHold) * 90);
    mctx.fillStyle = peakHold > 0.9 ? css.getPropertyValue("--c") : css.getPropertyValue("--a");
    mctx.fillRect(0, 2, w, 10);
    mctx.strokeStyle = css.getPropertyValue("--line"); mctx.strokeRect(0.5, 1.5, 89, 11);
    $("#engNow").textContent = "playing: " + (m.engine ? "LEAN" : "FULL"); $("#engNow").style.color = m.engine ? "var(--blue)" : "var(--accent)";
    $("#audioState").title = "voices " + m.voices + " · engine " + (m.engine ? "lean" : "full");
  }
  return {
    stats(m) { drawMeter(m); plateBars(m.peakL, m.peakR); },
    frame(m) {
      screen(m.px);
      plateLeds(m.leds);
      plateKnobs(m.knobs);
      plateState(m.state);
      onState(m.state);
    },
    buildKeys() { buildPlate({ send: (m) => engine.send(m), startAudio, master: () => $("#master") }); },
    tick() {
      if (!$("#tab-panel").classList.contains("on") || !engine.ready) return;
      engine.requestFrame();
    },
  };
}
