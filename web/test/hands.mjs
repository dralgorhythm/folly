// Every gesture of the panel made by each hand a player may have: fingers, a mouse alone, and a computer keyboard. The rows are the firmware's own
// (facts.json, from app/KeyMap.h), so a new gesture is tried here without a line added, and a new KIND of gesture (app/KeyMap.h, How) fails until
// each hand knows a way to make it. What is checked is what reaches the firmware: the same keys going down and coming up as on the instrument. The
// page's plate is built again with a listener in the engine's place, so this needs no engine.
import fs from "node:fs";
import path from "node:path";

export async function hands({ root, call, ev, ok, goto, viewport, freshTab }) {
  const facts = JSON.parse(fs.readFileSync(path.join(root, "web/manual/facts.json"), "utf8"));
  await viewport(1400, 950);
  await goto("online.html");
  const setUp = `(() => {
    window.__sent = [];
    plateKeyboard.on = false;   // (the page's own listener stays on its own plate, which is gone)
    buildPlate({ send: (m) => __sent.push(m.cmd === "key" ? "k" + m.k + (m.down ? "+" : "-") : m.cmd === "layer" ? "l" + m.i + (m.down ? "+" : "-") : m.cmd === "knob" ? "turn" : m.cmd),   // (a knob whose value has a place says where it is dragged to, any other its steps: one turn by the hand)
      startAudio() {}, master: () => ({ value: 100, dispatchEvent() {} }) });
    return 1;
  })()`;
  const places = `Object.fromEntries(Object.entries(plateKeys).map(([name, k]) => { const r = k.el.getBoundingClientRect(); return [k.k !== undefined ? "k" + k.k : name.startsWith("LAYER ") ? "l" + (name.slice(6) - 1) : name, { name, x: r.x + r.width / 2, y: r.y + r.height / 2 }]; }))`;
  await ev(setUp);
  let at = await ev(places);
  const byName = await ev("KEYMAP");
  const SHIFT = "k30", REC = "k2", TEMP = "k14", KNOBS = "k31";
  const lane = (i) => "l" + i;

  // ---- the three hands: down, up, and turning a knob while keys are held
  const mouse = (type, k, button = "left", dy = 0) => call("Input.dispatchMouseEvent", { type, x: at[k].x, y: at[k].y + dy, button, buttons: type === "mouseReleased" ? 0 : button === "right" ? 2 : 1, clickCount: 1, pointerType: "mouse" });
  const click = async (k, button) => { await mouse("mousePressed", k, button); await mouse("mouseReleased", k, button); };
  const fingers = [];
  const touch = (type, on = fingers) => call("Input.dispatchTouchEvent", { type, touchPoints: on.map((f) => ({ x: f.x, y: f.y, id: f.id })) });
  const codeOf = (k) => {
    const key = Object.keys(byName).find((c) => byName[c] === at[k].name);
    ok(key !== undefined, `keyboard: ${at[k].name} has a computer key`);
    if (key === undefined) return null;
    return { key, code: /^[a-z]$/.test(key) ? "Key" + key.toUpperCase() : /^\d$/.test(key) ? "Digit" + key : key === " " ? "Space" : key === "Shift" ? "ShiftLeft" : key };
  };
  const HANDS = {
    touch: {
      down: async (k) => { fingers.push({ ...at[k], k, id: fingers.length ? Math.max(...fingers.map((f) => f.id)) + 1 : 0 }); await touch("touchStart"); },
      up: async (k) => { await touch("touchEnd", fingers.splice(fingers.findIndex((f) => f.k === k), 1)); },   // (touchEnd takes the fingers that are lifted)
      turn: async (k) => { await HANDS.touch.down(k); fingers.at(-1).y -= 24; await touch("touchMove"); await HANDS.touch.up(k); },
    },
    // one pointer: what is held while another key is pressed is pinned with the right button, and clicked to let it go
    mouse: {
      down: (k) => click(k, "right"),
      up: (k) => click(k),
      tap: (k) => click(k),
      turn: async (k) => { await mouse("mousePressed", k); await mouse("mouseMoved", k, "left", -24); await mouse("mouseReleased", k, "left", -24); },
    },
    keyboard: {
      down: async (k) => { const c = codeOf(k); if (c) await call("Input.dispatchKeyEvent", { type: "rawKeyDown", ...c }); },
      up: async (k) => { const c = codeOf(k); if (c) await call("Input.dispatchKeyEvent", { type: "keyUp", ...c }); },
      turn: (k) => HANDS.mouse.turn(k),   // (the other hand's)
    },
  };
  for (const h of Object.values(HANDS)) h.tap ??= async (k) => { await h.down(k); await h.up(k); };

  const press = (k) => [k + "+", k + "-"], during = (hold, inner) => [hold + "+", ...inner, hold + "-"];
  const tried = async (what, make, want) => {
    await ev("__sent.length = 0; document.activeElement.blur()");   // (a knob that was just turned has the arrow keys until a key is pressed)
    await make();
    const got = await ev(`__sent.filter((m, i) => m !== "turn" || __sent[i - 1] !== m)`);   // (a knob's turn is many steps: once is enough)
    ok(got.join(" ") === want.join(" "), `${what}: the firmware is told "${got.join(" ")}", and on the instrument it is "${want.join(" ")}"`);
  };
  const WITH = { "SHIFT +": SHIFT, "REC held +": REC, "TEMP held +": TEMP };
  const ways = {
    press: (h, k) => [() => h.tap(k), press(k)],
    twice: (h, k) => [async () => { await h.tap(k); await h.tap(k); }, [...press(k), ...press(k)]],
    hold: (h, k) => [async () => { await h.down(k); await h.up(k); }, press(k)],
  };
  for (const [how, first] of Object.entries(WITH)) ways[how] = (h, k) => [async () => { await h.down(first); await h.tap(k); await h.up(first); }, during(first, press(k))];

  for (const [hand, h] of Object.entries(HANDS)) {
    for (const g of facts.gestures) {
      const k = g.key < 0 ? lane(4) : "k" + g.key;
      if (!at[k]) { ok(false, `the plate has no key ${g.key} (${g.does})`); continue; }
      if (!ways[g.how]) { ok(false, `${hand}: no way to make "${g.how}" yet (${g.does}): say in web/test/hands.mjs how this hand does it`); continue; }
      const [make, want] = ways[g.how](h, k);
      await tried(`${hand}, ${g.how} ${at[k].name} (${g.where}: ${g.does})`, make, want);
    }
    // two hands: any key held while a lane key, another key or a knob is used, and the hand's cards, three keys at once
    for (const k of Object.keys(at).filter((k) => /^[kl]/.test(k))) {
      const other = k === lane(3) ? lane(5) : lane(3);
      await tried(`${hand}, ${at[k].name} held with a lane key and a knob`, async () => { await h.down(k); await h.tap(other); await h.turn("T2"); await h.up(k); }, during(k, [...press(other), "turn"]));
    }
    await tried(`${hand}, KNOBS and SHIFT held with two lane keys`, async () => { await h.down(KNOBS); await h.down(SHIFT); await h.tap(lane(0)); await h.tap(lane(1)); await h.up(SHIFT); await h.up(KNOBS); },
      during(KNOBS, during(SHIFT, [...press(lane(0)), ...press(lane(1))])));
  }

  // the mouse's short cut: SHIFT clicked holds for one key
  await tried("mouse, SHIFT clicked, then COPY", async () => { await click(SHIFT); await click("k9"); }, during(SHIFT, press("k9")));
  await tried("mouse, SHIFT clicked twice", async () => { await click(SHIFT); await click(SHIFT); }, press(SHIFT));
  // one key held two ways is one key: it goes down once, and comes up with the last
  await tried("FILL held by a finger and by its computer key", async () => { await HANDS.touch.down("k13"); await HANDS.keyboard.down("k13"); await HANDS.touch.up("k13"); await HANDS.keyboard.up("k13"); }, press("k13"));
  // a page that is left lets go of everything
  await tried("a pinned key when the page is left", async () => { await click("k13", "right"); await ev(`dispatchEvent(new Event("blur")); 1`); }, press("k13"));
  ok(await ev(`document.querySelectorAll("#plate .down, #plate .pinned").length`) === 0, "hands: every key is up at the end");

  // an upright phone with "All keys" out: one finger holds any key and another turns a knob, and the keys stay out until the first is lifted
  await freshTab();
  await viewport(390, 844, true);
  await goto("online.html");
  await ev(setUp);
  for (const k of Object.keys(at).filter((k) => k[0] === "k")) {
    at = await ev(`document.querySelector("#plate").classList.add("open"); ${places}`);
    await tried(`phone, all keys: ${at[k].name} held and a knob turned`, async () => { await HANDS.touch.down(k); await HANDS.touch.turn("B2"); await HANDS.touch.up(k); }, during(k, ["turn"]));
  }
}
