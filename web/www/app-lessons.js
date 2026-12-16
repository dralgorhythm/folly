// What the tutorial asks of the page: a Drumboy as it boots (a new engine worker, so nothing done before can change what a lesson says), and the Presets tab put back after a lesson.
// engine: {restart(), ready}   audio: {ignoreUnderruns()}   player: {stopAll(tell), cancel()}
export function createLessons({ engine, audio, player }) {
  let pending = null, dirty = false;   // pending: what waits for the new engine's "ready"; dirty: a lesson's Drumboy is running, not the page's own
  return {
    fresh() {
      return new Promise((done) => {
        player.stopAll(false); player.cancel(); pending = done; dirty = true;
        engine.restart();
        audio.ignoreUnderruns(64);   // (the swap itself: nothing is wrong)
      });
    },
    // the engine said "ready": the function that waits for it (once), or null
    takeReady() { const go = pending; pending = null; return go; },
    // true once after a lesson, when the engine is up again: the Presets tab must put its own engine and preset back
    takeRestore() { if (!dirty || !engine.ready) return false; dirty = false; return true; },
  };
}
