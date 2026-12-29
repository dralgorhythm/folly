// The signal flow under the page's numbers: a plain block diagram, across for a computer and down for a phone. The order is the audio path's: audio/EngineLanes.cpp
// and engines/Colour.cpp (a lane's sound), fx/FxSection.cpp block() (a lane's effects to the mix), audio/Instrument.cpp render() (the limiter), audio/Recorder.cpp
// block() (the line input); audio/Instrument.cpp hearStrip() (what LIVE plays). Change one of those orders and change it here, in both drawings.
// The thick wire is the sound's main way; a thin one is a send, a return or a way round; a dashed one is notes and control.
const HEAD = { main: [11, 5.5], side: [8, 4], ctl: [7, 3.5] };
class Plan {
  constructor(w, h) { this.w = w; this.h = h; this.under = []; this.over = []; }
  // a frame round what belongs together, with `more` of the same behind it
  frame(y, w, h, name, x, more = 0) {
    for (let i = more; i >= 0; --i) this.under.push(`<rect class="fr" x="${1 + i * 4}" y="${y + i * 4}" width="${w}" height="${h}"/>`);
    this.over.push(`<text class="nm" x="${x}" y="${y + 23}">${name}</text>`);
  }
  word(x, y, t, at = "start", kind = "") { this.over.push(`<text${kind && ` class="${kind}"`} x="${x}" y="${y}" text-anchor="${at}">${t}</text>`); }
  box(x, y, w, h, ...lines) {
    this.over.push(`<rect class="bx" x="${x}" y="${y}" width="${w}" height="${h}"/>`);
    lines.forEach((l, i) => this.word(x + w / 2, y + h / 2 + 5 - (lines.length - 1) * 9 + i * 18, l, "middle"));
  }
  // stages in a row, in the order the sound meets them
  strip(x, y, h, cells) {
    let at = x;
    this.over.push(`<rect class="bx" x="${x}" y="${y}" width="${cells.reduce((s, c) => s + c[1], 0)}" height="${h}"/>`);
    cells.forEach(([t, w], i) => { if (i) this.over.push(`<path class="dv" d="M${at} ${y}v${h}"/>`); this.word(at + w / 2, y + h / 2 + 5, t, "middle"); at += w; });
  }
  curve(x, y) { this.over.push(`<path class="w" d="M${x} ${y + 3}h16c6 0 8 1 10 5l5 9"/>`); }
  // a level: a triangle whose tip points the way the sound goes
  gain(x, y, l, h, way) { this.over.push(`<path class="bx" d="${way === "right" ? `M${x} ${y - h / 2}v${h}l${l} ${-h / 2}z` : `M${x - h / 2} ${y}h${h}l${-h / 2} ${l}z`}"/>`); }
  // a wire through points; its head is at the last one, unless it only joins another
  wire(points, kind = "side", head = true) {
    const [[a, b], [x, y]] = points.slice(-2), dx = Math.sign(x - a), dy = Math.sign(y - b), [l, s] = HEAD[kind], side = (k) => `${x - dx * l - dy * s * k} ${y - dy * l + dx * s * k}`;
    const line = head ? [...points.slice(0, -1), [x - dx * 4, y - dy * 4]] : points;
    this.under.push(`<path class="w ${kind}" d="M${line.map((p) => p.join(" ")).join("L")}"/>${head ? `<path class="hd ${kind}" d="M${x} ${y}L${side(1)}L${side(-1)}z"/>` : ""}`);
  }
  sum(x, y) { this.over.push(`<circle class="bx" cx="${x}" cy="${y}" r="9"/><path class="w" d="M${x - 5} ${y}h10M${x} ${y - 5}v10"/>`); }
  dot(x, y, r = 4) { this.over.push(`<circle class="dt" cx="${x}" cy="${y}" r="${r}"/>`); }
  ring(x, y, r = 6) { this.over.push(`<circle class="bx" cx="${x}" cy="${y}" r="${r}"/>`); }
  svg(name) { return `<svg class="${name}" viewBox="0 0 ${this.w} ${this.h}" aria-hidden="true">${this.under.join("")}${this.over.join("")}</svg>`; }
}
const GRIT = [["Drive", 46], ["Bits", 38], ["Rate", 40]], TONE = [["Low cut", 58], ["EQ", 42], ["Comp", 50], ["Width", 50]], MIX = [["Low cut", 58], ["Mono low", 70], ...TONE.slice(1)];

function across() {
  const p = new Plan(1032, 440), M = 116, N = 300, T = M - 23, U = N - 23;
  p.frame(1, 1022, 200, "Lane \u00d7 10", 14, 2);
  p.frame(243, 1030, 196, "The whole mix", 66);
  // what plays the lane
  [["Steps, phrase", 84], ["World", M], ["Keys, MIDI", 148]].forEach(([t, y]) => { p.word(104, y + 5, t, "end", "ct"); p.wire([[110, y], [122, y]], "ctl", false); });
  p.wire([[122, 84], [122, 148]], "ctl", false); p.wire([[122, M], [146, M]], "ctl");
  // the lane's sound
  p.word(195, 56, "Line in", "middle"); p.ring(195, 68); p.wire([[195, 74], [195, T]]);
  p.box(146, T, 98, 46, "Engine", "or sampler"); p.wire([[244, M], [262, M]], "main");
  p.box(262, T, 64, 46); p.curve(278, T + 6); p.word(294, T + 38, "Filter", "middle"); p.wire([[326, M], [344, M]], "main");
  p.strip(344, T, 46, GRIT); p.wire([[468, M], [486, M]], "main");
  p.strip(486, T, 46, [["1", 34], ["2", 34], ["3", 34]]); p.word(537, 85, "Effects", "middle"); p.wire([[588, M], [602, M]], "main");
  p.strip(602, T, 46, TONE); p.wire([[802, M], [818, M]], "main");
  p.gain(818, M, 28, 32, "right"); p.word(850, 103, "Pan, level");
  p.word(831, 56, "Pump (sidechain)", "middle", "ct"); p.wire([[831, 62], [831, 107]], "ctl");
  p.word(14, 189, "Movers", "start", "ct"); p.wire([[66, 184], [936, 184]], "ctl", false);
  for (const [x, y] of [[195, 139], [294, 139], [503, 139], [537, 139], [571, 139], [631, 139], [681, 139], [727, 139], [777, 139], [831, 125]]) p.wire([[x, 184], [x, y]], "ctl");
  // three ways to the mix: the sends leave after the level
  p.wire([[846, M], [1010, M], [1010, 236], [50, 236], [50, N], [221, N]], "main");
  for (const [x, y, to, end, t] of [[890, 218, 18, 403, "Send B"], [954, 227, 34, 353, "Send A"]]) {
    p.dot(x, M); p.wire([[x, M], [x, y], [to, y], [to, end], [88, end]]);
    p.gain(x, 146, 14, 16, "down"); p.word(x + 7, 138, t); p.wire([[x - 18, 184], [x - 18, 153], [x - 5, 153]], "ctl");
  }
  // the mix
  p.box(88, 338, 104, 30, "A: delay"); p.box(88, 388, 104, 30, "B: reverb"); p.wire([[140, 368], [140, 388]]);
  p.wire([[192, 353], [214, 353], [214, N + 9]]); p.wire([[192, 403], [246, 403], [246, N + 9]]);
  p.sum(214, N); p.wire([[223, N], [237, N]], "main"); p.sum(246, N); p.wire([[255, N], [282, N]], "main");
  p.dot(265, N); p.wire([[265, N], [265, 264], [412, 264], [412, N - 9]]); p.word(339, 259, "lows can go round", "middle");
  p.box(282, U, 108, 46, "Filter, repeat", "or tape"); p.wire([[390, N], [403, N]], "main"); p.sum(412, N); p.wire([[421, N], [438, N]], "main");
  p.strip(438, U, 46, GRIT); p.wire([[562, N], [576, N]], "main");
  p.strip(576, U, 46, MIX); p.wire([[846, N], [860, N]], "main");
  p.gain(860, N, 24, 30, "right"); p.word(870, 268, "Main level", "middle"); p.wire([[884, N], [898, N]], "main");
  p.box(898, N - 16, 56, 32, "Limiter"); p.wire([[954, N], [968, N]], "main"); p.wire([[986, N], [1009, N]], "main", false);
  p.word(326, 361, "Movers", "end", "ct"); p.wire([[332, 356], [821, 356]], "ctl", false);
  for (const x of [336, 725, 821]) p.wire([[x, 356], [x, U + 46]], "ctl");
  // the ways in and out
  p.sum(977, N); p.dot(995, N); p.ring(1009, N); p.word(1009, 283, "Out", "middle");
  p.ring(905, 344); p.word(905, 370, "Line in", "middle"); p.wire([[911, 344], [977, 344], [977, N + 9]]); p.dot(977, 344, 3);
  p.wire([[977, 344], [977, 363]], "side", false); p.wire([[995, N], [995, 363]], "side", false);
  p.wire([[986, 384], [994, 368]], "side", false); p.ring(977, 366, 3); p.ring(995, 366, 3); p.wire([[986, 384], [986, 400]]); p.dot(986, 384, 3);
  p.box(948, 400, 76, 30, "Recorder");
  return p.svg("wide");
}

function down() {
  const p = new Plan(340, 1054), C = 150, X = 70, W = 160;
  p.frame(1, 330, 446, "Lane \u00d7 10", 14, 2);
  p.frame(511, 338, 542, "The whole mix", 14);
  [["Steps, phrase", 60], ["World", C], ["Keys, MIDI", 228]].forEach(([t, x]) => { p.word(x, 56, t, "middle", "ct"); p.wire([[x, 62], [x, 74]], "ctl", false); });
  p.wire([[60, 74], [228, 74]], "ctl", false); p.wire([[C, 74], [C, 96]], "ctl");
  p.word(14, 98, "Line in"); p.ring(28, 112); p.wire([[34, 112], [X, 112]]);
  p.box(X, 96, W, 32, "Engine or sampler"); p.wire([[C, 128], [C, 146]], "main");
  p.box(X, 146, W, 32); p.curve(96, 154); p.word(166, 167, "Filter", "middle"); p.wire([[C, 178], [C, 196]], "main");
  p.strip(88, 196, 32, GRIT); p.wire([[C, 228], [C, 246]], "main");
  p.word(90, 267, "Effects", "end"); p.strip(99, 246, 32, [["1", 34], ["2", 34], ["3", 34]]); p.wire([[C, 278], [C, 296]], "main");
  p.strip(50, 296, 32, TONE); p.wire([[C, 328], [C, 352]], "main");
  p.gain(C, 352, 26, 32, "down"); p.word(172, 352, "Pan, level");
  p.word(14, 361, "Pump", "start", "ct"); p.word(14, 379, "(sidechain)", "start", "ct"); p.wire([[54, 356], [135, 356]], "ctl");
  p.word(326, 56, "Movers", "end", "ct"); p.wire([[295, 62], [295, 400]], "ctl"); p.wire([[295, 390], [269, 390], [269, 426]], "ctl");
  for (const [x, y] of [[230, 112], [230, 162], [201, 262], [250, 312], [160, 362]]) p.wire([[295, y], [x, y]], "ctl");
  // three ways to the mix: the sends leave after the level
  p.wire([[C, 378], [C, 569]], "main");
  for (const [y, to, end, t] of [[408, 326, 634, "Send B"], [434, 314, 578, "Send A"]]) {
    p.dot(C, y); p.wire([[C, y], [to, y], [to, end], [296, end]]);
    p.gain(y === 408 ? 288 : 262, y, 14, 16, "right"); p.word(166, y - 5, t);
  }
  // the mix
  p.box(188, 562, 108, 32, "A: delay"); p.box(188, 618, 108, 32, "B: reverb"); p.wire([[242, 594], [242, 618]]);
  p.sum(C, 578); p.wire([[188, 578], [159, 578]]); p.wire([[C, 587], [C, 625]], "main"); p.sum(C, 634); p.wire([[188, 634], [159, 634]]);
  p.wire([[C, 643], [C, 678]], "main"); p.dot(C, 659);
  p.wire([[C, 659], [54, 659], [54, 728], [141, 728]]); p.word(46, 684, "lows", "end"); p.word(46, 702, "can go", "end"); p.word(46, 720, "round", "end");
  p.box(X, 678, W, 32, "Filter, repeat or tape"); p.wire([[C, 710], [C, 719]], "side", false); p.wire([[C, 700], [C, 719]], "main", false); p.sum(C, 728);
  p.wire([[C, 737], [C, 754]], "main"); p.strip(88, 754, 32, GRIT); p.wire([[C, 786], [C, 814]], "main");
  p.strip(15, 814, 32, MIX); p.wire([[C, 846], [C, 866]], "main");
  p.word(328, 676, "Movers", "end", "ct"); p.wire([[312, 682], [312, 800], [164, 800]], "ctl", false); p.wire([[312, 694], [230, 694]], "ctl");
  for (const x of [164, 260]) p.wire([[x, 800], [x, 814]], "ctl");
  p.gain(C, 866, 24, 30, "down"); p.word(172, 882, "Main level"); p.wire([[C, 890], [C, 908]], "main");
  p.box(110, 908, 80, 30, "Limiter"); p.wire([[C, 938], [C, 953]], "main"); p.wire([[C, 971], [C, 1034]], "main", false);
  // the ways in and out
  p.sum(C, 962); p.dot(C, 988); p.ring(C, 1034); p.word(164, 1039, "Out");
  p.ring(28, 962); p.word(16, 946, "Line in"); p.wire([[34, 962], [141, 962]]); p.dot(52, 962, 3);
  p.wire([[52, 962], [52, 985]], "side", false); p.wire([[C, 988], [81, 988]], "side", false);
  p.wire([[65, 1004], [76, 990]], "side", false); p.ring(52, 988, 3); p.ring(78, 988, 3); p.wire([[65, 1004], [65, 1018]]); p.dot(65, 1004, 3);
  p.box(16, 1018, 98, 30, "Recorder");
  return p.svg("tall");
}

export const flow = () => across() + down();
