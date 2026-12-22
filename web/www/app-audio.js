// The audio graph: an AudioContext whose worklet plays the ring the engine worker fills. Nothing here touches the page; what the page shows comes through the callbacks.
import { CAP } from "./app-engine.js";

// onStart(ctx): the audio is running.  onUnderruns(n): the worklet ran dry n times since it started (or since ignoreUnderruns).
// onFail(e): it could not start; the next press tries again.
export function createAudio({ engine, onStart, onUnderruns, onFail }) {
  let started = false, startP = null, underrunsSeen = 0, ctx = null;
  const counts = () => new Int32Array(engine.ring, 0, 4);

  async function startNow() {
    if (!engine.ring) { startP = null; return; }   // no engine (see engine.start): nothing to start, and nothing to say it started
    if (started) return;
    ctx = new AudioContext({ sampleRate: 44100, latencyHint: "interactive" });
    await ctx.audioWorklet.addModule("ring-worklet.js");
    const node = new AudioWorkletNode(ctx, "ring-player", { outputChannelCount: [2], processorOptions: { sab: engine.ring, cap: CAP } });
    node.connect(ctx.destination);
    await ctx.resume();
    started = true;
    onStart(ctx);
    setInterval(() => { if (started) engine.send({ cmd: "stats" }); }, 100);
    setInterval(() => { const u = counts()[2] - underrunsSeen; if (u > 0 && engine.ready) onUnderruns(u); }, 1000);
  }
  function fail(e) {
    ctx?.close().catch(() => {});
    ctx = startP = null;
    onFail(e);
  }
  // a browser may count only the end of a touch as a press, and a phone stops the sound for a call: every press asks again while the sound is not running
  for (const t of ["pointerup", "touchend", "click", "keydown"]) addEventListener(t, () => { if (ctx && ctx.state !== "running") ctx.resume().catch(() => {}); }, true);
  return {
    start() { return (startP = startP || startNow().catch(fail)); },
    // the engine is about to be replaced: the underruns that come with the swap are nothing to report
    ignoreUnderruns(extra = 64) { underrunsSeen = counts()[2] + extra; },
    get started() { return started; },
  };
}
