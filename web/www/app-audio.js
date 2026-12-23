// The audio graph: an AudioContext whose worklet plays the blocks the engine worker makes (sound-worklet.js). Nothing here touches the page; what the page shows comes through the callbacks.

// onStart(ctx): the audio is running.  onUnderruns(n): the worklet ran dry n times since it started.
// onFail(e): it could not start; the next press tries again.
export function createAudio({ engine, onStart, onUnderruns, onFail }) {
  let started = false, startP = null, ctx = null, node = null;
  engine.onPort((port) => { if (node) node.port.postMessage(port, [port]); });   // (the bench swaps engines while the sound runs)

  async function startNow() {
    if (!engine.worker) { startP = null; return; }   // no engine (see engine.start): nothing to start, and nothing to say it started
    if (started) return;
    ctx = new AudioContext({ sampleRate: 44100, latencyHint: "interactive" });
    await ctx.audioWorklet.addModule("sound-worklet.js");
    const player = new AudioWorkletNode(ctx, "sound-player", { outputChannelCount: [2] });
    player.port.onmessage = (e) => onUnderruns(e.data);
    player.connect(ctx.destination);
    await ctx.resume();
    node = player;
    const port = engine.takePort();
    node.port.postMessage(port, [port]);
    started = true;
    onStart(ctx);
    setInterval(() => { if (started) engine.send({ cmd: "stats" }); }, 100);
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
    get started() { return started; },
  };
}
