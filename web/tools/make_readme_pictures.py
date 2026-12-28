#!/usr/bin/env python3
"""Makes the pictures of README.md and of a release's notes in docs/readme/. They are in git: make them again when a
screen in them changes.

    python3 web/tools/make_readme_pictures.py [folly] [mix] [worlds] [rules] [songs]     all, or these

Needs node, Pillow and Chrome (CHROME= picks the binary).

folly.gif is the drawn instrument with its real screen running, mix.gif the mix under a hand, world-NAME.png a card for
each World. The release notes have rules.gif, four Worlds that folly.gif leaves out, and song-NAME.png, a card for each
Starter the start page plays. The screens are played from web/film's scripts by tests/build/film_lessons; the drawing is
web/guide/draw.mjs.
"""
import json, os, re, subprocess, sys, tempfile
from PIL import Image, ImageChops

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUT, TOOL = f"{ROOT}/docs/readme", f"{ROOT}/tests/build/film_lessons"
CHROME = os.environ.get("CHROME") or "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
W, H = 480, 270  # the panel's own dots; the film has four pixels for each
SCALE = 3.8  # pixels a unit of the drawing: its screen is just larger than W x H
SHOWN = ("owls", "tombola", "fireflies", "traffic")  # who comes by in the front picture
RULES = ("sandpile", "ringing", "switchyard", "aftershock")
SECONDS, FPS = 3, 20


def play(script, start, seconds, fps):
    """The screen's pictures from `start` on, and the lane keys lit in each."""
    with tempfile.TemporaryDirectory() as tmp:
        film = subprocess.Popen([TOOL, f"{ROOT}/web/www/data", f"{ROOT}/web/film/{script}.film", f"{tmp}/s.wav", f"{tmp}/e.json"], stdout=subprocess.PIPE)
        frames, size, want = [], 2 * W * 2 * H * 3, {round((start + k / fps) * 30) for k in range(round(seconds * fps))}
        for n in range(10 ** 6):
            raw = film.stdout.read(size)
            if len(raw) < size:
                break
            if n in want:
                frames.append(Image.frombytes("RGB", (2 * W, 2 * H), raw))
        if film.wait():
            sys.exit(f"FAILED: web/film/{script}.film no longer plays")
        with open(f"{tmp}/e.json", encoding="utf-8") as f:
            lights = [(e[0], e[2]) for e in json.load(f)["events"] if e[1] == "l"]
    at = lambda t: next((bits for when, bits in reversed(lights) if when <= t), 0)
    return frames, [at(start + k / fps) for k in range(len(frames))]


def page(html, w, h):
    """A page as a picture: a file beside the site, whose fonts it uses."""
    with tempfile.TemporaryDirectory() as tmp:
        path = f"{ROOT}/web/www/readme-picture.html"
        with open(path, "w", encoding="utf-8") as f:
            f.write(f'<!doctype html><meta charset="utf-8"><link rel="stylesheet" href="site.css"><style>html,body{{margin:0;overflow:hidden;color:#1d2a3a}}</style>{html}')
        try:
            subprocess.run([CHROME, "--headless", "--no-sandbox", "--mute-audio", "--hide-scrollbars", f"--user-data-dir={tmp}/u", f"--screenshot={tmp}/p.png",
                            f"--window-size={w},{h}", "--virtual-time-budget=3000", f"file://{path}"], check=True, capture_output=True, timeout=60)
            return Image.open(f"{tmp}/p.png").convert("RGB")
        finally:
            os.remove(path)


def gif(name, frames, fps, colours=255):
    """One palette for all frames, and a dot that didn't change is left clear, so what stands still is not stored
    again."""
    small = [f.resize((f.width // 4, f.height // 4), Image.NEAREST) for f in frames[::3]]
    sheet = Image.new("RGB", (small[0].width, small[0].height * len(small)))
    for k, f in enumerate(small):
        sheet.paste(f, (0, k * f.height))
    palette = sheet.quantize(colours, Image.Quantize.MEDIANCUT)
    flat = [f.quantize(palette=palette, dither=Image.Dither.NONE) for f in frames]
    out = [flat[0]]
    for a, b in zip(flat, flat[1:]):
        same = ImageChops.difference(*(Image.frombytes("L", p.size, p.tobytes()) for p in (a, b))).point(lambda v: 255 if v == 0 else 0)
        c = b.copy()
        c.paste(255, (0, 0), same)
        out.append(c)
    out[0].save(f"{OUT}/{name}", save_all=True, append_images=out[1:], duration=round(1000 / fps), loop=0, disposal=1, transparency=255, optimize=False)
    print(f"docs/readme/{name}: {frames[0].width} x {frames[0].height}, {len(frames)} pictures, {os.path.getsize(f'{OUT}/{name}') // 1024} KB")


def folly():
    top, w, h = 20, round(350 * SCALE), round(286 * SCALE)
    def drawing(lit):
        svg = subprocess.run(["node", "--input-type=module", "-e", f"import D from '{ROOT}/web/guide/draw.mjs'; console.log(D.hero({{bare: true, lit: {lit}}}))"], check=True, capture_output=True, text=True).stdout
        return page(f'<body style="background:var(--paper)"><div style="position:absolute;left:0;top:{-top * SCALE}px;width:{w}px">{svg}</div>'
                    f'<style>svg{{width:{w}px;height:{354 * SCALE}px;display:block}}</style><p style="position:absolute;margin:0;left:64px;top:-14px;font:400 310px/1.1 Mansalva">Folly</p>', w, h)
    dark, light = drawing("false"), drawing("true")
    k = SCALE * 318 / 272
    x, y = round(16 * SCALE + (80.6 + 110.8 / 2) * k - W / 2), round((122 - top) * SCALE + (32.4 + 62.3 / 2) * k - H / 2)
    frames = []
    for who in SHOWN:
        for screen, lights in zip(*play(f"world-{who}", 4, SECONDS, FPS)):
            f = dark.copy()
            f.paste(screen.resize((W, H), Image.NEAREST), (x, y))
            for lane in range(10):
                if lights >> lane & 1:
                    cx, cy = round(16 * SCALE + (58.6 + 17.2 * lane) * k), round((122 - top) * SCALE + 135 * k)
                    box = (cx - 28, cy - 28, cx + 28, cy + 28)
                    f.paste(light.crop(box), box)
            frames.append(f)
    gif("folly.gif", frames, FPS)


def mix():
    frames, _ = play("page-mix", 0, 14.8, FPS)
    gif("mix.gif", frames, FPS)


def worlds():
    with open(f"{ROOT}/web/guide/words.mjs", encoding="utf-8") as f:
        said = re.findall(r'^  (\w+): \["(#\w+)", "(#\w+)"', f.read().split("export const worlds")[1].split("\n};")[0], re.M)
    for name, paper, ink in said:
        # between the knobs
        screen = play(f"world-{name.lower()}", 9.6, 0.05, 30)[0][0].resize((W, H), Image.NEAREST).crop((0, 46, W, 218)).resize((2 * W, 344), Image.NEAREST)
        card = page(f'<body style="background:{paper};color:{ink}"><p style="position:absolute;margin:0;left:0;right:0;top:362px;text-align:center;font:400 108px/1.1 Mansalva">{name}</p>', 2 * W, 506)
        card.paste(screen, (0, 0))
        card.quantize(128, Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(f"{OUT}/world-{name.lower()}.png")
    print(f"docs/readme/world-*.png: {len(said)}")


def rules():
    gif("rules.gif", [f for who in RULES for f in play(f"world-{who}", 4, SECONDS, FPS)[0]], FPS)


def songs():
    with open(f"{ROOT}/web/guide/words.mjs", encoding="utf-8") as f:
        names = re.findall(r'^  "([^"]+)":', f.read().split("export const songs")[1].split("\n};")[0], re.M)
    for name in names:
        file = "song-" + name.lower().replace(" ", "-")
        screen = play(file, 7, 0.05, 30)[0][0]
        card = page('<style>p{position:absolute;margin:0;left:0;right:0;top:552px;text-align:center;font:400 104px/1.1 Mansalva}'
                    'i{display:inline-block;border:solid transparent;border-width:32px 0 32px 52px;border-left-color:#e8a04c;margin-right:32px}</style>'
                    f'<body style="background:#1b2450;color:#f1ead8"><p><i></i>{name}</p>', 2 * W, 700)
        card.paste(screen, (0, 0))
        card.quantize(128, Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(f"{OUT}/{file}.png")
    print(f"docs/readme/song-*.png: {len(names)}")


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for what in sys.argv[1:] or ("folly", "mix", "worlds", "rules", "songs"):
        {"folly": folly, "mix": mix, "worlds": worlds, "rules": rules, "songs": songs}[what]()
