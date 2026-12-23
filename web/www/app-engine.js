// The engine transport: the Web Worker that makes the sound (engine-worker.js), the port its sound goes through to the audio worklet, and the messages to and from it.
// It knows nothing of the page: what the worker says goes to the handlers it was given (one per event name), and what it must do is a message to send().

// What the engine needs of the browser: WebAssembly and an audio worklet (which it gives a page that came over https)
export const canRun = () => typeof WebAssembly === "object" && typeof AudioWorkletNode === "function";

export function createEngine({ handlers, fxHalf = true, keep = false }) {
  let worker = null, port = null, onPort = () => {}, ready = false, frameBusy = false;
  const state = { fxHalf };

  function onMessage(m) {
    if (m.ev === "ready") ready = true;
    if (m.ev === "frame") frameBusy = false;
    handlers[m.ev]?.(m);
  }
  // false when nothing can run here (see canRun), so the caller should say why rather than leave a dead panel
  function start() {
    if (!canRun()) return false;
    frameBusy = false;   // a worker that was replaced never answers the frame it was asked for
    worker = new Worker("engine-worker.js" + (state.fxHalf ? "?hr=1" : ""));
    worker.onmessage = (e) => onMessage(e.data);
    worker.onerror = (e) => { e.preventDefault(); onMessage({ ev: "error", msg: e.message || "the engine's script did not load" }); };   // (its script is missing, or this browser cannot read it)
    const sound = new MessageChannel();   // (straight from the worker to the audio thread: a busy page holds nothing up)
    port = sound.port2;
    worker.postMessage({ cmd: "init", port: sound.port1, keep }, [sound.port1]);
    return true;
  }
  return {
    start,
    // a new worker (so, a new engine, and a new "ready" to wait for); fxHalf, when given, picks the module it loads
    restart(opts = {}) {
      if ("fxHalf" in opts) state.fxHalf = !!opts.fxHalf;
      ready = false;
      worker.terminate();
      start();
      onPort(port);
    },
    send: (m) => worker?.postMessage(m),
    // one frame of the panel at a time: a request waits for the answer to the one before
    requestFrame() { if (!frameBusy) { frameBusy = true; worker.postMessage({ cmd: "frame" }); } },
    get ready() { return ready; },
    get fxHalf() { return state.fxHalf; },
    // the audio thread's end of the sound: taken once the audio runs, and told of again at every restart
    takePort: () => port,
    onPort(fn) { onPort = fn; },
    get worker() { return worker; },
  };
}
