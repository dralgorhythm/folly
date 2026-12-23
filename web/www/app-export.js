// What EXPORT made goes to the computer: one file as it is, several as a zip (the browser would stop a run of downloads).
const CRC = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
const crc32 = (bytes) => { let c = 0xFFFFFFFF; for (const b of bytes) c = CRC[(c ^ b) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
// Files in one .zip, stored as they are
function zip(files) {
  const le16 = (v) => [v & 255, (v >> 8) & 255], le32 = (v) => [v & 255, (v >>> 8) & 255, (v >>> 16) & 255, (v >>> 24) & 255], parts = [], dir = [];
  let at = 0;
  for (const { name, bytes } of files) {
    const n = Array.from(new TextEncoder().encode(name)), crc = le32(crc32(bytes)), size = le32(bytes.length);
    const common = [...le16(20), 0, 0, 0, 0, 0, 0, 0x21, 0, ...crc, ...size, ...size, ...le16(n.length), 0, 0];   // version, flags, stored, time, a date of 1980-01-01
    const head = [0x50, 0x4B, 3, 4, ...common, ...n];
    dir.push([0x50, 0x4B, 1, 2, ...le16(20), ...common, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, ...le32(at), ...n]);
    parts.push(Uint8Array.from(head), bytes);
    at += head.length + bytes.length;
  }
  const d = Uint8Array.from(dir.flat());
  const end = Uint8Array.from([0x50, 0x4B, 5, 6, 0, 0, 0, 0, ...le16(files.length), ...le16(files.length), ...le32(d.length), ...le32(at), 0, 0]);
  return new Blob([...parts, d, end]);
}
export function download(blob, name) {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
}
export function createExporter() {
  const done = [];   // {name, size} of every file handed over, in order
  return {
    save(files) {
      done.push(...files.map((f) => ({ name: f.name, size: f.bytes.length })));
      const single = files.length === 1, bytes = single ? files[0].bytes : zip(files);
      download(new Blob([bytes], { type: "application/octet-stream" }), single ? files[0].name : "Folly stems.zip");
    },
    get done() { return done; },
  };
}
