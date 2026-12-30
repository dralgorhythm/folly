import { Pen, R, J, reseed } from "./pen.mjs";
const D = {},
  TAU = 6.2832;
// bare: for the readme's front picture (web/tools/make_readme_pictures.py), with no names, an empty screen, and the lane keys lit or not
D.hero = ({ bare, lit } = {}) => {
  reseed(5);
  const p = new Pen(350, 354),
    X = 16,
    Y = 122,
    K = 318 / 272,
    q = (x, y) => [X + x * K, Y + y * K];
  // tea, a spoon, a sprig, a pencil
  p.o.push(`<g transform="${bare ? "translate(62 22) scale(.8)" : "translate(0 -12)"}">`);
  p.blob(292, 46, 40, 38, "#9fb8c4", 0.35);
  p.ring(292, 46, 41, 39);
  p.ring(292, 46, 34, 32, { w: 0.8 });
  p.blob(291, 45, 21, 20, "#b8743a", 0.95);
  p.ring(291, 45, 25, 24, { w: 1.9 });
  p.ring(291, 45, 21, 20, { w: 0.8 });
  p.c([[314, 56], [326, 66], [332, 56], [316, 45]], { w: 1.7 });
  p.c([[279, 38], [285, 32], [294, 31]], { w: 1.5, c: "#fff", op: 0.8 });
  p.line([[196, 84], [240, 57]], { w: 1.4 });
  p.line([[198, 88], [242, 61]], { w: 1.4 });
  p.ring(249, 55, 9, 5.5, { w: 1.4 });
  if (!bare) p.c([[14, 96], [60, 84], [112, 66], [160, 36]], { w: 1.5, c: "#2d6656" });
  for (let i = 0; i < (bare ? 0 : 7); ++i) {
    const t = i / 7,
      x = 30 + t * 122,
      y = 92.5 - t * 24 - t * t * 28,
      l = 24 - i * 1.8;
    for (const s of [-1, 1]) {
      const a = -0.45 + s * 1.0,
        dx = Math.cos(a),
        dy = Math.sin(a),
        n = [-dy, dx],
        tip = [x + dx * l, y + dy * l],
        m = (k, o) => [x + dx * l * k + n[0] * o, y + dy * l * k + n[1] * o];
      p.wash([[x, y], m(0.35, 4), m(0.7, 3.4), tip, m(0.7, -3.4), m(0.35, -4)], "#6fa08c", 0.5);
      p.c([[x, y], m(0.35, 4.4), m(0.7, 3.6), tip], { w: 1.1, c: "#2d6656" });
      p.c([tip, m(0.7, -3.6), m(0.35, -4.4), [x, y]], { w: 1.1, c: "#2d6656" });
    }
  }
  p.o.push("</g>");
  // the instrument
  p.wash([[X + 4, Y + 182], [X + 326, Y + 182], [X + 326, Y + 8], [X + 318, Y + 8], [X + 318, Y + 176], [X + 4, Y + 176]], "#1d2a3a", 0.35);
  p.o.push(`<rect x="${X}" y="${Y}" width="318" height="177" rx="10" fill="#fbfdfd"/>`);
  p.round(X, Y, 318, 177, 10, { w: 2.3 });
  p.round(X + 3.5, Y + 3.5, 311, 170, 8, { w: 0.7 });
  const C = { play: "#d2603a", knob: "#d9a441", page: "#3f7ea6", move: "#8b6aa5", sound: "#4d8a68", hold: "#c24d6b", lane: "#2f8d88" };
  const z = (c, x, y, w, h) => {
    const [a, b] = q(x, y);
    p.rect(a, b, w * K, h * K, c, 0.42);
  };
  z(C.play, 14, 9, 55, 19);
  z(C.page, 204, 9, 55, 19);
  z(C.move, 14, 37, 55, 55);
  z(C.sound, 204, 37, 55, 55);
  z(C.hold, 14, 99, 55, 19);
  z(C.lane, 49, 126, 173, 19);
  z(C.knob, 85, 7, 103, 20);
  z(C.knob, 85, 100, 103, 20);
  const cap = (x, y) => {
    const [a, b] = q(x, y);
    p.round(a - 8.8, b - 8.8, 17.6, 17.6, 3, { w: 1.2, wob: 0.4 });
  };
  for (const y of [18.5, 46, 63.5, 81, 108.5]) for (const x of [23.6, 41.2, 58.8, 213.2, 230.8, 248.4]) cap(x, y);
  for (let i = 0; i < 10; ++i) cap(58.6 + i * 17.2, 135);
  cap(23.6, 135);
  cap(248.4, 135);
  if (lit) for (let i = 0; i < 10; ++i) p.dot(...q(58.6 + i * 17.2, 135), 6, "#f3cf63");
  for (const y of [17, 110])
    for (const x of [95.5, 122.5, 149.5, 176.5]) {
      const [a, b] = q(x, y),
        t = -1.57 + J(1.5);
      p.dot(a, b, 10, "#fbfdfd");
      p.ring(a, b, 10.8, 10.8, { w: 1.4 });
      p.ring(a, b, 7, 7, { w: 0.9 });
      p.line([[a, b], [a + Math.cos(t) * 7, b + Math.sin(t) * 7]], { w: 1.8 });
    }
  {
    const [a, b] = q(80.6, 32.4),
      w = 110.8 * K,
      h = 62.3 * K;
    p.rect(a, b, w, h, "#27465e", 0.95);
    p.box(a, b, w, h, { w: 1.8 });
    if (bare) return p.svg("hero", "");
    p.wash(
      [
        [a + 3, b + h * 0.72],
        [a + w * 0.25, b + h * 0.6],
        [a + w * 0.55, b + h * 0.74],
        [a + w * 0.8, b + h * 0.62],
        [a + w - 3, b + h * 0.7],
        [a + w - 3, b + h - 4],
        [a + 3, b + h - 4],
      ],
      "#4d8a68",
      0.9,
    );
    p.dot(a + w * 0.8, b + h * 0.24, 7, "#f4eed2");
    for (const [x, y] of [[0.15, 0.3], [0.3, 0.5], [0.42, 0.22], [0.55, 0.46], [0.68, 0.6], [0.9, 0.55], [0.24, 0.72]]) {
      p.dot(a + w * x, b + h * y, 5.5, "#f3cf63", 0.3);
      p.dot(a + w * x, b + h * y, 2.3, "#f6dc85");
    }
  }
  // names, with a line to each
  const n = (s, x, y, a, path, c) => {
    p.t(x, y, s, { a, z: 16.5 });
    p.c(path, { w: 1.3, c });
    p.dot(...path.at(-1), 2.6, c);
  };
  n("play, record", 14, 114, "start", [[58, 119], [62, 127], [63.5, 139]], C.play);
  n("eight knobs", 116, 114, "start", [[162, 119], [163, 124], [160, 136]], C.knob);
  n("songs, sounds, mix", 346, 110, "end", [[292, 115], [290, 124], [286, 139]], C.page);
  n("move, edit", 4, 322, "start", [[14, 306], [7, 270], [12, 206], [40, 196]], C.move);
  n("hold these", 62, 346, "start", [[92, 330], [90, 308], [66, 290], [64, 253]], C.hold);
  n("ten lanes", 158, 322, "start", [[190, 306], [190, 299], [185, 284]], C.lane);
  n("shape a sound", 346, 346, "end", [[331, 330], [343, 262], [337, 206], [309, 196]], C.sound);
  return p.svg(
    "hero",
    "A pen drawing of the Drumboy Pro beside a cup of tea, its parts named: play and record, eight knobs, songs, sounds and mix, move and edit, keys to hold, ten lanes, and shape a sound",
  );
};
D.how = () => {
  reseed(21);
  const p = new Pen(350, 306),
    c1 = "#d2603a",
    c2 = "#3f7ea6",
    c3 = "#4d8a68";
  p.t(12, 20, "1. something plays it", { z: 18 });
  // finger on a key
  p.round(22, 74, 40, 34, 5, { w: 1.6 });
  p.rect(24, 76, 36, 30, "#2f8d88", 0.4);
  p.c([[66, 34], [56, 46], [44, 66], [38, 80], [43, 86], [52, 80], [64, 64], [78, 50]], { w: 1.8 });
  p.c([[39, 80], [42, 76], [48, 78]], { w: 1 });
  p.line([[30, 66], [24, 60]], { w: 1.3, c: c1 });
  p.line([[27, 73], [18, 71]], { w: 1.3, c: c1 });
  p.t(42, 126, "your finger", { a: "middle", z: 16 });
  // steps
  for (let i = 0; i < 8; ++i) {
    const x = 118 + (i % 4) * 22,
      y = 58 + (i >> 2) * 24;
    if ([0, 3, 6].includes(i)) p.rect(x, y, 17, 17, c1, 0.75);
    p.box(x, y, 17, 17, { w: 1.3, over: 1 });
  }
  p.t(160, 126, "steps you write", { a: "middle", z: 16 });
  // a world in a jar
  p.blob(286, 84, 28, 22, "#27465e", 0.55);
  p.c([[266, 50], [258, 62], [256, 84], [262, 104], [286, 108], [310, 104], [316, 84], [314, 62], [306, 50]], { w: 1.8 });
  p.line([[262, 50], [310, 49]], { w: 1.8 });
  p.line([[264, 43], [308, 42]], { w: 1.8 });
  p.line([[263, 43], [262, 50]]);
  p.line([[309, 42], [310, 50]]);
  for (const [x, y] of [[274, 74], [292, 66], [302, 86], [282, 93]]) {
    p.dot(x, y, 6, "#f3cf63", 0.45);
    p.dot(x, y, 2.6, "#e8b93a");
  }
  p.t(286, 126, "a world", { a: "middle", z: 16 });
  for (const [a, b] of [[42, 120], [160, 165], [286, 212]])
    p.arrow([[a, 134], [(a * 2 + b) / 3, 148], [b, 163]], { w: 1.5 });
  p.t(8, 194, "2. a lane sounds", { z: 18 });
  p.rect(140, 170, 74, 36, "#2f8d88", 0.4);
  p.round(140, 170, 74, 36, 6, { w: 2 });
  p.c(Array.from({ length: 13 }, (_, i) => [148 + i * 4.9, 188 - Math.sin(i * 1.05) * 11 * Math.exp(-i * 0.09)]), { w: 1.8, c: c2 });
  p.t(224, 184, "an engine", { z: 16 });
  p.t(224, 203, "makes it", { z: 16 });
  p.arrow([[177, 212], [178, 224], [177, 238]], { w: 1.5 });
  p.t(12, 258, "3. it goes out", { z: 18 });
  for (let i = 0; i < 6; ++i) {
    const h = 40 * 0.72 ** i,
      x = 190 + i * 24;
    p.rect(x, 292 - h, 9, h, c3, 0.8 - i * 0.1);
    p.line([[x + 4, 292], [x + 4, 292 - h]], { w: 2.2 - i * 0.25 });
  }
  p.line([[180, 293], [334, 292]], { w: 1.2 });
  p.t(12, 279, "through its effects", { z: 16 });
  return p.svg("how", "Something plays a lane: your finger, steps you write, or a world. The lane sounds, from an engine. Then it goes out, through its effects.");
};
const Y = "#f3cf63";
D.fireflies = () => {
  reseed(31);
  const p = new Pen(350, 236),
    off = [0.42, -0.33, 0.08, -0.46, 0.27],
    P = 46;
  for (let r = 0; r < 5; ++r) {
    const y = 58 + r * 27;
    p.line([[52, y], [336, y + J(1)]], { w: 0.7, op: 0.45 }); // the fly
    p.dot(22, y + 1, 9, Y, 0.25);
    p.dot(22, y + 1, 4.2, Y);
    p.line([[22, y + 1], [40, y - 1]], { w: 4, wob: 0.2 });
    p.dot(42, y - 1, 2.8);
    p.line([[43, y - 3], [48, y - 7]], { w: 0.9 });
    p.c([[33, y - 1], [24, y - 9], [19, y - 9], [31, y]], { w: 1 });
    p.c([[35, y - 1], [31, y - 12], [27, y - 13], [34, y - 1]], { w: 1 });
    for (let n = 0; n < 6; ++n) {
      const k = Math.max(0, 1 - n / 3.7),
        x = 82 + n * P + off[r] * P * k;
      p.dot(x, y, 9, Y, 0.28);
      p.dot(x, y, 4.6, Y);
      if (k < 0.2)
        for (let a = 0; a < 6; ++a)
          p.line([[x + Math.cos(a * 1.05) * 7, y + Math.sin(a * 1.05) * 7], [x + Math.cos(a * 1.05) * 11, y + Math.sin(a * 1.05) * 11]], { w: 1, c: Y });
    }
  }
  for (const x of [266, 312])
    p.line([[x, 40], [x, 182]], { w: 0.8, op: 0.5 });
  p.brace(266, 34, 312, 34, 6);
  p.k(346, 24, "RATE", "how often", { a: "end" });
  p.brace(63, 34, 102, 34, 6);
  p.k(4, 24, "DETUNE", "how far apart");
  p.brace(9, 172, 9, 48, -5);
  p.k(6, 200, "COUNT");
  p.arrow([[92, 201], [170, 208], [262, 200]], { w: 1.8, c: Y });
  p.k(84, 226, "COUPLING", "pulls them into time");
  return p.svg(
    "sk",
    "Five fireflies, each with a row of blinks. On the left the blinks are scattered, on the right they line up. Rate is how often, detune how far apart, coupling pulls them into time, count is how many.",
  );
};
D.aftershock = () => {
  reseed(41);
  const p = new Pen(350, 236),
    top = (x) => 52 + (x - 60) * 0.17,
    bot = (x) => 176 - (x - 60) * 0.17;
  p.blob(30, 114, 19, 21, "#d98a5a", 0.8);
  p.ring(30, 114, 20, 22, { w: 2 });
  p.ring(30, 114, 14, 15.5, { w: 1 });
  p.line([[4, 80], [26, 107]], { w: 2.4 });
  p.dot(27, 108, 4);
  p.t(30, 156, "a kick", { a: "middle", z: 16 });
  for (const g of [top, bot]) {
    p.line([[62, g(62)], [338, g(338)]], { w: 2.6 });
    for (let x = 70; x < 336; x += 11)
      p.line([[x, g(x)], [x + 6, g(x) + (g === top ? -7 : 7)]], { w: 0.8, op: 0.7 });
  }
  let x = 56,
    y = 114,
    up = true,
    n = 0;
  while (x < 318) {
    const to = up ? top : bot,
      sl = 1.75;
    let nx = x;
    while (Math.abs(nx - x) * sl < Math.abs(to(nx) - y) && nx < 340) nx += 0.5;
    const ny = to(nx);
    for (let t = 0; t < 1; t += 0.16)
      p.line([[x + (nx - x) * t, y + (ny - y) * t], [x + (nx - x) * (t + 0.09), y + (ny - y) * (t + 0.09)]], { w: 1.4, op: 0.85 });
    const r = Math.max(1.8, 9.5 * 0.86 ** n);
    p.dot(nx, ny, r + 3, "#e8b26a", 0.35);
    p.dot(nx, ny, r, "#e8b26a");
    x = nx;
    y = ny;
    up = !up;
    ++n;
  }
  p.k(60, 28, "GAP", "the time between answers");
  p.c([[84, 33], [88, 42], [87, 52]], { w: 1.2 });
  p.k(62, 204, "POSITION", "even, or a shuffle");
  p.c([[74, 190], [60, 160], [58, 122]], { w: 1.2 });
  p.k(343, 204, "ABSORB", "", { a: "end" });
  p.c([[318, 190], [320, 160], [312, 141]], { w: 1.2 });
  p.k(343, 228, "how soon they fade", "", { a: "end" });
  p.o.push(p.o.pop().replace(' class="k"', ""));
  p.k(343, 56, "DRIFT", "sooner, or later", { a: "end" });
  return p.svg("sk", "A kick sends a ball between two walls that close in. Each bounce is an answer, nearer and quieter than the last.");
};
D.sandpile = () => {
  reseed(51);
  const p = new Pen(350, 248),
    ox = 92,
    oy = 74,
    s = 30,
    G = [[1, 0, 2, 1, 0], [0, 2, 3, 2, 1], [1, 3, 4, 3, 0], [0, 2, 3, 1, 1], [0, 1, 0, 0, 0]],
    S = "#d98b3a";
  for (let r = 0; r < 5; ++r)
    for (let c = 0; c < 5; ++c) {
      const x = ox + c * s + s / 2,
        y = oy + r * s + s / 2,
        n = G[r][c];
      if (n) p.rect(ox + c * s + 3, oy + r * s + 3, s - 6, s - 6, S, 0.16 * n);
      [
        [],
        [[0, 0]],
        [[-5, 3], [5, -3]],
        [[-6, 5], [6, 5], [0, -5]],
        [[-6, -6], [6, -6], [-6, 6], [6, 6]],
      ][n].forEach(([a, b]) => p.dot(x + a, y + b, 3.6, n > 3 ? "#a8321c" : undefined));
    }
  for (let i = 0; i <= 5; ++i) {
    p.line([[ox - 3, oy + i * s], [ox + 5 * s + 3, oy + i * s]], { w: 1.2 });
    p.line([[ox + i * s, oy - 3], [ox + i * s, oy + 5 * s + 3]], { w: 1.2 });
  }
  const X = ox + 2.5 * s,
    Q = oy + 2.5 * s;
  for (const [a, b] of [[1, 0], [-1, 0], [0, 1], [0, -1]])
    p.arrow([[X + a * 13, Q + b * 13], [X + a * 27, Q + b * 27]], { w: 2.2, c: "#a8321c", h: 6 });
  p.c([[X - 20, 12], [X - 5, 34], [X - 4, 44]], { w: 1.8 });
  p.c([[X + 20, 12], [X + 5, 34], [X + 4, 44]], { w: 1.8 });
  p.rect(X - 14, 13, 28, 10, S, 0.7);
  p.line([[X - 21, 12], [X + 21, 12]], { w: 1.6 });
  for (const y of [52, 61, 70]) p.dot(X + J(3), y, 2.6);
  p.k(X + 28, 26, "POUR", "how fast");
  p.k(4, 62, "SITE");
  p.t(4, 81, "how wide", { z: 15 });
  p.t(4, 98, "it falls", { z: 15 });
  p.c([[44, 57], [100, 52], [134, 72]], { w: 1.2 });
  p.brace(ox + 5 * s + 9, oy + 1, ox + 5 * s + 9, oy + 5 * s, -5);
  p.k(ox + 5 * s + 17, 122, "SIZE");
  p.t(ox + 5 * s + 17, 141, "of the pile", { z: 15 });
  p.t(ox + 5 * s + 17, 184, "four topple,", { z: 15, c: "#a8321c" });
  p.t(ox + 5 * s + 17, 202, "one each way", { z: 15, c: "#a8321c" });
  p.k(175, 244, "HOLD", "keeps it back a few bars", { a: "middle" });
  return p.svg("sk", "Grains pour onto a grid. A square with four grains topples and gives one to each neighbour.");
};
D.loom = () => {
  reseed(61);
  const p = new Pen(350, 244),
    ox = 74,
    oy = 44,
    s = 20,
    cols = ["#b3402f", "#3f6f9c", "#c8962c", "#4d8a68", "#7d5c98", "#d0713a", "#2f8d88", "#8a5a3c"];
  const tr = [0, 1, 2, 3, 4, 3, 2, 1];
  for (let c = 0; c < 8; ++c) {
    p.line([[ox + c * s + 10, oy - 12], [ox + c * s + 10, oy + 8 * s + 12]], { w: 1.1, c: cols[c] });
  }
  for (let r = 0; r < 8; ++r) {
    p.line([[ox - 8, oy + r * s + 10], [ox + 8 * s + 8, oy + r * s + 10]], { w: 0.8, op: 0.5 });
    for (let c = 0; c < 8; ++c)
      if ((((c - tr[r]) % 4) + 4) % 4 < 2) {
        const x = ox + c * s + 2.5,
          y = oy + r * s + 2;
        p.o.push(`<rect x="${x}" y="${y}" width="15" height="16" rx="3" fill="#f0e2c6"/>`);
        p.rect(x, y, 15, 16, cols[c], 0.95);
        p.line([[x + 4.5, y + 2], [x + 4.5, y + 14]], { w: 1, op: 0.5 });
        p.line([[x + 10, y + 2], [x + 10, y + 14]], { w: 1, op: 0.5 });
      }
  }
  p.line([[ox - 12, oy - 13], [ox + 8 * s + 12, oy - 14]], { w: 3 });
  p.line([[ox - 12, oy + 8 * s + 13], [ox + 8 * s + 12, oy + 8 * s + 12]], { w: 3 });
  p.k(74, 20, "WEAVE", "the pattern");
  p.k(4, 66, "SHIFT");
  p.t(4, 84, "one along", { z: 15 });
  p.t(4, 101, "each row", { z: 15 });
  p.arrow([[50, 62], [62, 58], [72, 62]], { w: 1.2, h: 5 });
  p.c([[ox + 8 * s + 6, oy + 4], [ox + 8 * s + 24, oy + 40], [ox + 8 * s + 24, oy + 88]], { w: 1.4 });
  p.arrow([[ox + 8 * s + 24, oy + 88], [ox + 8 * s + 24, oy + 120], [ox + 8 * s + 8, oy + 154]], { w: 1.4 });
  p.k(ox + 8 * s + 32, 124, "REPEAT");
  p.t(ox + 8 * s + 32, 142, "turns back", { z: 15 });
  p.t(ox + 8 * s + 32, 159, "here", { z: 15 });
  p.k(74, 238, "FLOAT", "how long a thread stays up");
  return p.svg("sk", "A cloth on a loom: eight coloured threads, a row to a step. Where a thread is on top, its lane plays.");
};
D.constellation = () => {
  reseed(71);
  const p = new Pen(350, 240),
    P = [[86, 118], [122, 100], [150, 112], [180, 124], [186, 158], [240, 162], [250, 122]],
    F = "#f4eed2";
  p.c([[14, 196], [90, 60], [175, 38], [262, 60], [336, 196]], { w: 1.2, op: 0.6 });
  for (let i = 1; i < 12; ++i) {
    const t = Math.PI * (1 - i / 12),
      x = 175 + Math.cos(t) * 158,
      y = 200 - Math.sin(t) * 161;
    p.line([[x, y], [x + Math.cos(t) * 8, y - Math.sin(t) * 8]], { w: 1.2, op: 0.8 });
  }
  p.line([[4, 200], [346, 199]], { w: 2 });
  [[0, 1], [1, 2], [2, 3], [3, 4], [4, 5], [5, 6], [6, 3]].forEach(([a, b]) => p.line([P[a], P[b]], { w: 0.9, op: 0.7 }));
  P.forEach(([x, y], i) => {
    const r = i === 3 ? 3 : 5;
    p.dot(x, y, r + 5, F, 0.16);
    p.dot(x, y, r, F);
  });
  for (let i = 0; i < 30; ++i) {
    const t = R() * Math.PI,
      d = 40 + R() * 108,
      x = 175 + Math.cos(t) * d * 1.03,
      y = 192 - Math.sin(t) * d;
    p.dot(x, y, 0.8 + R() * 0.9, F, 0.8);
  }
  p.line([[180, 42], [180, 199]], { w: 2.4, c: "#f0a35a" });
  p.dot(180, 124, 13, "#f0a35a", 0.4);
  for (let a = 0; a < 7; ++a)
    p.line([[180 + Math.cos(a * 0.9) * 9, 124 + Math.sin(a * 0.9) * 9], [180 + Math.cos(a * 0.9) * 16, 124 + Math.sin(a * 0.9) * 16]], { w: 1.3, c: "#f0a35a" });
  p.arrow([[188, 186], [214, 184], [238, 187]], { w: 1.8, c: "#f0a35a" });
  p.k(4, 20, "SKY", "whose: 12, 27 or 28 parts");
  p.k(346, 44, "TILT", "", { a: "end" });
  p.arrow([[302, 48], [326, 78], [336, 112]], { w: 1.3 });
  p.k(4, 228, "SPEED", "of the line");
  p.k(346, 228, "LIMIT", "how faint counts", { a: "end" });
  return p.svg("sk", "The Plough in the night sky. A line sweeps across, and a star that it touches rings.");
};
D.ringing = () => {
  reseed(81);
  const p = new Pen(350, 262),
    n = 6,
    rows = [[1, 2, 3, 4, 5, 6]];
  for (let r = 0; r < 12; ++r) {
    const a = [...rows[r]];
    for (let i = r % 2; i + 1 < n; i += 2) [a[i], a[i + 1]] = [a[i + 1], a[i]];
    rows.push(a);
  }
  const ox = 112,
    dx = 26,
    oy = 58,
    dy = 14.6,
    at = (b) => rows.map((a, r) => [ox + a.indexOf(b) * dx, oy + r * dy - 4]);
  p.line(at(1), { w: 3, c: "#b3402f", step: 6 });
  p.line(at(2), { w: 3, c: "#3a6ea5", step: 6 });
  rows.forEach((a, r) =>
    a.forEach((b, i) => {
      if (b > 2) p.t(ox + i * dx, oy + r * dy, b, { a: "middle", z: 14 });
      else {
        p.dot(ox + i * dx, oy + r * dy - 4.5, 6.6, "#dbe7ea");
        p.t(ox + i * dx, oy + r * dy, b, { a: "middle", z: 15, c: b === 1 ? "#b3402f" : "#2c5a8c" });
      }
    }),
  );
  // a bell
  p.wash([[24, 86], [30, 66], [44, 58], [58, 66], [64, 86], [72, 98], [16, 98]], "#c8962c", 0.8);
  p.c([[16, 98], [25, 86], [29, 68], [44, 57], [59, 68], [63, 86], [72, 98]], { w: 2 });
  p.c([[15, 98], [44, 104], [73, 98]], { w: 2 });
  p.dot(45, 107, 4.6);
  p.c([[40, 57], [44, 49], [49, 57]], { w: 1.6 });
  p.c([[8, 80], [3, 90], [6, 102]], { w: 1.2 });
  p.c([[80, 80], [85, 90], [82, 102]], { w: 1.2 });
  p.brace(ox - 6, 38, ox + 5 * dx + 6, 38, 6);
  p.k(ox + 2.5 * dx, 28, "BELLS", "how many", { a: "middle" });
  p.arrow([[90, 60], [88, 140], [90, 228]], { w: 1.5 });
  p.k(4, 148, "RATE");
  p.t(4, 166, "how fast", { z: 15 });
  p.t(4, 183, "they ring", { z: 15 });
  p.k(262, 86, "METHOD");
  p.t(262, 104, "who swaps", { z: 15 });
  p.k(262, 160, "TAP", "follow");
  p.t(262, 178, "a bell, or", { z: 15 });
  p.t(262, 196, "a place", { z: 15 });
  p.t(ox + 2.5 * dx, 256, "and home again", { a: "middle", z: 15 });
  return p.svg(
    "sk",
    "Six bells written as rows of numbers. Neighbours swap in each row, and after twelve rows the order comes home. The paths of bells one and two are drawn in.",
  );
};
D.owls = () => {
  reseed(97);
  const p = new Pen(350, 262),
    Y0 = [104, 136, 168, 200],
    C = ["#f0dcae", "#d9935a", "#b98a5e", "#8fb0c4"],
    call = [[0, 7.5], [17, 3.6], [34, 5], [58, 7.5], [70, 3.6]],
    T = 84,
    owl = (x, y, c, k, kind) => {
      p.blob(x, y, 9.5 * k, 12.5 * k, c, 1);
      p.ring(x, y, 10 * k, 13 * k, { w: 1.3 });
      if (kind === 1) for (const s of [-1, 1]) p.line([[x + s * 8 * k, y - 9 * k], [x + s * 10 * k, y - 19 * k], [x + s * 3 * k, y - 12 * k]], { w: 1.6 });
      for (const s of [-1, 1]) {
        p.dot(x + s * 4 * k, y - 4 * k, 3.5 * k, "#fffbe9");
        p.dot(x + s * 4 * k, y - 4 * k, 1.7 * k, "#2a2029");
      }
      p.line([[x, y - 1.5 * k], [x, y + 2.5 * k]], { w: 1.8, c: "#2a2029" });
      for (const q of [5, 8]) p.c([[x - 4 * k, y + q * k], [x, y + (q + 2) * k], [x + 4 * k, y + q * k]], { w: 0.8, c: "#2a2029" });
    };
  // your turn
  p.t(10, 66, "you", { z: 17 });
  p.line([[52, 61], [142, 61]], { w: 0.8, op: 0.5 });
  for (const [x, r] of call) {
    p.dot(58 + x, 61, r + 2.5, "#d2603a", 0.35);
    p.dot(58 + x, 61, r, "#e8855a");
  }
  // the beam, and who sits on it
  p.wash([[4, 82], [9, 82], [9, 222], [4, 222]], "#8a5f40", 0.9);
  p.line([[6, 80], [6, 224]], { w: 1.6 });
  Y0.forEach((y, i) => {
    p.line([[6, y + 13], [48, y + 13]], { w: 2 });
    owl(28, y, C[i], i === 3 ? 0.72 : 0.92, i);
  });
  // their turn: backwards, slowly, as it was, the loud ones twice
  const ways = [
    call.map(([x, r]) => [70 - x, r]),
    call.filter(([x]) => x < 40).map(([x, r]) => [x * 2, r]),
    call,
    call.filter(([, r]) => r > 7).flatMap(([x, r]) => [[x, r], [x + 17, r]]),
  ];
  ["backwards", "slowly", "the same", "loud bits"].forEach((w, i) => {
    const y = Y0[i], x0 = 190 + i * 14;
    p.t(58, y + 5, w, { z: 15 });
    p.line([[150, y], [340, y]], { w: 0.8, op: 0.4 });
    for (const [x, r] of ways[i]) {
      p.dot(x0 + x, y, r + 2.5, C[i], 0.3);
      p.dot(x0 + x, y, r, C[i]);
    }
  });
  p.brace(54, 44, 54 + T, 44, 6);
  p.k(54, 32, "TURN", "how long you talk");
  p.brace(184, 80, 184 + T, 80, 6);
  p.t(226, 66, "and then they do", { a: "middle", z: 15 });
  p.c([[184, 92], [192, 126], [208, 164], [226, 212]], { w: 1.4, op: 0.8 });
  p.k(344, 232, "WAIT", "together, or in a round", { a: "end" });
  p.k(4, 252, "AWAKE", "how many");
  p.k(344, 254, "MANNERS", "rowdy, polite", { a: "end" });
  return p.svg("sk", "You play a short phrase. Then four owls on a beam answer in turn: one backwards, one slowly, one just the same, and a little one only the loud hits, each twice.");
};
D.tombola = () => {
  reseed(91);
  const p = new Pen(350, 246),
    cx = 168,
    cy = 122,
    r = 84,
    V = Array.from({ length: 6 }, (_, i) => [cx + Math.cos((i * TAU) / 6) * r, cy + Math.sin((i * TAU) / 6) * r]),
    B = ["#e0a63a", "#cf5a3c", "#6fae8c", "#7fa6d6"];
  p.wash(V, "#e9dfc4", 0.28);
  V.forEach((v, i) => p.line([v, V[(i + 1) % 6]], { w: 3 }));
  V.forEach((v) => p.ring(v[0], v[1], 5, 5, { w: 1.4 }));
  B.forEach((c, i) => {
    const x = cx - 33 + i * 22,
      y = cy + r * 0.866 - 11;
    p.dot(x, y, 9, c);
    p.ring(x, y, 9, 9, { w: 1.3 });
  });
  [[-20, -40], [18, -12], [36, -52]].forEach(([a, b], i) => {
    p.ring(cx + a, cy + b, 8, 8, { w: 1, op: 0.7 });
    p.line([[cx + a, cy + b + 12], [cx + a + 3, cy + b + 34]], { w: 0.9, op: 0.6 });
  });
  p.arrow([[cx + 74, 26], [cx + 102, 48], [cx + 116, 84]], { w: 2.2, c: "#e07a4e" });
  p.k(346, 24, "SPIN", "", { a: "end" });
  p.t(346, 42, "which way", { a: "end", z: 15 });
  p.t(346, 59, "is down", { a: "end", z: 15 });
  p.arrow([[52, 62], [51, 92], [52, 124]], { w: 2.2, c: "#e07a4e" });
  p.k(4, 50, "GRAVITY");
  p.k(346, 170, "BOUNCE", "", { a: "end" });
  p.t(346, 188, "low settles,", { a: "end", z: 15 });
  p.t(346, 205, "high never does", { a: "end", z: 15 });
  p.brace(cx - 44, cy + r * 0.866 + 12, cx + 44, cy + r * 0.866 + 12, -6);
  p.k(cx, 232, "BALLS", "how many", { a: "middle" });
  p.t(4, 168, "a knock", { z: 15 });
  p.t(4, 185, "is a hit", { z: 15 });
  p.c([[52, 184], [84, 194], [118, 188]], { w: 1.2 });
  return p.svg("sk", "Four beads on the floor of a hexagon. Down changes direction, the beads fall to a new side, and each knock is a hit.");
};
D.traffic = () => {
  reseed(101);
  const p = new Pen(350, 248),
    cx = 175,
    cy = 126,
    A = [140, 76],
    I = [100, 42],
    M = [120, 59],
    on = (t, [a, b]) => [cx + Math.cos(t) * a, cy + Math.sin(t) * b],
    C = ["#cf5a3c", "#3f7ea6", "#e0a63a", "#8b6aa5", "#f4f1e6"];
  const el = (r) => Array.from({ length: 50 }, (_, i) => on((i * TAU) / 50, r));
  p.wash([...el(A)], "#5d6470", 0.5);
  p.wash(el(I), "#b9c98f", 1);
  p.ring(cx, cy, ...A, { w: 2 });
  p.ring(cx, cy, ...I, { w: 2 });
  for (let i = 0; i < 30; ++i) p.line([on((i * TAU) / 30, M), on(((i + 0.45) * TAU) / 30, M)], { w: 1.2, c: "#f4f1e6" });
  [3.5, 3.78, 4.04, 4.28, 4.5, 0.4, 1.3, 2.2, 5.6].forEach((t, i) => {
    const [x, y] = on(t, M),
      a = Math.atan2(Math.cos(t) * M[1], -Math.sin(t) * M[0]),
      g = (u, v) => [x + Math.cos(a) * u - Math.sin(a) * v, y + Math.sin(a) * u + Math.cos(a) * v];
    const b = [g(-11, -6), g(11, -6), g(11, 6), g(-11, 6)];
    p.o.push(`<path d="M${b.map((q) => q.map((v) => v.toFixed(1)).join(" ")).join("L")}z" fill="${C[i % 5]}"/>`);
    p.line([...b, b[0], b[1]], { w: 1.3, step: 5, wob: 0.3 });
    p.line([g(3, -5), g(3, 5)], { w: 1 });
    p.line([g(-5, -5), g(-5, 5)], { w: 1 });
  });
  for (const t of [0, 1.75]) {
    const [x, y] = on(t, A);
    p.line([[x + 3, y + 8], [x + 2, y - 28]], { w: 2 });
    p.wash([[x + 3, y - 28], [x + 22, y - 22], [x + 3, y - 14]], "#cf5a3c", 0.95);
    p.line([[x + 2, y - 28], [x + 22, y - 22], [x + 3, y - 14]], { w: 1.3, step: 6 });
  }
  p.arrow([[178, 40], [140, 44], [104, 58]], { w: 2, c: "#a8321c" });
  p.t(150, 33, "the jam creeps back", { a: "middle", z: 15, c: "#8a2a18" });
  p.k(175, 122, "CARS", "how many", { a: "middle" });
  p.k(175, 142, "ROAD", "how long", { a: "middle" });
  p.k(346, 62, "SENSORS", "", { a: "end" });
  p.ring(34, 40, 17, 17, { w: 3, c: "#c0392b" });
  p.t(34, 45, "50", { a: "middle", z: 15 });
  p.k(6, 78, "LIMIT");
  p.t(150, 240, "each car that passes a flag is a hit", { a: "middle", z: 15 });
  return p.svg("sk", "Cars on a ring road, bunched into a jam that creeps backwards. Each car that passes a flag is a hit.");
};
D.switchyard = () => {
  reseed(113);
  const p = new Pen(350, 256),
    X0 = 15, W = 40, TOP = 74, SILL = 138,   // the doors
    C = ["#e0a63a", "#5f9a8c", "#d9785a", "#7fa6c8"],
    order = "ADCBEFGH", turned = 6, held = 4,
    mid = (i) => X0 + W * i + W / 2;
  p.wash([[X0 - 5, 60], [X0 + 8 * W + 5, 60], [X0 + 8 * W + 5, SILL], [X0 - 5, SILL]], "#3c1d1a", 0.55);
  p.line([[X0 - 9, 60], [X0 + 8 * W + 9, 60]], { w: 2.4 });
  p.line([[X0 - 9, SILL], [X0 + 8 * W + 9, SILL]], { w: 1.6 });
  [...order].forEach((who, i) => {
    const x = mid(i), away = i === turned;
    p.c([[x - 16, SILL], [x - 16, TOP + 6], [x, TOP - 7], [x + 16, TOP + 6], [x + 16, SILL]], { w: 1.5 });
    p.rect(x - 11, 84, 22, 46, C["ABCDEFGH".indexOf(who) % 4], 1);
    p.round(x - 11.5, 83.5, 23, 47, 5, { w: 1.4, c: "#2a1512" });
    p.rect(x - 8, 89, 16, 12, away ? "#5a4a48" : "#f8ecc6", 1);
    p.line([[x - 8, 102], [x + 8, 102]], { w: 1, c: "#2a1512" });
    p.t(x, 119, who, { a: "middle", z: 17, c: "#2a1512" });
    p.dot(x, 125, 2.6, away ? "#a8321c" : "#fff3bf");
    p.t(x, 154, String(i + 1), { a: "middle", z: 14 });
  });
  // two swap doors; one stands the other way round; a door that is held says its piece again
  p.arrow([[mid(1), 56], [mid(1) + 18, 40], [mid(3) - 18, 40], [mid(3), 56]], { w: 1.9, c: "#f0b458" });
  p.arrow([[mid(3) - 6, 56], [mid(3) - 24, 48], [mid(1) + 24, 48], [mid(1) + 6, 56]], { w: 1.9, c: "#f0b458" });
  p.k(4, 24, "SHUNT", "how many pairs swap doors");
  p.k(346, 24, "TURNED", "", { a: "end" });
  p.t(346, 41, "and play backwards", { a: "end", z: 15 });
  p.c([[300, 45], [282, 50], [mid(turned) + 4, 66]], { w: 1.2 });
  // what comes out: two bars of beats
  const hits = { A: [0], B: [0, 0.5], C: [0, 0.75], D: [0.25, 0.5], E: [0], F: [0, 0.5], G: [0, 0.5, 0.75], H: [0, 0.25] };
  p.line([[X0, 182], [X0 + 8 * W, 182]], { w: 0.9, op: 0.6 });
  [...order].forEach((who, i) => {
    const at = i === held ? [0, 0.25, 0.5, 0.75] : i === turned ? hits[who].map((h) => 0.75 - h) : hits[who];
    p.line([[X0 + W * i, 174], [X0 + W * i, 190]], { w: 0.8, op: 0.5 });
    for (const h of at) p.dot(X0 + W * i + 5 + h * W, 182, h ? 3.6 : 5.4, C["ABCDEFGH".indexOf(who) % 4]);
  });
  p.c([[mid(held), 158], [mid(held) - 1, 166], [mid(held), 173]], { w: 1.2 });
  p.brace(X0 + W * held + 1, 194, X0 + W * (held + 1) - 1, 194, -6);
  p.k(mid(held), 218, "CUT", "what a held door repeats", { a: "middle" });
  p.t(4, 216, "what you see", { z: 15 });
  p.t(4, 233, "is what plays", { z: 15 });
  p.k(346, 246, "HOME", "how often they all go back", { a: "end" });
  return p.svg("sk", "A depot with eight doors and a tram in each. Two trams have swapped doors, one stands the other way round, and a door that is held says a piece of its beat four times. Below, the two bars that come out.");
};
D.pawnshop = () => {
  reseed(131);
  const p = new Pen(350, 262),
    C = ["#5f8f7f", "#c8643c", "#4f7fa3"], Y0 = [118, 160, 202], X = 116, W = 45,
    call = [[0, 7.5], [17, 3.6], [34, 6.4], [58, 3.8], [75, 7], [98, 3.6], [116, 4]];
  // a lane plays, and the loudest three are bought
  p.line([[14, 52], [146, 52]], { w: 0.8, op: 0.5 });
  for (const [x, r] of call) {
    p.dot(20 + x, 52, r, "#a8321c", r > 5 ? 1 : 0.55);
    if (r > 5) p.ring(20 + x, 52, 11, 11, { w: 1.3 });
  }
  p.k(4, 26, "BUYS", "the loudest hits");
  p.arrow([[54, 66], [55, 76], [53, 88]], { w: 1.5 });
  // three shelves: a bell, a guitar, a radio
  p.line([[8, 92], [8, 208]], { w: 2 });
  p.line([[100, 92], [100, 208]], { w: 2 });
  for (const y of Y0) p.line([[6, y + 4], [102, y + 4]], { w: 2.4 });
  p.wash([[26, 118], [30, 106], [38, 101], [46, 106], [50, 118]], C[0], 0.85);
  p.c([[24, 119], [30, 106], [38, 100], [46, 106], [52, 119]], { w: 1.5 });
  p.dot(38, 98, 2.4);
  p.blob(66, 153, 10, 9, C[1], 0.85);
  p.ring(66, 153, 10.5, 9.5, { w: 1.5 });
  p.blob(66, 141, 6.5, 6, C[1], 0.85);
  p.ring(66, 141, 7, 6, { w: 1.3 });
  p.dot(66, 150, 2.6);
  p.line([[66, 136], [66, 124]], { w: 3 });
  p.line([[62, 125], [70, 125]], { w: 2.4 });
  p.rect(24, 182, 42, 22, C[2], 0.8);
  p.round(24, 182, 42, 22, 4, { w: 1.6 });
  p.ring(35, 193, 6, 6, { w: 1.2 });
  p.line([[46, 189], [60, 189]], { w: 1.1 });
  p.line([[46, 194], [60, 194]], { w: 1.1 });
  p.line([[58, 181], [70, 170]], { w: 1.2 });
  p.k(4, 230, "SHELVES");
  p.t(4, 250, "low notes at the bottom", { z: 15 });
  // each comes back more often every bar, until all of it comes at once
  for (let b = 0; b <= 5; ++b) p.line([[X + b * W, 96], [X + b * W, 208]], { w: 0.8, op: 0.5 });
  Y0.forEach((y, i) => {
    p.line([[X, y - 8], [X + 5 * W, y - 8]], { w: 0.8, op: 0.4 });
    [1, 2, 3, 6].forEach((n, b) => {
      for (let k = 0; k < n; ++k) p.dot(X + b * W + 6 + (k * (W - 4)) / n + (n < 3 ? i * 4 : 0), y - 8, 2.6 + b * 0.35, C[i]);
    });
    p.dot(X + 4 * W + 7, y - 8, 7, C[i]);
  });
  p.k(X, 86, "RATE", "how fast it grows");
  p.t(346, 38, "then all at once,", { a: "end", z: 15 });
  p.t(346, 55, "and silence", { a: "end", z: 15 });
  p.c([[333, 62], [334, 80], [309, 99]], { w: 1.2 });
  p.brace(X, 214, X + 4 * W, 214, -6);
  p.k(X + 2.9 * W, 238, "TERM", "how many bars", { a: "middle" });
  return p.svg("sk", "A lane plays, and the three loudest hits are bought and put on three shelves. To the right each one comes back once in the first bar, twice in the next, then more, until all come at once and the rest of the bar is silent.");
};
// engines, echoes, rooms: small drawings, 100 x 64
const small = (n, seed, fn) =>
    (D[n] = () => {
      reseed(seed);
      const p = new Pen(100, 62);
      fn(p);
      return p.svg("sm");
    }),
  red = "#d2603a",
  blu = "#3f7ea6",
  grn = "#4d8a68",
  och = "#d9a441",
  vio = "#8b6aa5";
small("e-drum", 3, (p) => {
  p.wash([[22, 22], [78, 22], [74, 50], [26, 50]], red, 0.6);
  p.ring(50, 21, 29, 9, { w: 1.8 });
  p.c([[21, 22], [23, 48], [50, 57], [77, 48], [79, 22]], { w: 1.8 });
  p.line([[62, 2], [48, 19]], { w: 2.2 });
});
small("e-metal", 4, (p) => {
  p.blob(50, 24, 34, 8, och, 0.8);
  p.ring(50, 24, 36, 9, { w: 1.7 });
  p.ring(50, 22, 9, 4, { w: 1.2 });
  p.line([[50, 32], [50, 58]], { w: 1.8 });
  p.line([[38, 60], [50, 50]], {});
  p.line([[62, 60], [50, 50]], {});
  p.line([[88, 12], [95, 7]], { w: 1.3 });
  p.line([[90, 20], [98, 19]], { w: 1.3 });
});
small("e-fm", 5, (p) => {
  p.c(Array.from({ length: 40 }, (_, i) => [6 + i * 2.25, 34 - Math.sin(i * 0.5 + 2.6 * Math.sin(i * 0.16)) * 20]), { w: 2, c: blu });
  p.c(Array.from({ length: 14 }, (_, i) => [6 + i * 6.8, 34 - Math.sin(i * 0.48) * 11]), { w: 1, op: 0.6 });
});
small("e-modal", 6, (p) => {
  [44, 38, 32, 26].forEach((h, i) => {
    p.rect(12 + i * 19, 33 - h / 2, 14, h, [red, och, grn, blu][i], 0.6);
    p.round(12 + i * 19, 33 - h / 2, 14, h, 3, { w: 1.5 });
  });
  p.line([[96, 4], [82, 18]], { w: 1.8 });
  p.dot(80, 20, 5);
});
small("e-string", 7, (p) => {
  p.line([[8, 32], [8, 12]], { w: 2.4 });
  p.line([[92, 32], [92, 12]], { w: 2.4 });
  p.c([[8, 22], [50, 44], [92, 22]], { w: 1.6, c: grn });
  p.c([[8, 22], [50, 2], [92, 22]], { w: 1, op: 0.5 });
  p.c([[8, 22], [50, 34], [92, 22]], { w: 1, op: 0.5 });
  p.c([[44, 60], [50, 47], [57, 60], [44, 59]], { w: 1.5 });
});
small("e-bow", 41, (p) => {
  p.line([[8, 40], [92, 40]], { w: 1.6, c: grn });
  p.line([[8, 46], [92, 46]], { w: 1, op: 0.5 });
  p.wash([[24, 55], [30, 57], [80, 11], [75, 8]], och, 0.5);
  p.line([[27, 57], [79, 10]], { w: 1.2 });
  p.c([[22, 53], [44, 27], [74, 5], [80, 9]], { w: 2.2 });
  p.line([[20, 51], [29, 59]], { w: 3 });
});
small("e-prism", 8, (p) => {
  p.wash([[50, 10], [70, 48], [30, 48]], blu, 0.3);
  p.line([[50, 8], [71, 49], [29, 49], [50, 8]], { w: 1.9 });
  p.line([[4, 38], [39, 29]], { w: 1.7 });
  [red, och, grn, blu, vio].forEach((c, i) =>
    p.line([[61, 28 + i * 2], [97, 18 + i * 9]], { w: 2.2, c }),
  );
});
small("e-grain", 9, (p) => {
  for (let i = 0; i < 46; ++i) {
    const a = R() * TAU,
      d = Math.sqrt(R());
    p.dot(50 + Math.cos(a) * d * 40, 32 + Math.sin(a) * d * 23, 1.4 + R() * 2.6, [vio, blu, "#1d2a3a"][i % 3], 0.5 + R() * 0.5);
  }
});
small("e-sampler", 10, (p) => {
  p.round(12, 8, 76, 46, 5, { w: 1.8 });
  p.rect(20, 14, 60, 14, och, 0.55);
  p.ring(35, 38, 8, 8, { w: 1.5 });
  p.ring(65, 38, 8, 8, { w: 1.5 });
  p.dot(35, 38, 2.4);
  p.dot(65, 38, 2.4);
  p.line([[43, 46], [57, 46]], { w: 1.2 });
});
small("e-live", 52, (p) => {
  p.c([[2, 52], [10, 40], [20, 33], [30, 32]], { w: 2.2 });
  p.rect(30, 25, 20, 14, red, 0.7);
  p.round(30, 25, 20, 14, 3, { w: 1.7 });
  p.line([[50, 32], [66, 32]], { w: 4.2, c: och });
  p.line([[58, 28], [58, 36]], { w: 1.2 });
  p.dot(68, 32, 3, och);
  for (const r of [9, 17, 25]) p.c([[70 + r * 0.5, 32 - r], [70 + r, 32 - r * 0.4], [70 + r, 32 + r * 0.4], [70 + r * 0.5, 32 + r]], { w: 1.6, c: blu });
});
const bars = (p, h, c, x = (i) => 10 + i * 16, y = () => 54) =>
  h.forEach((v, i) =>
    p.line([[x(i), y(i)], [x(i), y(i) - v]], { w: 4.6 - i * 0.4, c, wob: 0.5 }),
  );
small("f-digital", 11, (p) => bars(p, [44, 34, 26, 20, 15, 11], blu));
small("f-pingpong", 12, (p) => {
  p.line([[4, 31], [96, 31]], { w: 0.9, op: 0.5 });
  [24, 20, 16, 12, 9, 7].forEach((h, i) =>
    p.line([[10 + i * 16, 31], [10 + i * 16, 31 + (i % 2 ? h : -h)]], { w: 4.4 - i * 0.4, c: blu }),
  );
});
small("f-tape", 13, (p) =>
  [44, 35, 27, 20, 14, 9].forEach((h, i) =>
    p.c(
      [[10 + i * 16, 54], [10 + i * 16 + i * 0.9, 54 - h * 0.35], [10 + i * 16 - i * 0.9, 54 - h * 0.7], [10 + i * 16 + 1, 54 - h]],
      { w: 4.6 - i * 0.4, c: blu, op: 1 - i * 0.12 },
    ),
  ),
);
small("f-lores", 14, (p) =>
  [44, 34, 26, 20, 15, 11].forEach((h, i) => {
    for (let y = 0; y < h; y += 3 + i * 1.5) p.dot(10 + i * 16, 54 - y, 2.3 + i * 0.2, blu);
  }),
);
small("f-reverse", 15, (p) => {
  for (let i = 0; i < 3; ++i) {
    const x = 6 + i * 31,
      h = 42 - i * 11;
    p.wash([[x, 54], [x + 25, 54 - h], [x + 25, 54]], blu, 0.5);
    p.line([[x, 54], [x + 25, 54 - h], [x + 25, 54]], { w: 1.7, step: 8 });
  }
});
small("f-pitch", 16, (p) =>
  [16, 15, 13, 11, 9, 7].forEach((h, i) =>
    p.line([[10 + i * 16, 56 - i * 8], [10 + i * 16, 56 - i * 8 - h]], { w: 4.6 - i * 0.4, c: blu }),
  ),
);
small("r-hall", 17, (p) => {
  p.c([[6, 56], [8, 24], [50, 4], [92, 24], [94, 56]], { w: 1.8 });
  [24, 38, 62, 76].forEach((x) =>
    p.line([[x, 56], [x, 26]], { w: 1.3 }),
  );
  p.line([[4, 57], [96, 56]], { w: 1.6 });
  p.dot(50, 49, 3, red);
  p.line([[50, 57], [50, 50]], { w: 1.6, c: red });
});
small("r-plate", 18, (p) => {
  p.wash([[20, 12], [84, 6], [80, 50], [16, 54]], "#9fb8c4", 0.8);
  p.line([[20, 12], [84, 6], [80, 50], [16, 54], [20, 12]], { w: 1.8 });
  [[20, 12, 8, 4], [84, 6, 95, 1], [80, 50, 92, 58], [16, 54, 5, 60]].forEach(([a, b, c, d]) =>
    p.line([[a, b], [c, d]], { w: 1.2 }),
  );
});
small("r-room", 19, (p) => {
  p.line([[28, 14], [72, 14], [72, 44], [28, 44], [28, 14]], { w: 1.8 });
  [[28, 14, 14, 4], [72, 14, 86, 4], [72, 44, 86, 58], [28, 44, 14, 58]].forEach(([a, b, c, d]) =>
    p.line([[a, b], [c, d]], { w: 1.4 }),
  );
  p.rect(56, 28, 10, 16, och, 0.8);
  p.box(56, 28, 10, 16, { w: 1.1, over: 0 });
});
small("r-spring", 20, (p) =>
  p.line(Array.from({ length: 90 }, (_, i) => [6 + i * 0.98 - Math.cos(i * 0.62) * 5, 31 + Math.sin(i * 0.62) * 15]), { w: 1.6, step: 4, wob: 0.2 }),
);
small("r-cloud", 22, (p) => {
  const c = [[20, 46], [10, 36], [20, 26], [30, 26], [38, 12], [56, 12], [64, 24], [80, 22], [90, 36], [80, 46], [20, 46]];
  p.wash(p.curve(c, 5), "#9fb8c4", 0.8);
  p.c(c, { w: 1.8 });
});
// what one lane can hold: its delay and room are the drawings above
D["l-delay"] = D["f-digital"];
D["l-room"] = D["r-room"];
small("l-chorus", 41, (p) => {
  for (const [y, c, w] of [[20, blu, 1.5], [31, undefined, 2.2], [42, red, 1.5]])
    p.c(Array.from({ length: 17 }, (_, i) => [6 + i * 5.5, y + Math.sin(i * 0.78 + y * 0.05) * 7]), { w, c });
});
small("l-crush", 42, (p) => {
  const step = [[6, 54], [6, 44], [20, 44], [20, 30], [34, 30], [34, 14], [54, 14], [54, 26], [66, 26], [66, 42], [80, 42], [80, 54]];
  p.wash(step, vio, 0.5);
  p.line(step, { w: 1.9, step: 5, wob: 0.4 });
  [[88, 52], [94, 46], [92, 56]].forEach(([x, y]) => p.dot(x, y, 1.8, vio));
});
small("l-amp", 43, (p) => {
  p.rect(18, 8, 64, 48, och, 0.5);
  p.round(18, 6, 64, 50, 5, { w: 1.9 });
  p.line([[18, 18], [82, 18]], { w: 1.4 });
  [28, 37, 46].forEach((x) => p.dot(x, 12, 2));
  p.ring(50, 37, 15, 15, { w: 1.7 });
  p.ring(50, 37, 5, 5, { w: 1.3 });
});
small("l-phaser", 44, (p) => {
  p.c(Array.from({ length: 23 }, (_, i) => [6 + i * 4, 18 + 32 * Math.exp(-(((i % 8) - 4) ** 2) / 1.6)]), { w: 2, c: grn });
  p.arrow([[30, 8], [52, 5], [74, 8]], { w: 1.4, h: 6 });
});
small("l-stutter", 45, (p) => {
  p.line([[8, 54], [8, 12]], { w: 4.6, c: red });
  p.line([[24, 54], [24, 32]], { w: 4.2, c: red });
  for (let i = 0; i < 5; ++i) p.line([[44 + i * 11, 54], [44 + i * 11, 24 + i * 5]], { w: 3.8 - i * 0.4, c: red });
  p.c([[42, 14], [66, 5], [90, 14]], { w: 1.3 });
});
small("l-resonator", 46, (p) => {
  p.line([[8, 8], [8, 56]], { w: 2.4 });
  p.line([[92, 8], [92, 56]], { w: 2.4 });
  [red, och, grn, blu].forEach((c, i) => {
    const y = 14 + i * 12;
    for (const s of [1, -1]) p.c([[8, y], [50, y + s * (5 - i)], [92, y]], { w: 1.4, c });
  });
});
small("l-bad-line", 47, (p) => {
  for (const x of [14, 86]) { p.line([[x, 10], [x, 58]], { w: 2.4 }); p.line([[x - 8, 16], [x + 8, 16]], { w: 2 }); }
  p.c([[14, 18], [24, 25], [36, 29]], { w: 1.6, c: vio });
  p.c([[62, 30], [74, 26], [86, 18]], { w: 1.6, c: vio });
  p.c([[36, 29], [39, 36], [36, 42]], { w: 1.6, c: vio });
  p.c([[62, 30], [59, 37], [63, 43]], { w: 1.6, c: vio });
  [[46, 20], [53, 30], [47, 40], [55, 48], [28, 46], [72, 48]].forEach(([x, y]) => p.dot(x, y, 1.6, blu));
});
small("l-ice", 48, (p) => {
  p.line([[6, 14], [94, 14]], { w: 2 });
  p.line([[50, 14], [44, 24], [54, 32], [40, 44], [46, 58]], { w: 2.2, c: blu });
  p.line([[54, 32], [70, 38], [76, 50]], { w: 1.5, c: blu });
  p.line([[44, 24], [28, 30], [20, 42]], { w: 1.5, c: blu });
  p.wash([[42, 14], [46, 6], [54, 6], [58, 14]], red, 0.6);
});
small("l-lamp", 49, (p) => {
  p.line([[42, 58], [45, 26], [55, 26], [58, 58]], { w: 2 });
  p.line([[43, 26], [43, 14], [57, 14], [57, 26]], { w: 2 });
  p.c([[41, 14], [50, 6], [59, 14]], { w: 2 });
  p.dot(50, 20, 3, red);
  p.line([[58, 18], [94, 8]], { w: 1.5, c: vio });
  p.line([[58, 22], [94, 32]], { w: 1.5, c: vio });
  p.line([[42, 19], [20, 14]], { w: 1.2, c: blu });
  p.line([[42, 21], [20, 26]], { w: 1.2, c: blu });
});
small("l-crease", 50, (p) => {
  p.line([[6, 44], [20, 18], [32, 46], [46, 16], [58, 48], [72, 22], [94, 34]], { w: 2.2 });
  p.line([[20, 18], [26, 12], [38, 40]], { w: 1.4, c: vio });
  p.line([[46, 16], [52, 10], [64, 42]], { w: 1.4, c: vio });
  p.line([[10, 56], [90, 56]], { w: 1.4, c: blu });
});
small("l-singer", 51, (p) => {
  p.line([[24, 58], [24, 24], [36, 10], [50, 4], [64, 10], [76, 24], [76, 58], [24, 58]], { w: 2 });
  p.line([[37, 58], [37, 12]], { w: 1.2, c: blu });
  p.line([[50, 58], [50, 6]], { w: 1.2, c: blu });
  p.line([[63, 58], [63, 12]], { w: 1.2, c: blu });
  p.dot(31, 34, 3, red);
  p.dot(44, 28, 3, vio);
  p.dot(56, 28, 3, vio);
  p.dot(69, 34, 3, red);
});
small("l-shortwave", 53, (p) => {
  p.rect(12, 38, 76, 20, och, 0.6);
  p.round(12, 38, 76, 20, 3, { w: 1.8 });
  [30, 24, 18, 13].forEach((h, i) => {
    const x = 17 + i * 18;
    p.rect(x + 1, 37 - h + 4, 11, h - 4, [red, vio, blu, grn][i], 0.5);
    p.c([[x, 38], [x, 38 - h + 6], [x + 6, 38 - h], [x + 12, 38 - h + 6], [x + 12, 38]], { w: 1.4 });
  });
  p.ring(24, 48, 5, 5, { w: 1.4 });
  p.line([[36, 48], [82, 48]], { w: 1.2 });
  p.line([[62, 43], [62, 53]], { w: 1.8, c: red });
});
small("l-voice-tune", 54, (p) => {
  p.line([[6, 50], [34, 50]], { w: 1.4, c: blu });
  p.line([[34, 34], [62, 34]], { w: 1.4, c: blu });
  p.line([[62, 18], [94, 18]], { w: 1.4, c: blu });
  p.c([[6, 42], [14, 60], [22, 40], [30, 58], [38, 24], [46, 44], [54, 26], [62, 40], [70, 8], [78, 28], [86, 12], [94, 20]], { w: 2.2, c: red });
  p.dot(20, 50, 4, och);
  p.dot(48, 34, 4, och);
  p.dot(78, 18, 4, och);
});
// installing: three drawings, 160 x 110
const mid = (n, seed, l, fn) =>
  (D[n] = () => {
    reseed(seed);
    const p = new Pen(170, 112);
    fn(p);
    return p.svg("md", l);
  });
const card = (p, x, y, s = 1) => {
  const g = [[0, 0], [22, 0], [30, 9], [30, 40], [0, 40], [0, 0]].map(([a, b]) => [x + a * s, y + b * s]);
  p.wash(g.slice(0, 5), "#3f7ea6", 0.55);
  p.line(g, { w: 1.8, step: 7 });
  for (let i = 0; i < 4; ++i)
    p.line([[x + (5 + i * 5) * s, y + 4 * s], [x + (5 + i * 5) * s, y + 11 * s]], { w: 1.3 });
};
mid("i-copy", 23, "Copy the card to a computer", (p) => {
  card(p, 8, 34, 1.1);
  p.arrow([[50, 52], [62, 46], [76, 50]], { w: 1.8 });
  p.rect(90, 22, 62, 42, "#9fb8c4", 0.6);
  p.round(86, 18, 70, 50, 4, { w: 1.9 });
  p.line([[76, 82], [86, 70], [156, 70], [167, 82], [76, 83]], { w: 1.9 });
  p.c([[106, 36], [106, 54], [136, 54], [136, 38], [120, 38], [117, 34], [106, 35]], { w: 1.4 });
});
mid("i-put", 24, "Two things go on the card", (p) => {
  p.round(8, 10, 38, 34, 3, { w: 1.7 });
  p.t(27, 33, ".bin", { a: "middle", z: 17 });
  p.wash([[4, 64], [22, 64], [26, 69], [64, 69], [64, 94], [4, 94]], "#d9a441", 0.6);
  p.line([[4, 94], [4, 63], [22, 63], [26, 69], [64, 69], [64, 94], [4, 94]], { w: 1.7, step: 8 });
  p.t(34, 88, "FOLLY", { a: "middle", z: 16 });
  p.arrow([[54, 28], [78, 32], [98, 44]], { w: 1.8 });
  p.arrow([[71, 80], [84, 76], [98, 66]], { w: 1.8 });
  card(p, 108, 22, 1.7);
});
mid("i-on", 25, "Switch on and wait twenty seconds", (p) => {
  p.round(8, 22, 118, 66, 6, { w: 2 });
  p.rect(43, 40, 48, 27, "#4d8a68", 0.85);
  p.box(43, 40, 48, 27, { w: 1.5, over: 0 });
  p.c([[58, 54], [65, 61], [78, 47]], { w: 2.6, c: "#fff" });
  for (let i = 0; i < 4; ++i) for (const y of [32, 73]) p.ring(49 + i * 12, y, 3.4, 3.4, { w: 1 });
  for (let i = 0; i < 3; ++i)
    for (const y of [29, 40, 48, 56, 69]) for (const x of [14, 97]) p.round(x + i * 8, y, 5.5, 5.5, 1, { w: 0.8 });
  for (let i = 0; i < 10; ++i) p.round(29 + i * 7.7, 79.5, 5.6, 5.6, 1, { w: 0.9 });
  p.ring(149, 44, 15, 15, { w: 1.7 });
  p.line([[149, 44], [149, 33]], { w: 1.8 });
  p.line([[149, 44], [157, 48]], { w: 1.8 });
  p.t(149, 78, "20 s", { a: "middle", z: 16 });
});
const face = (n, sd, c, fn) =>
  (D[n] = () => {
    reseed(sd);
    const p = new Pen(100, 134);
    if (c) p.rect(5, 5, 90, 124, c, 0.34);
    p.round(4, 4, 92, 126, 8, { w: 1.9 });
    fn(p);
    return p.svg("cd");
  });
face("c-foot", 31, red, (p) => {
  for (let i = 0; i < 8; ++i) {
    const a = (i * TAU) / 8 - 1.57,
      x = 50 + Math.cos(a) * 28,
      y = 48 + Math.sin(a) * 28;
    i < 7 ? p.dot(x, y, 5.5) : p.ring(x, y, 5.5, 5.5, { w: 1.2, op: 0.6 });
  }
  p.arrow([[40, 40], [50, 34], [60, 42], [56, 56]], { w: 1.5, h: 6 });
});
face("c-water", 32, blu, (p) => {
  for (let i = 0; i < 5; ++i)
    p.c(Array.from({ length: 9 }, (_, k) => [14 + k * 9, 24 + i * 13 + Math.sin(k * 1.5 + i) * 3.5]), { w: 2.4 - i * 0.35, c: blu, op: 1 - i * 0.16 });
  p.ring(66, 62, 3, 3, { w: 1 });
  p.ring(72, 50, 2, 2, { w: 0.9 });
});
face("c-machine", 33, och, (p) => {
  p.box(20, 40, 60, 36, { w: 1.8 });
  p.line([[20, 40], [30, 24], [90, 24], [80, 40]], { w: 1.6 });
  p.line([[90, 24], [90, 60], [80, 76]], { w: 1.6 });
  p.c([[14, 58], [10, 62], [10, 70]], { w: 1.6 });
  p.dot(10, 72, 3.4);
  p.ring(50, 57, 8, 8, { w: 1.2 });
  p.line([[50, 49], [50, 65]], { w: 1.2 });
  p.line([[42, 57], [58, 57]], { w: 1.2 });
});
face("c-trap", 34, vio, (p) => {
  p.line([[12, 46], [34, 46]], { w: 2.2 });
  p.line([[66, 46], [88, 46]], { w: 2.2 });
  p.line([[34, 46], [40, 76]], { w: 2 });
  p.line([[66, 46], [60, 76]], { w: 2 });
  p.arrow([[50, 24], [50, 48], [50, 82]], { w: 1.7 });
});
D["c-blank"] = () => {
  reseed(35);
  const p = new Pen(100, 134);
  const dash = (a, b) => {
    const l = Math.hypot(b[0] - a[0], b[1] - a[1]);
    for (let t = 0; t < l - 4; t += 13)
      p.line(
        [[a[0] + ((b[0] - a[0]) * t) / l, a[1] + ((b[1] - a[1]) * t) / l], [a[0] + ((b[0] - a[0]) * (t + 8)) / l, a[1] + ((b[1] - a[1]) * (t + 8)) / l]],
        { w: 1.7 },
      );
  };
  dash([5, 5], [95, 5]);
  dash([95, 5], [95, 129]);
  dash([95, 129], [5, 129]);
  dash([5, 129], [5, 5]);
  p.line([[50, 34], [50, 62]], { w: 2.2 });
  p.line([[36, 48], [64, 48]], { w: 2.2 });
  return p.svg("cd");
};
small("e-next", 36, (p) => {
  const q = [[16, 8], [84, 8], [84, 54], [16, 54], [16, 8]];
  for (let i = 0; i < 4; ++i) {
    const [a, b] = [q[i], q[i + 1]],
      l = Math.hypot(b[0] - a[0], b[1] - a[1]);
    for (let t = 0; t < l - 3; t += 12)
      p.line(
        [
          [a[0] + ((b[0] - a[0]) * t) / l, a[1] + ((b[1] - a[1]) * t) / l],
          [a[0] + (b[0] - a[0]) * Math.min(1, (t + 7) / l), a[1] + (b[1] - a[1]) * Math.min(1, (t + 7) / l)],
        ],
        { w: 1.6 },
      );
  }
  p.line([[50, 21], [50, 41]], { w: 2 });
  p.line([[40, 31], [60, 31]], { w: 2 });
});
// a world, any world: rules in a frame, the lane's four knobs above, its own four below, hits coming out
D.blank = () => {
  reseed(37);
  const p = new Pen(350, 236);
  for (const [a, b] of [[[70, 62], [246, 62]], [[246, 62], [246, 158]], [[246, 158], [70, 158]], [[70, 158], [70, 62]]]) {
    const l = Math.hypot(b[0] - a[0], b[1] - a[1]);
    for (let t = 0; t < l - 5; t += 17)
      p.line(
        [[a[0] + ((b[0] - a[0]) * t) / l, a[1] + ((b[1] - a[1]) * t) / l], [a[0] + ((b[0] - a[0]) * (t + 10)) / l, a[1] + ((b[1] - a[1]) * (t + 10)) / l]],
        { w: 2 },
      );
  }
  p.t(158, 108, "your rules", { a: "middle", z: 24 });
  p.t(158, 132, "tides? bees? a queue?", { a: "middle", z: 16 });
  for (const [y, c] of [[40, "#9fb8c4"], [180, "#d9a441"]])
    for (let i = 0; i < 4; ++i) {
      const x = 92 + i * 44,
        t = -1.57 + J(1.6);
      p.blob(x, y, 11, 11, c, 0.6);
      p.ring(x, y, 11, 11, { w: 1.6 });
      p.line([[x, y], [x + Math.cos(t) * 8, y + Math.sin(t) * 8]], { w: 1.9 });
    }
  p.t(158, 18, "the lane's four, in every world", { a: "middle", z: 16 });
  p.t(158, 214, "up to four knobs of its own", { a: "middle", z: 16 });
  p.arrow([[8, 112], [32, 109], [60, 112]], { w: 1.7 });
  p.t(0, 98, "the clock", { z: 16 });
  p.arrow([[253, 110], [264, 109], [275, 110]], { w: 1.7 });
  // the hits, as steps: the same eight boxes as in D.how
  for (let i = 0; i < 8; ++i) {
    const x = 283 + (i % 4) * 15,
      y = 96 + (i >> 2) * 16;
    if ([2, 4].includes(i)) p.rect(x, y, 11, 11, red, 0.75);
    p.box(x, y, 11, 11, { w: 1.2, over: 1 });
  }
  p.t(311, 146, "hits", { a: "middle", z: 16 });
  return p.svg("sk", "An empty frame for the next world: the clock goes in, your rules run, and hits come out. Above it are the lane's four knobs, the same in every world, and below it up to four of its own.");
};
// Down the page: nine more lanes join the one in the margin, the way back from a shared effect, and the water at the end
D.join = () => {
  reseed(31);
  const p = new Pen(300, 110),
    ten = [red, och, grn, "#c24d6b", blu, "#7d9a4a", "#8b6aa5", "#e08f5a", "#b7657f"];
  p.wash([[6.8, 110], [7, 98], [17, 98], [17.2, 110]], "#5b93b8", 0.6);
  for (const d of [-5.4, 5.4]) p.line([[12 + d * 1.5, 94], [12 + d, 106], [12 + d, 110]], { w: 1.6 });
  p.line([[12, 0], [12, 40], [12, 104]], { w: 4.2, c: "#2f8d88", taper: false });
  ten.forEach((c, i) => p.line(p.curve([[42 + i * 31, 14], [38 + i * 29, 38], [30 + i * 9, 64], [13 + i * 0.6, 88], [12, 106]]), { w: 4, c, op: 0.9, taper: false }));
  p.t(86, 96, "and nine more lanes", { z: 19 });
  return p.svg("join", "Nine more lanes join, each with its own of everything above");
};
D.sea = () => {
  reseed(33);
  const p = new Pen(350, 92);
  p.wash([[0, 34], [350, 34], [350, 90], [0, 90]], "#5b93b8", 0.6);
  for (let i = 0; i < 4; ++i) p.c(Array.from({ length: 12 }, (_, k) => [2 + k * 31, 35 + i * 14 + (k % 2 ? 3 : -3)]), { w: i ? 0.9 : 1.9, op: i ? 0.5 : 1 });
  p.wash([[250, 32], [310, 32], [300, 46], [262, 46]], "#c98a5a", 0.9);
  p.c([[248, 32], [262, 46], [300, 46], [313, 31], [248, 32]], { w: 1.9 });
  p.line([[280, 32], [280, 2]], { w: 1.8 });
  p.wash([[283, 4], [304, 27], [283, 27]], "#fff", 1);
  p.line([[283, 4], [304, 27], [283, 27], [283, 4]], { w: 1.5 });
  return p.svg("sea", "A small boat on the water");
};
// What each knob does, by its name on the screen
const knob = (n, seed, fn) =>
  (D[`k-${n}`] = () => {
    reseed(seed);
    const p = new Pen(80, 48);
    fn(p);
    return p.svg();
  });
const run = (fn, n = 36) => Array.from({ length: n + 1 }, (_, i) => [6 + (68 * i) / n, fn(i / n)]),
  floor = (p, y = 43) => p.line([[4, y], [76, y]], { w: 1.2 }),
  posts = (p, lit) => {
    [[20, 18, red], [40, 30, och], [60, 13, blu]].forEach(([x, h, c], i) => {
      if (i === lit) p.rect(x - 6, 42 - h, 12, h, c, 0.85);
      p.box(x - 6, 42 - h, 12, h, { w: 1.3, op: i === lit ? 1 : 0.45 });
    });
    p.arrow([[lit ? 74 : 6, 28], [lit ? 74 : 6, 10]], { w: 1.4, h: 5 });
    floor(p);
  };
const closing = (p) => {
  p.wash([[6, 17], [44, 17], [54, 17], [70, 42], [6, 42]], grn, 0.5);
  p.c([[6, 17], [26, 17], [44, 17], [54, 19], [63, 31], [71, 42]], { w: 2.1 });
  floor(p);
};
knob("filter", 301, closing);
knob("all-filter", 301, closing);
knob("reso", 302, (p) => {
  p.wash([[6, 26], [38, 26], [50, 7], [58, 24], [68, 42], [6, 42]], grn, 0.5);
  p.c([[6, 26], [24, 26], [38, 24], [50, 6], [58, 24], [70, 42]], { w: 2.1 });
  floor(p);
});
knob("env", 303, (p) => {
  p.c([[8, 42], [16, 12], [24, 10], [44, 32], [72, 41]], { w: 2.1, c: red });
  p.arrow([[16, 40], [16, 18]], { w: 1.3, h: 5 });
  floor(p);
});
knob("env-decay", 304, (p) => {
  p.c([[8, 42], [14, 12], [20, 10], [44, 32], [72, 41]], { w: 2.1, c: red });
  p.arrow([[36, 12], [66, 12]], { w: 1.3, h: 5 });
  floor(p);
});
knob("drive", 305, (p) => {
  p.line(run((t) => 25 - Math.max(-13, Math.min(13, 24 * Math.sin(t * 12.6)))), { w: 2.1, c: red, step: 4 });
  for (const y of [9, 41]) p.line([[4, y], [76, y]], { w: 1, op: 0.5 });
});
knob("bits", 306, (p) => {
  const q = [];
  for (let i = 0; i < 9; ++i) {
    const y = 25 - Math.round(3 * Math.sin(i * 0.8)) * 5.5;
    q.push([7 + i * 7.4, y], [14 + i * 7.4, y]);
  }
  p.line(q, { w: 2.1, c: "#8b6aa5", step: 5, wob: 0.3 });
});
knob("rate", 307, (p) => {
  p.line(run((t) => 25 - 15 * Math.sin(t * 6.28)), { w: 1, op: 0.5 });
  for (let i = 0; i < 9; ++i) {
    const y = 25 - 15 * Math.sin((i / 8) * 6.28);
    p.line([[7 + i * 8.2, 25], [7 + i * 8.2, y]], { w: 1.6, c: "#8b6aa5" });
    p.dot(7 + i * 8.2, y, 2.6, "#8b6aa5");
  }
});
knob("drift", 308, (p) => {
  [[12, -4], [31, 5], [50, -1], [69, 7]].forEach(([x, d]) => {
    p.line([[x, 42], [x, 12]], { w: 1, op: 0.35 });
    p.line([[x + d * 0.7, 42], [x + d * 0.7, 14 + Math.abs(d)]], { w: 3.2, c: och });
  });
  floor(p);
});
knob("level", 309, (p) => {
  p.line([[40, 4], [40, 45]], { w: 1.8 });
  for (let i = 0; i < 5; ++i) p.line([[50, 7 + i * 9], [56, 7 + i * 9]], { w: 1 });
  p.rect(28, 14, 24, 11, och, 0.9);
  p.round(28, 14, 24, 11, 3, { w: 1.6 });
});
knob("pan", 310, (p) => {
  p.arrow([[33, 25], [6, 25]], { w: 1.7 });
  p.arrow([[47, 25], [74, 25]], { w: 1.7 });
  p.blob(29, 25, 8, 8, grn, 0.9);
  p.ring(29, 25, 8.5, 8.5, { w: 1.6 });
});
knob("low", 311, (p) => posts(p, 0));
knob("high", 312, (p) => posts(p, 2));
knob("comp", 313, (p) => {
  [[8, 30], [22, 16], [36, 36], [50, 14], [64, 28]].forEach(([x, h]) => {
    const k = Math.min(h, 20);
    p.rect(x, 42 - k, 8, k, grn, 0.8);
    if (h > 20) p.line([[x + 4, 40 - k], [x + 4, 42 - h]], { w: 1.2, op: 0.5 });
  });
  p.line([[4, 20], [76, 20]], { w: 1.9 });
  floor(p);
});
const bow = (t, k) => 12 + 26 * Math.exp(-((t * 2) % 1) * k);
knob("pump", 314, (p) => {
  p.wash([[6, 42], ...run((t) => bow(t, 5)), [74, 42]], blu, 0.4);
  p.line(run((t) => bow(t, 5), 44), { w: 1.9, step: 4 });
  for (const x of [7, 41]) p.dot(x, 42, 3.8, red);
});
knob("pump-length", 315, (p) => {
  p.wash([[6, 42], ...run((t) => bow(t, 2.4)), [74, 42]], blu, 0.4);
  p.line(run((t) => bow(t, 2.4), 44), { w: 1.9, step: 4 });
  p.arrow([[10, 7], [36, 7]], { w: 1.3, h: 5 });
  for (const x of [7, 41]) p.dot(x, 42, 3.8, red);
});
const echo = (p, x0, n = 5) => {
  for (let i = 0; i < n; ++i) p.line([[x0 + i * 10, 42], [x0 + i * 10, 42 - 34 * 0.68 ** i]], { w: 3.6 - i * 0.4, c: blu });
};
const hall = (p, x) => {
  p.wash([[x, 42], [x, 26], [x + 13, 13], [x + 26, 26], [x + 26, 42]], "#9fb8c4", 0.8);
  p.c([[x, 42], [x, 27], [x + 13, 12], [x + 26, 27], [x + 26, 42]], { w: 1.7 });
};
knob("delay", 316, (p) => {
  echo(p, 18);
  floor(p);
});
knob("reverb", 317, (p) => {
  hall(p, 27);
  p.dot(40, 38, 2.6, red);
  floor(p);
});
knob("into-reverb", 318, (p) => {
  echo(p, 8, 3);
  p.arrow([[34, 32], [46, 32]], { w: 1.4, h: 5 });
  hall(p, 50);
  floor(p);
});
knob("width", 319, (p) => {
  for (const [d, o] of [[9, 1], [17, 0.75], [25, 0.5]]) for (const s of [-1, 1]) p.c([[40 + s * d * 0.8, 25 - d * 0.7], [40 + s * d * 1.25, 25], [40 + s * d * 0.8, 25 + d * 0.7]], { w: 1.7, op: o, c: blu });
  p.dot(40, 25, 4);
});
knob("main", 320, (p) => {
  p.wash([[14, 19], [24, 19], [36, 8], [36, 42], [24, 31], [14, 31]], och, 0.8);
  p.line([[14, 19], [24, 19], [36, 8], [36, 42], [24, 31], [14, 31], [14, 19]], { w: 1.7, step: 7 });
  for (const r of [9, 17, 25]) p.c([[40 + r * 0.5, 25 - r * 0.7], [40 + r, 25], [40 + r * 0.5, 25 + r * 0.7]], { w: 1.6 });
});
// a key's edge, six ways, and an underline
D.caps = () =>
  Array.from({ length: 6 }, (_, i) => {
    reseed(200 + i * 7);
    const p = new Pen(56, 56);
    p.round(4, 4, 48, 48, 8, { w: 2 });
    return p.o.join("");
  });
export default D;
