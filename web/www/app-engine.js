// The engine transport: the Web Worker that makes the sound (engine-worker.js), the port its sound goes through to the audio worklet, and the messages to and from it.
// It knows nothing of the page: what the worker says goes to the handlers it was given (one per event name), and what it must do is a message to send().

// What the engine needs of the browser: WebAssembly and an audio worklet (which it gives a page that came over https)
export const canRun = () => typeof WebAssembly === "object" && typeof AudioWorkletNode === "function";

export function createEngine({ handlers }) {
  let worker = null, port = null, ready = false, frameBusy = false, shown;

  function onMessage(m) {
    if (m.ev === "ready") ready = true;
    handlers[m.ev]?.(m);
    if (m.ev !== "frame") return;
    shown = m.px;   // (drawn by now: the worker gets it back to fill)
    setTimeout(() => { frameBusy = false; }, 3 * m.took);   // the sound comes first: on a slow machine pictures get a quarter of the worker at most
  }
  // false when nothing can run here (see canRun), so the caller should say why rather than leave a dead panel
  function start() {
    if (!canRun()) return false;
    worker = new Worker("engine-worker.js");
    worker.onmessage = (e) => onMessage(e.data);
    worker.onerror = (e) => { e.preventDefault(); onMessage({ ev: "error", msg: e.message || "the engine's script did not load" }); };   // (its script is missing, or this browser cannot read it)
    const sound = new MessageChannel();   // (straight from the worker to the audio thread: a busy page holds nothing up)
    port = sound.port2;
    worker.postMessage({ cmd: "init", port: sound.port1 }, [sound.port1]);
    return true;
  }
  return {
    start,
    send: (m) => worker?.postMessage(m),
    // one frame of the panel at a time: a request waits for the answer to the one before
    requestFrame() { if (!frameBusy) { frameBusy = true; worker.postMessage({ cmd: "frame", px: shown }, shown ? [shown.buffer] : []); } },
    get ready() { return ready; },
    // the audio thread's end of the sound: taken once the audio runs
    takePort: () => port,
    get worker() { return worker; },
  };
}
