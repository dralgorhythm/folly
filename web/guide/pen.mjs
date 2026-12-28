// A pen that draws like a hand: every line is a filled shape whose width and path wander a little. The wandering is seeded, so a drawing comes out the same each time.
let seed = 11;
const R = () => (seed = (seed * 48271) % 2147483647) / 2147483647,
  J = (a = 1) => (R() + R() - 1) * a,
  f = (v) => +v.toFixed(1);
// two numbers given in tenths, as short as a path takes them: 12 -3 is 1.2-.3
const tenth = (v) => String(v / 10).replace(/^(-?)0\./, "$1."),
  tenths = ([x, y]) => tenth(x) + (y < 0 ? "" : " ") + tenth(y);
export const reseed = (n) => {
  seed = n;
  for (let i = 0; i < 5; ++i) R();
};
export class Pen {
  constructor(w, h, ink = "currentColor") {
    this.w = w;
    this.h = h;
    this.ink = ink;
    this.o = [];
  }
  even(p, step) {
    const out = [p[0]];
    let carry = 0;
    for (let i = 1; i < p.length; ++i) {
      const [x0, y0] = p[i - 1],
        [x1, y1] = p[i],
        d = Math.hypot(x1 - x0, y1 - y0);
      let t = step - carry;
      while (t < d) {
        out.push([x0 + ((x1 - x0) * t) / d, y0 + ((y1 - y0) * t) / d]);
        t += step;
      }
      carry = d - (t - step);
    }
    const e = p[p.length - 1],
      l = out[out.length - 1];
    if (Math.hypot(e[0] - l[0], e[1] - l[1]) > step * 0.3) out.push(e);
    else out[out.length - 1] = e;
    return out;
  }
  curve(p, n = 10) {
    const o = [],
      g = (i) => p[Math.max(0, Math.min(p.length - 1, i))];
    for (let i = 0; i < p.length - 1; ++i) {
      const [a, b, c, d] = [g(i - 1), g(i), g(i + 1), g(i + 2)];
      for (let k = 0; k < n; ++k) {
        const t = k / n,
          t2 = t * t,
          t3 = t2 * t;
        o.push([0, 1].map((q) => 0.5 * (2 * b[q] + (c[q] - a[q]) * t + (2 * a[q] - 5 * b[q] + 4 * c[q] - d[q]) * t2 + (3 * b[q] - a[q] - 3 * c[q] + d[q]) * t3)));
      }
    }
    o.push(p[p.length - 1]);
    return o;
  }
  // a stroke through points
  line(p, { w = 1.6, c = this.ink, wob = 0.8, op, taper = true, step = 9 } = {}) {
    const len = p.reduce((s, q, i) => (i ? s + Math.hypot(q[0] - p[i - 1][0], q[1] - p[i - 1][1]) : 0), 0);
    if (len < 1) return this;
    const s = this.even(p, Math.min(step, Math.max(2.5, len / 4))),
      a = [],
      b = [];
    let drift = 0;
    s.forEach(([x, y], i) => {
      const [px, py] = s[Math.max(0, i - 1)],
        [nx, ny] = s[Math.min(s.length - 1, i + 1)],
        l = Math.hypot(nx - px, ny - py) || 1,
        ux = -(ny - py) / l,
        uy = (nx - px) / l;
      drift = drift * 0.7 + J(wob * 0.7);
      const e = Math.min(i, s.length - 1 - i),
        k = ((taper ? Math.min(1, 0.45 + e * 0.3) : 1) * (1 + J(0.28)) * w) / 2;
      a.push([x + ux * (drift + k), y + uy * (drift + k)]);
      b.push([x + ux * (drift - k), y + uy * (drift - k)]);
    });
    this.o.push(`<path d="${this.smooth([...a, ...b.reverse()])}" fill="${c}"${op ? ` opacity="${op}"` : ""}/>`);
    return this;
  }
  // A closed curve through the middles of p's sides, each corner the control point of its piece. `t` leaves the control point out: SVG mirrors the last one, and
  // because every end is a middle, the mirrored point is the next corner. Whole tenths, each end picked from the control point SVG will have, so rounding does not add up.
  smooth(p) {
    const T = (v) => Math.round(v * 10),
      n = p.length,
      mid = (c, q) => c.map((v, k) => Math.round((v + q[k] * 10) / 2));
    let c = p[0].map(T),
      at = mid(p[n - 1].map(T), p[0]),
      d = `M${tenths(at)}q${tenths([c[0] - at[0], c[1] - at[1]])}`;
    for (let i = 0; i < n; ++i) {
      const to = mid(c, p[(i + 1) % n]),
        step = tenths([to[0] - at[0], to[1] - at[1]]);
      d += i === 1 ? "t" + step : /^-/.test(step) ? step : " " + step;
      c = [2 * to[0] - c[0], 2 * to[1] - c[1]];
      at = to;
    }
    return d + "z";
  }
  c(p, o) {
    return this.line(this.curve(p), { step: 6, ...o });
  }
  ring(x, y, rx, ry = rx, o = {}) {
    const n = Math.max(12, Math.round((rx + ry) / 1.6)),
      st = R() * 6.28,
      over = 0.25 + R() * 0.25,
      p = [];
    for (let i = 0; i <= n * (1 + over / 6.28); ++i) {
      const t = st + (i / n) * 6.283,
        g = 1 + (i / n) * J(0.05);
      p.push([x + Math.cos(t) * rx * g, y + Math.sin(t) * ry * g]);
    }
    return this.line(p, { step: Math.max(2, (rx + ry) / 5), wob: Math.min(0.7, rx / 16), ...o });
  }
  box(x, y, w, h, o = {}) {
    const e = o.over ?? 2,
      q = () => J(1);
    this.line([[x - e, y + q()], [x + w + e, y + q()]], o);
    this.line([[x + w + q(), y - e], [x + w + q(), y + h + e]], o);
    this.line([[x + w + e, y + h + q()], [x - e, y + h + q()]], o);
    return this.line([[x + q(), y + h + e], [x + q(), y - e]], o);
  }
  round(x, y, w, h, r, o = {}) {
    const p = [],
      arc = (cx, cy, a) => {
        for (let i = 0; i <= 5; ++i) p.push([cx + Math.cos(a + i * 0.314) * r, cy + Math.sin(a + i * 0.314) * r]);
      };
    p.push([x + w * 0.4, y]);
    arc(x + w - r, y + r, -1.571);
    arc(x + w - r, y + h - r, 0);
    arc(x + r, y + h - r, 1.571);
    arc(x + r, y + r, 3.142);
    p.push([x + w * 0.4 + 5, y + J(1)]);
    return this.line(p, { step: Math.max(4, Math.min(9, r)), ...o });
  }
  dot(x, y, r, c = this.ink, op) {
    const p = [];
    for (let i = 0; i < 9; ++i) p.push([x + Math.cos(i * 0.698) * r * (1 + J(0.16)), y + Math.sin(i * 0.698) * r * (1 + J(0.16))]);
    this.o.push(`<path d="${this.smooth(p)}" fill="${c}"${op ? ` opacity="${op}"` : ""}/>`);
    return this;
  }
  // watercolour: two loose layers and a darker edge where it dried
  wash(p, c, op = 0.5) {
    const g = this.even([...p, p[0]], 13).slice(0, -1);
    for (const [d, o] of [[2.6, 0.6], [1.6, 0.5]]) {
      const q = g.map(([x, y]) => [x + J(d) + 1, y + J(d) + 1]);
      this.o.push(`<path d="${this.smooth(q)}" fill="${c}" opacity="${f(op * o * 10) / 10}"${d < 2 ? ` stroke="${c}" stroke-width="1.2" stroke-opacity=".7"` : ""}/>`);
    }
    return this;
  }
  blob(x, y, rx, ry, c, op) {
    const p = [];
    for (let i = 0; i < 26; ++i) p.push([x + Math.cos(i * 0.2417) * rx, y + Math.sin(i * 0.2417) * ry]);
    return this.wash(p, c, op);
  }
  rect(x, y, w, h, c, op) {
    return this.wash([[x, y], [x + w, y], [x + w, y + h], [x, y + h]], c, op);
  }
  // hatching, inside a test
  hatch(x, y, w, h, { gap = 5, c = this.ink, wd = 0.9, op, inside = () => true } = {}) {
    for (let k = gap; k < w + h; k += gap + J(0.8)) {
      const p = [];
      for (let t = 0; t <= 1; t += 0.04) {
        const q = [x + k - t * h, y + t * h];
        if (q[0] >= x && q[0] <= x + w && inside(...q)) p.push(q);
      }
      if (p.length > 1) this.line([p[0], p[p.length - 1]], { w: wd, c, op, wob: 0.3, step: 14 });
    }
    return this;
  }
  arrow(p, o = {}) {
    const q = p.length > 2 ? this.curve(p) : p;
    this.line(q, { step: 7, ...o });
    const [x, y] = q[q.length - 1],
      [a, b] = q[Math.max(0, q.length - 4)],
      t = Math.atan2(y - b, x - a),
      h = o.h || 7;
    for (const s of [2.6, -2.6])
      this.line([[x + Math.cos(t + s) * h, y + Math.sin(t + s) * h], [x, y]], { ...o, taper: false, wob: 0.2 });
    return this;
  }
  brace(x0, y0, x1, y1, d = 5, o = {}) {
    const l = Math.hypot(x1 - x0, y1 - y0),
      ux = (-(y1 - y0) / l) * d,
      uy = ((x1 - x0) / l) * d;
    return this.line([[x0 + ux, y0 + uy], [x0, y0], [x1, y1], [x1 + ux, y1 + uy]], { w: 1.2, step: 12, wob: 0.4, ...o });
  }
  t(x, y, s, { a = "start", z = 16, c = this.ink, r = 0, b } = {}) {
    this.o.push(
      `<text x="${f(x)}" y="${f(y)}"${a === "start" ? "" : ` text-anchor="${a}"`} font-size="${z}"${c === "currentColor" ? "" : ` fill="${c}"`}${r ? ` transform="rotate(${r} ${f(x)} ${f(y)})"` : ""}${b ? ' class="k"' : ""}>${s}</text>`,
    );
    return this;
  }
  // a knob's name in its box, with what it does after it
  k(x, y, name, s = "", { a = "start", z = 15 } = {}) {
    return this.t(x, y, `<tspan class="k">${name}</tspan>${s ? " " + s : ""}`, { a, z });
  }
  svg(cls = "", label = "") {
    return `<svg class="${cls}" viewBox="0 0 ${this.w} ${this.h}" ${label ? `role="img" aria-label="${label}"` : 'aria-hidden="true"'}>${this.o.join("")}</svg>`;
  }
}
export { R, J };
