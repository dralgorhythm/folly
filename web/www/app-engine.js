// The engine transport: the Web Worker that makes the sound (engine-worker.js), the ring it shares with the audio worklet, and the messages to and from it.
// It knows nothing of the page: what the worker says goes to the handlers it was given (one per event name), and what it must do is a message to send().
export const CAP = 16384;   // frames in the ring shared with the worklet

export function createEngine({ handlers, fxHalf = true }) {
  let worker = null, ring = null, ready = false, frameBusy = false;
  const state = { fxHalf };

  function onMessage(m) {
    if (m.ev === "ready") ready = true;
    if (m.ev === "frame") frameBusy = false;
    handlers[m.ev]?.(m);
  }
  // false when nothing can run here: no shared memory, so the caller should say why rather than leave a dead panel
  function start() {
    if (!crossOriginIsolated) return false;
    if (!ring) ring = new SharedArrayBuffer(16 + CAP * 8);
    frameBusy = false;   // a worker that was replaced never answers the frame it was asked for
    worker = new Worker("engine-worker.js" + (state.fxHalf ? "?hr=1" : ""));
    worker.onmessage = (e) => onMessage(e.data);
    worker.postMessage({ cmd: "init", sab: ring, cap: CAP });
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
    },
    send: (m) => worker?.postMessage(m),
    // one frame of the panel at a time: a request waits for the answer to the one before
    requestFrame() { if (!frameBusy) { frameBusy = true; worker.postMessage({ cmd: "frame" }); } },
    get ready() { return ready; },
    get fxHalf() { return state.fxHalf; },
    get ring() { return ring; },
    get worker() { return worker; },
  };
}
