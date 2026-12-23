// Plays the blocks the engine worker makes. They come through a port of the worker's own, twelve buffers that go round: a full one comes in, is played, and goes
// back empty, which is how the worker knows to fill it again. So nothing is made or thrown away on the audio thread, and no memory is shared.
class SoundPlayer extends AudioWorkletProcessor {
  constructor() {
    super();
    this.full = [];
    this.engine = null;
    this.dry = 0; this.told = 0; this.since = 0;   // times it ran dry, how many the page has heard of, and process calls since it heard
    this.port.onmessage = (e) => {   // an engine, new or in the last one's place
      this.engine?.close();
      this.full = [];
      this.playing = false;
      this.engine = e.data;
      this.engine.onmessage = (b) => { this.full.push(b.data); this.playing = true; };
    };
  }
  process(inputs, [out]) {
    const block = this.full.shift();
    if (block) {
      const both = new Float32Array(block), n = out[0].length;   // (left, then right)
      out[0].set(both.subarray(0, n));
      out[1].set(both.subarray(n));
      this.engine.postMessage(block, [block]);
    } else if (this.playing) this.dry++;   // (before its first block an engine is loading, not late)
    if (++this.since > 344 && this.dry !== this.told) { this.since = 0; this.port.postMessage(this.told = this.dry); }   // (at most once a second)
    return true;
  }
}
registerProcessor("sound-player", SoundPlayer);
