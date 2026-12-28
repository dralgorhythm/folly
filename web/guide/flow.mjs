// The signal flow under the page's numbers: a plain block diagram, across for a computer and down for a phone. The order is the audio path's: audio/EngineLanes.cpp
// and engines/Colour.cpp (a lane's sound), fx/FxSection.cpp block() (a lane's effects to the mix), audio/Instrument.cpp render() (the limiter), audio/Recorder.cpp
// block() (the line input). Change one of those orders and change it here, in both drawings.
class Plan {
  constructor(w, h) { this.w = w; this.h = h; this.under = []; this.over = []; }
  // a frame round what belongs together
  frame(y, h, name, x = 14) { this.under.push(`<rect class="fr" x="1" y="${y}" width="${this.w - 2}" height="${h}"/>`); this.over.push(`<text class="nm" x="${x}" y="${y + 23}">${name}</text>`); }
  box(x, y, w, h, ...lines) {
    const top = y + h / 2 + 5 - (lines.length - 1) * 9;
    this.over.push(`<rect class="bx" x="${x}" y="${y}" width="${w}" height="${h}"/>${lines.map((l, i) => `<text x="${x + w / 2}" y="${top + i * 18}" text-anchor="middle">${l}</text>`).join("")}`);
  }
  // a wire through points; its head is at the last one, unless it only joins another
  wire(points, { control, head = true } = {}) {
    const [[a, b], [x, y]] = points.slice(-2), dx = Math.sign(x - a), dy = Math.sign(y - b), side = (s) => `${x - dx * 8 - dy * 4 * s} ${y - dy * 8 + dx * 4 * s}`;
    this.under.push(`<path class="w${control ? " ct" : ""}" d="M${points.map((p) => p.join(" ")).join("L")}"/>${head ? `<path class="hd${control ? " ct" : ""}" d="M${x} ${y}L${side(1)}L${side(-1)}z"/>` : ""}`);
  }
  sum(x, y) { this.over.push(`<circle class="bx" cx="${x}" cy="${y}" r="9"/><path class="w" d="M${x - 5} ${y}h10M${x} ${y - 5}v10"/>`); }
  dot(x, y) { this.over.push(`<circle class="dt" cx="${x}" cy="${y}" r="3"/>`); }
  word(x, y, t, at = "start") { this.over.push(`<text class="sm" x="${x}" y="${y}" text-anchor="${at}">${t}</text>`); }
  svg(name) { return `<svg class="${name}" viewBox="0 0 ${this.w} ${this.h}" aria-hidden="true">${this.under.join("")}${this.over.join("")}</svg>`; }
}
const control = { control: true }, join = { head: false };

function across() {
  const p = new Plan(1032, 440), M = 116, N = 366;
  p.frame(1, 208, "Each of the ten lanes");
  p.frame(243, 196, "The whole mix", 46);
  // what plays the lane
  [["Steps", 46], ["World", 101], ["Keys, MIDI", 156]].forEach(([t, y]) => p.box(16, y, 92, 30, t));
  p.wire([[108, 61], [134, 61], [134, 171], [108, 171]], { ...control, ...join });
  p.wire([[108, M], [158, M]], control);
  // the lane's sound
  const lane = [[158, 92, "Engine", "or sampler"], [274, 66, "Filter"], [364, 92, "Drive,", "bits, rate"], [480, 56, "Effect", "1"], [560, 56, "Effect", "2"], [640, 56, "Effect", "3"], [720, 104, "Low cut, EQ,", "comp, width"], [848, 72, "Pan,", "level"]];
  lane.forEach(([x, w, ...t], i) => { p.box(x, M - 23, w, 46, ...t); if (i) p.wire([[lane[i - 1][0] + lane[i - 1][1], M], [x, M]]); });
  p.box(848, 38, 72, 28, "Pump");
  p.wire([[884, 66], [884, M - 23]], control);
  p.box(364, 166, 92, 28, "Movers");
  p.wire([[364, 180], [204, 180], [204, M + 23]], control);
  p.wire([[307, 180], [307, M + 23]], control);
  p.wire([[456, 180], [884, 180], [884, M + 23]], control);
  for (const x of [508, 588, 668, 772]) p.wire([[x, 180], [x, M + 23]], control);
  // round to the mix
  p.wire([[920, M], [1006, M], [1006, 226], [30, 226], [30, N], [101, N]]);
  p.word(998, 220, "all ten lanes", "end");
  p.box(66, 292, 88, 46, "Effect A:", "delay");
  p.box(192, 292, 88, 46, "Effect B:", "reverb");
  p.dot(30, 315); p.wire([[30, 315], [66, 315]]);
  p.dot(30, 279); p.wire([[30, 279], [236, 279], [236, 292]]);
  p.wire([[154, 315], [192, 315]]);
  p.wire([[110, 338], [110, N - 9]]); p.wire([[236, 338], [236, N - 9]]);
  p.sum(110, N); p.sum(236, N);
  p.wire([[119, N], [227, N]]);
  const mix = [[290, 104, "Filter, repeat", "or tape"], [424, 86, "Drive,", "bits, rate"], [530, 104, "Low cut,", "mono low, EQ"], [654, 58, "Comp"], [732, 58, "Width"], [810, 86, "Main level,", "limiter"]];
  mix.forEach(([x, w, ...t], i) => { p.box(x, N - 23, w, 46, ...t); p.wire([[i ? mix[i - 1][0] + mix[i - 1][1] : 245, N], [x, N]]); });
  p.dot(268, N); p.wire([[268, N], [268, 410], [409, 410], [409, N]], join); p.dot(409, N);
  p.word(338, 428, "keep low", "middle");
  p.wire([[896, N], [915, N]]); p.sum(924, N);
  p.box(974, N - 16, 44, 32, "Out"); p.wire([[933, N], [974, N]]);
  p.box(810, 272, 72, 30, "Line in"); p.box(942, 272, 76, 30, "Recorder");
  p.wire([[882, 287], [942, 287]]); p.dot(924, 287); p.wire([[924, 287], [924, N - 9]]);
  p.dot(954, N); p.wire([[954, N], [954, 302]]);
  return p.svg("wide");
}

function down() {
  const p = new Plan(340, 1044), C = 150, L = 70, W = 160;
  p.frame(1, 454, "Each of the ten lanes");
  p.frame(511, 532, "The whole mix");
  [["Steps", 12, 84], ["World", 108, 84], ["Keys, MIDI", 204, 92]].forEach(([t, x, w]) => p.box(x, 38, w, 30, t));
  p.wire([[54, 68], [54, 82], [250, 82], [250, 68]], { ...control, ...join });
  p.wire([[C, 68], [C, 100]], control);
  const lane = [[100, "Engine or sampler"], [152, "Filter"], [204, "Drive, bits, rate"], [256, ""], [308, "Low cut, EQ,", "comp, width"], [378, "Pan, level"]];
  lane.forEach(([y, ...t], i) => { if (i === 3) return; p.box(L, y, W, t.length > 1 ? 46 : 32, ...t); });
  [["Effect 1", 12], ["2", 106], ["3", 176]].forEach(([t, x], i) => p.box(x + [0, 6, 0][i], 256, [76, 52, 54][i], 32, t));
  p.wire([[C, 132], [C, 152]]); p.wire([[C, 184], [C, 204]]);
  p.wire([[C, 236], [C, 246], [50, 246], [50, 256]]);
  p.wire([[88, 272], [112, 272]]); p.wire([[164, 272], [176, 272]]);
  p.wire([[203, 288], [203, 308]]);
  p.wire([[C, 354], [C, 378]]);
  p.box(8, 380, 48, 28, "Pump"); p.wire([[56, 394], [L, 394]], control);
  p.box(262, 100, 66, 32, "Movers"); p.wire([[262, 116], [L + W, 116]], control);
  p.wire([[295, 132], [295, 394], [L + W, 394]], control);
  for (const [x, y] of [[230, 168], [230, 272], [230, 331]]) p.wire([[295, y], [x, y]], control);
  // to the mix
  p.wire([[C, 410], [C, 440], [306, 440], [306, 668], [159, 668]]);
  p.word(298, 494, "all ten lanes", "end");
  p.box(14, 580, 104, 46, "Effect A:", "delay"); p.box(156, 580, 104, 46, "Effect B:", "reverb");
  p.dot(306, 556); p.wire([[306, 556], [66, 556], [66, 580]]); p.dot(208, 556); p.wire([[208, 556], [208, 580]]);
  p.wire([[118, 603], [156, 603]]);
  p.wire([[66, 626], [66, 668], [141, 668]]); p.wire([[208, 626], [208, 646], [C, 646], [C, 659]]);
  p.sum(C, 668);
  const mix = [[700, "Filter, repeat or tape"], [752, "Drive, bits, rate"], [796, "Low cut, mono low, EQ"], [840, "Comp"], [884, "Width"], [928, "Main level, limiter"]];
  mix.forEach(([y, t], i) => { p.box(L, y, W, 30, t); p.wire([[C, i ? mix[i - 1][0] + 30 : 677], [C, y]]); });
  p.dot(C, 687); p.wire([[C, 687], [246, 687], [246, 741], [C, 741]], join); p.dot(C, 741);
  p.word(254, 719, "keep low");
  p.wire([[C, 958], [C, 971]]); p.sum(C, 980);
  p.box(12, 965, 74, 30, "Line in"); p.wire([[86, 980], [141, 980]]);
  p.box(12, 1007, 74, 30, "Recorder"); p.wire([[49, 995], [49, 1007]]);
  p.dot(C, 1022); p.wire([[C, 1022], [86, 1022]]);
  p.box(230, 1007, 98, 30, "Out"); p.wire([[C, 989], [C, 1022], [230, 1022]]);
  return p.svg("tall");
}

export const flow = () => across() + down();
