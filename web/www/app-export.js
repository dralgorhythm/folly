// What EXPORT made goes to the computer: one file as it is, several as a zip (the browser would stop a run of downloads).
export function createExporter({ zip }) {
  const done = [];   // {name, size} of every file handed over, in order
  return {
    save(files) {
      done.push(...files.map((f) => ({ name: f.name, size: f.bytes.length })));
      const single = files.length === 1, bytes = single ? files[0].bytes : zip(files);
      const a = document.createElement("a");
      a.href = URL.createObjectURL(new Blob([bytes], { type: "application/octet-stream" }));
      a.download = single ? files[0].name : "Nemesis stems.zip";
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 60000);
    },
    get done() { return done; },
  };
}
