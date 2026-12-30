// What the player makes, kept in this browser (IndexedDB, a file a row): loaded by engine-worker.js, which owns the instrument. The names are
// WebServices::changed's in web/src/web_api.cpp. One page writes at a time: a second one plays, and says that what is made there is not kept.
const Keep = (() => {
  const FIRST = ["REC/", "PRS/"], THEN = ["KIT/", "MIDI.TXT", "FINDS.TXT", "KNOCK.TXT", "CABLES.TXT", "SONG", "LEFT", "PREV", "WORK"];   // the order wb_keep_give wants, before and after wb_presets_ready
  const LEFT = "WORK", LEFT_UNREAD = "UNREAD/WORK";
  const NAME = /^((?:SONG|LEFT|PREV)\d\d|WORK|UNREAD\/WORK|MIDI\.TXT|FINDS\.TXT|KNOCK\.TXT|CABLES\.TXT|(REC|PRS|KIT)\/[^/]{1,64})$/;
  const files = new Map();     // as given at the start
  const pending = new Map();   // on its way to the storage
  let db = null, writing = null, closed = false;

  const asked = (r) => new Promise((yes, no) => { r.onsuccess = () => yes(r.result); r.onerror = () => no(r.error); });
  const done = (t) => new Promise((yes, no) => { t.oncomplete = () => yes(); t.onerror = t.onabort = () => no(t.error); });

  async function stored() {
    if (!db) return [];
    const s = db.transaction("files").objectStore("files");
    const [names, bytes] = await Promise.all([asked(s.getAllKeys()), asked(s.getAll())]);
    return names.map((n, i) => [n, bytes[i]]);
  }

  // Why nothing can be kept, or "" when it can. The files there are read either way.
  async function open() {
    const mine = !navigator.locks ? true : await new Promise((yes) => {
      // (held until this worker ends; a page that is loaded again waits a moment for the one it replaces)
      navigator.locks.request("folly-files", { signal: AbortSignal.timeout(1000) }, () => { yes(true); return new Promise(() => {}); }).catch(() => yes(false));
    });
    try {
      const r = indexedDB.open("folly", 1);
      r.onupgradeneeded = () => r.result.createObjectStore("files");
      db = await asked(r);
      for (const [name, bytes] of await stored()) files.set(name, bytes);
    } catch (e) {
      db = null;
      return "browser";
    }
    if (!mine) closed = true;
    return mine ? "" : "tab";
  }
  const give = (kinds, fn) => { for (const kind of kinds) for (const [name, bytes] of files) if (name.startsWith(kind)) fn(name, bytes); };

  const put = (name, bytes) => { pending.set(name, bytes); };   // (where nothing can be written it waits here, and a copy has it)
  // Writes what is pending, all of it or none. True when something was written. A failed write stays pending and is tried with the next.
  async function flush() {
    while (writing) await writing;
    if (!pending.size || closed || !db) return false;
    const now = new Map(pending);
    pending.clear();
    const t = db.transaction("files", "readwrite"), s = t.objectStore("files");
    for (const [name, bytes] of now) {
      if (bytes.length || name.startsWith("PRS/")) s.put(bytes, name);   // (a preset of the library's that was deleted stays deleted)
      else s.delete(name);
    }
    writing = done(t);
    try { await writing; } catch (e) {
      for (const [name, bytes] of now) if (!pending.has(name)) pending.set(name, bytes);
      throw e;
    } finally { writing = null; }
    return true;
  }

  // ---- a copy: every file in one, to put away or to take to another browser. "FOLLY COPY 1\n", then for each file its name's length (u8), its name, its
  // size (u32) and its bytes, then a 0. Read whole and checked before anything is replaced.
  const HEAD = new TextEncoder().encode("FOLLY COPY 1\n");
  async function copyOut() {
    await flush().catch(() => {});
    const all = new Map(await stored());
    for (const [name, bytes] of pending) all.set(name, bytes);
    const parts = [HEAD];
    for (const [file, bytes] of all) {
      if (!bytes.length && !file.startsWith("PRS/")) continue;
      const name = new TextEncoder().encode(file), head = new Uint8Array(1 + name.length + 4);
      head[0] = name.length;
      head.set(name, 1);
      new DataView(head.buffer).setUint32(1 + name.length, bytes.length, true);
      parts.push(head, bytes);
    }
    parts.push(new Uint8Array(1));
    return new Blob(parts, { type: "application/octet-stream" });
  }
  function readCopy(buf) {
    const b = new Uint8Array(buf), view = new DataView(buf), out = new Map();
    let at = HEAD.length;
    if (b.length <= at || HEAD.some((c, i) => b[i] !== c)) throw new Error("not a copy");
    for (;;) {
      if (at >= b.length) throw new Error("cut short");
      const n = b[at++];
      if (!n) break;
      if (at + n + 4 > b.length) throw new Error("cut short");
      const name = new TextDecoder().decode(b.subarray(at, at + n)), size = view.getUint32(at + n, true);
      at += n + 4;
      if (at + size > b.length) throw new Error("cut short");
      if (!NAME.test(name)) throw new Error("not a copy");
      out.set(name, b.slice(at, at + size));
      at += size;
    }
    if (at !== b.length) throw new Error("not a copy");
    return out;
  }
  // The copy's files in place of what is here, in one go; nothing is written after it (the page starts again)
  async function copyIn(buf) {
    const now = readCopy(buf);
    if (closed || !db) throw new Error("nothing is kept here");
    while (writing) await writing.catch(() => {});
    pending.clear();
    const t = db.transaction("files", "readwrite"), s = t.objectStore("files");
    s.clear();
    for (const [name, bytes] of now) s.put(bytes, name);
    await done(t);
    closed = true;
  }
  return {
    open, put, flush, copyOut, copyIn,
    giveFirst: (fn) => give(FIRST, fn),
    giveRest: (fn) => give(THEN, fn),
    // the song as it was left does not read (a newer Folly's, or damaged): it is put aside before the next one is written in its place
    setAside() { if (files.has(LEFT)) put(LEFT_UNREAD, files.get(LEFT)); },
  };
})();
