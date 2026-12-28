// Stops a headless Chrome and removes its profile folder, for site.mjs and tools/make_manual.mjs.
import fs from "node:fs";

export async function closeChrome(chrome, folder) {
  if (chrome.exitCode === null && chrome.signalCode === null) {
    const gone = new Promise((r) => chrome.once("exit", r));
    const slow = setTimeout(() => chrome.kill("SIGKILL"), 5000);
    chrome.kill();
    await gone;
    clearTimeout(slow);
  }
  // Chrome's network process writes one more file after Chrome has gone, and rmSync's own retries don't list the folder again
  for (let k = 0; k < 10; ++k) {
    try { fs.rmSync(folder, { recursive: true, force: true }); return; } catch { await new Promise((r) => setTimeout(r, 200)); }
  }
  console.log("left behind: " + folder);   // says nothing about the pages: no reason to fail
}
