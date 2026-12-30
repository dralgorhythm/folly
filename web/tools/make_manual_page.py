#!/usr/bin/env python3
"""Makes the manual (web/www/manual.html) and the credits page (web/www/credits.html) from web/manual. Neither page is in git: web/serve.py and
tools/make_site_zip.sh make them, so two PRs that change the controls never conflict here.

    manual.md, credits.md   the chapters, in a small Markdown with {{tokens}} for anything the firmware decides
    words.txt               what each knob, world, engine and message means, one line each
    facts.json              the firmware's own tables (tests/build/manual_facts_test writes it)
and from docs/CONTROLS.md (every knob on every page), docs/INSTALL.txt, THIRD_PARTY_NOTICES.md and web/www/panel.js (the front panel).

    python3 web/tools/make_manual_page.py             write both pages
    python3 web/tools/make_manual_page.py --check     write nothing; fail on a name the firmware no longer has, or a new one with no words (tools/check_all.sh)
    python3 web/tools/make_manual_page.py --release   write both, and fail on what may wait until a release: pictures, the draft mark
    python3 web/tools/make_manual_page.py --shots     draw the pictures the chapters use (needs tests/build/render_shots and Pillow)
    python3 web/tools/make_manual_page.py --self-test

A key, knob, page or message is never typed into a chapter: {{key:PROJECTS}} prints the cap as KeyMap.h has it, and a name the firmware no longer
has stops the build with the line to change. So after a change to the controls:
    DBOY_UPDATE_GOLDEN=1 tests/build/manual_facts_test && python3 web/tools/make_manual_page.py --check

Tokens: {{key:NAME}} {{knob:PAGE/LABEL}} (PAGE: a page, a page and face "BODY FILTER", an engine, a world, or a facts.json screen)
{{n:lanes}} {{word:lanes}} (the number, as a word) {{list:PRISM/MODEL}} {{toast:NoCard}} {{ref:chapter}} {{shot:state|caption}}
Tables: {{panel}} {{sheet}} {{keys}} {{knobs:PAGE}} {{knobs:PAGE/FACE|title}} {{screen:NAME|title|words section}} {{engine:PRISM}} {{worlds}} {{engines}} {{points}} {{models:DELAY}} {{cards:Starter}} {{messages}}
{{install:HEADING}} {{notices}} {{mdtable:docs/MIDI.md}} {{include:credits.md}}
A line `:::web` or `:::paper` opens a part that is only on the page or only in the PDF, for what has a page of its own on the site; `:::` closes it."""
import html, json, os, re, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SRC, WWW = f"{ROOT}/web/manual", f"{ROOT}/web/www"
SHOTS = "manual/screens"   # under web/www, one PNG per render_screens state
NUMBERS = "no one two three four five six seven eight nine ten eleven twelve".split()
MOST_WORDS = 29500   # on the page and in the PDF, tables and all: what keeps the manual short enough to read
NAMELESS = ("LANE UP", "LANE DOWN", "FACE BACK", "FACE ON")   # + - and the arrows do what the page says, so only the cap is shown
POSITION = {"LEFT": "left", "TOP": "top", "MIDDLE": "middle", "RIGHT": "right"}
esc = html.escape


class Wrong(Exception):
    """A chapter names something the firmware does not have, or a source is not what this reads."""


def read(path):
    with open(f"{ROOT}/{path}", encoding="utf-8") as f:
        return f.read()


VERSION = read("docs/VERSION.txt").strip()


def split_head(text):
    """A chapter file's `name: value` head and its numbered lines. The head may be empty: a release takes out the draft line, the only one manual.md has."""
    top = re.match(r"((?:\w+: .*\n)*)---\n", text)
    head, start = (top[1], top.end()) if top else ("", 0)
    return dict(line.split(": ", 1) for line in head.splitlines()), list(enumerate(text[start:].splitlines(), text.count("\n", 0, start) + 1))


class Words:
    """words.txt: `[section]` lines, then `NAME: what it is`. A line nobody asked for is an error: what it described is gone."""

    def __init__(self, text):
        self.lines, self.used, self.missing = {}, set(), []
        section = None
        for n, line in enumerate(text.splitlines(), 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("["):
                section = line.strip("[]")
                continue
            name, colon, words = line.partition(": ")
            if section == "messages" and not colon and line.endswith(":"):   # the screen's own words say it all
                name, colon = line[:-1], ":"
            if not colon or section is None or (section, name) in self.lines:
                raise Wrong(f"words.txt:{n}: wants a new `NAME: words` under a [section]: {line}")
            self.lines[section, name] = words

    def get(self, name, *sections):
        """The words for `name` in the first of `sections` that has it."""
        for s in sections:
            if (s, name) in self.lines:
                self.used.add((s, name))
                return self.lines[s, name]
        self.missing.append(f"[{sections[0]}] {name}")
        return ""

    def unused(self):
        return [f"[{s}] {n}" for s, n in self.lines if (s, n) not in self.used]


class Controls:
    """docs/CONTROLS.md: rows of (page, face, lane, the eight knob labels, "" for a knob that does nothing)."""

    def __init__(self, text):
        self.rows = []
        for line in text.splitlines():
            cells = [c.strip() for c in line.strip("|").split("|")]
            if not line.startswith("| ") or len(cells) != 5 or cells[0] == "Page":
                continue
            knobs = [self.label(k) for half in cells[3:] for k in half.split(" · ")]
            if len(knobs) != 8:
                raise Wrong(f"docs/CONTROLS.md: not eight knobs: {line}")
            self.rows.append((cells[0], cells[1], cells[2], knobs))
        if not self.rows:
            raise Wrong("docs/CONTROLS.md has no rows this reads")

    @staticmethod
    def label(k):
        k = k.strip().strip("*").replace(" (SHIFT: more)", "")
        return "" if k == "—" else re.sub(r" G?\d+(?= IN$|$)", "", k)   # (MIX's "LEVEL 1" is lane 1's LEVEL, the song page's "BARS G1" Ground 1's BARS)

    def faces(self, page, lane=None):
        return [r for r in self.rows if r[0] == page and (lane is None or r[2] == lane)]


class Manual:
    def __init__(self):
        self.facts = json.loads(read("web/manual/facts.json"))
        self.controls = Controls(read("docs/CONTROLS.md"))
        self.words = Words(read("web/manual/words.txt"))
        self.keys = {k["name"]: k for k in self.facts["keys"]}
        self.by_id = {k["key"]: k for k in self.facts["keys"]}
        self.worlds = [w for w in self.facts["worlds"] if all(w["knobs"])]   # (not Transport: it has readings only)
        self.prints = {k["print"]: k["panel"] for k in self.facts["keys"] if len(k["panel"]) > 1}
        js = read("web/www/panel.js")
        self.glyphs = dict(re.findall(r"^  (\w+): '(<.*>)',$", js, re.M))
        dots = "".join(f'<circle cx="{x}" cy="{y}" r="5"/>' for y in (26, 50, 74) for x in (26, 50, 74))
        self.glyphs["grid"] = f'<g fill="currentColor" stroke="none">{dots}</g>'   # (panel.js draws the nine dots in a loop)
        self.places = [(int(k), int(x), int(y)) for k, x, y in re.findall(r"\[(\d+), (\d+), (\d+), (?:glyph|letter)\(", js)] + [(31, 309, 890)]
        self.shots, self.shot_used, self.chapters = json.loads(read("web/manual/shots.json")) if os.path.exists(f"{SRC}/shots.json") else {}, [], []
        self.printed = []   # the envelope pages shown once for several engines
        self.page_named, self.links = set(), set()

    # ---- pieces of text
    def glyph(self, panel):
        if len(panel) == 1:
            return esc(panel)
        if panel not in self.glyphs:
            raise Wrong(f"web/www/panel.js draws no {panel}")
        return f'<svg class="g" aria-hidden="true"><use href="#g-{panel}"/></svg>'

    def key(self, name):
        k = self.keys.get(name)
        if not k:
            raise Wrong(f"no key is called {name} (they are {', '.join(self.keys)})")
        at = POSITION[k["at"]] + " " if k["at"] else ""
        spoken = "" if len(k["panel"]) == 1 else f'<span class="sr">{esc(k["words"].split(" (")[0])} </span>'
        return f'<kbd class="k"><i>{self.glyph(k["panel"])}</i>{spoken}{at}{"" if name in NAMELESS else f"<b>{esc(name)}</b>"}</kbd>'

    def knob(self, arg):
        place, _, label = arg.partition("/")
        for page, face, lane, knobs in self.controls.rows:
            if label in knobs and place in (page, f"{page} {face}", lane):
                break
        else:
            known = self.facts["screens"].get(place, []) + [k for w in self.worlds if place in (w["name"], "WORLD") for k in w["knobs"]]
            if label not in [re.sub(r" \d+(?= IN$|$)", "", k) for k in known]:
                raise Wrong(f"{place} has no knob {label}")
        return f'<kbd class="kn">{esc(label)}</kbd>'

    def screen_words(self, text):
        """A message as the screen says it: its key glyphs drawn, a number or a name it carries as an ellipsis."""
        return f'<b class="scr">{"".join(self.glyph(self.prints[c]) if c in self.prints and ord(c) > 127 else "…" if c in "#@" else esc(c) for c in text)}</b>'

    def toast(self, name):
        if name not in self.facts["errors"]:
            raise Wrong(f"no message {name} (app/Toasts.h FOLLY_ERRORS)")
        return self.screen_words(self.facts["errors"][name])

    def number(self, name):
        if name not in self.facts["numbers"]:
            raise Wrong(f"no number {name} (they are {', '.join(self.facts['numbers'])})")
        return self.facts["numbers"][name]

    def choices(self, name):
        rows = self.facts["lists"].get(name) or ([m[0] for m in self.facts["models"].get(name, [])])
        if not rows:
            raise Wrong(f"no list {name}")
        return ", ".join(f'<b class="scr">{esc(c)}</b>' for c in rows)

    def ref(self, target):
        self.links.add(target)
        title = next((t for i, t in self.chapters if i == target), None)
        if not title:
            raise Wrong(f"no chapter {target}")
        return f'<a href="#{target}">{esc(title)}</a><span class="pref">, page <span data-page-of="{target}"></span></span>'

    def shot(self, arg):
        state, _, caption = arg.partition("|")
        self.shot_used.append(state)
        return (f'<figure class="shot"><div class="fr"><img src="{SHOTS}/{state}.png" alt="{esc(re.sub("<[^>]*>", "", caption) or state)}" width="960" height="540" loading="lazy"></div>'
                + (f"<figcaption>{caption}</figcaption>" if caption else "") + "</figure>")

    # ---- tables
    def grid(self, title, knobs, *sections):
        """Eight knobs as they sit: four above the screen, four below."""
        cells = []
        for k in knobs:
            drawn = k in self.prints and ord(k[0]) > 127   # (a cell that shows a key, as SOUNDS' three bars: its words are under the key's name)
            words = self.words.get(next(c["name"] for c in self.facts["keys"] if c["print"] == k) if drawn else k, *sections) if k else ""
            cells.append(f"<li><b>{self.glyph(self.prints[k]) if drawn else esc(k)}</b><span>{self.inline(words)}</span></li>" if k else '<li class="no" aria-hidden="true"></li>')
        rows = [cells[:4], cells[4:]]
        body = "".join(f'<ul class="{side}">{"".join(r)}</ul>' for side, r in zip(("top", "low"), rows) if any('class="no"' not in c for c in r))
        return f'<div class="knobs"><h4>{esc(title)}</h4>{body}</div>'

    def knobs(self, arg):
        arg, _, name = arg.partition("|")
        page, _, only = arg.partition("/")
        rows, out, seen = self.controls.faces(page), [], []
        if not rows:
            raise Wrong(f"no page {page} in docs/CONTROLS.md")
        self.page_named.add(page)
        for _, face, lane, knobs in rows:
            if (only and face != only) or lane not in ("any", "SAMPLER") or knobs in seen or not any(knobs):
                continue
            seen.append(knobs)
            title = name or (page if face == page else f"{page}, {face}")
            same = next((r[3] for r in rows if r[1] == face and r[2] == "any"), None)
            if lane != "any" and same:   # only what a sampler lane has in place of the synth lane's
                title, knobs = f"{title}: on a sampler lane, instead", [k for k in knobs if k and k not in same]
            out.append(self.grid(title, knobs + [""] * (8 - len(knobs)), f"{page} {face}", page))
        if not out:
            raise Wrong(f"{page} has no face {only}")
        return "".join(out)

    def screen(self, arg):
        name, _, title = arg.partition("|")
        title, _, also = title.partition("|")   # (a words section to look in after the screen's own)
        if name not in self.facts["screens"]:
            raise Wrong(f"no screen {name} in facts.json")
        self.page_named.add(name.split()[0])
        knobs = [re.sub(r" \d+(?= IN$|$)", "", k) for k in self.facts["screens"][name]]
        return self.grid(title or name, knobs, name, name.split()[0], *filter(None, [also]))

    def engine(self, name):
        """One engine's own pages: everything but the COLOUR page every lane shares. `DRUM/ENVELOPE` is that one page, and an engine
        after it with the same knobs there doesn't print them again."""
        name, _, only = name.partition("/")
        rows = [r for r in self.controls.faces("EXCITE", name) + self.controls.faces("BODY", name) + self.controls.faces("COLOUR", name) if r[1] != "COLOUR"]
        if not rows:
            raise Wrong(f"no engine {name} in docs/CONTROLS.md")
        self.page_named.update(("EXCITE", "BODY"))
        if only:
            rows = [r for r in rows if r[1] == only]
            if not rows:
                raise Wrong(f"engine {name} has no page {only}")
            self.printed.extend((r[1], r[3]) for r in rows)
        else:
            rows = [r for r in rows if (r[1], r[3]) not in self.printed]
        return "".join(self.grid(page if face == page else f"{page}, {face}", knobs, f"{name} {face}", name) for page, face, _, knobs in rows)

    @staticmethod
    def table(head, rows):
        return ('<div class="scroll"><table class="ref"><thead><tr>' + "".join(f"<th>{h}</th>" for h in head) + "</tr></thead><tbody>"
                + "".join("<tr>" + "".join(f"<td{' class=nm' if i == 0 else ''}>{c}</td>" for i, c in enumerate(r)) + "</tr>" for r in rows) + "</tbody></table></div>")

    def key_table(self):
        """Every key and what it does: the pages by name, then the rows of KeyMap.h."""
        out = []
        for left, title in ((True, "Left of the screen"), (False, "Right of the screen, and the lane keys")):
            rows = []
            for k in [k for k in self.facts["keys"] if k["left"] == left] + ([] if left else [{"key": -1}]):
                does = [g for g in self.facts["gestures"] if g["key"] == k["key"]]
                lines = [] if k["key"] < 0 or not k["page"] or any(g["how"] == "press" and g["where"] == "anywhere" for g in does) else \
                    [f"opens {esc(k['name'])}; again: the page before" if k["built"] else "not built yet"]
                for g in does:
                    where = "" if g["where"] == "anywhere" else f' <span class="dim">on {esc(g["where"])}</span>'
                    lines.append(f'<b class="how">{esc(g["how"])}</b>{where} {esc(g["does"])}' + ("" if g["built"] else " (not built yet)"))
                rows.append(((self.key(k["name"]) if k["key"] >= 0 else '<kbd class="k lk"><b>LANE KEYS</b></kbd>'), "<br>".join(lines)))
            out.append(f"<h3>{title}</h3>" + self.table(("Key", "What it does"), rows))
        return "".join(out)

    def world_table(self):
        out = []
        for w in self.worlds:
            chans = w["channels"]
            ends = f"{chans[0]} to {chans[-1]}" if len(chans) > 4 else ", ".join(chans)
            shot = self.shot(f"world_{w['name'].lower()}|")
            knobs = "".join(f"<li><b>{esc(k)}</b><span>{self.inline(self.words.get(k, w['name']))}</span></li>" for k in w["knobs"])
            out.append(f'<div class="side world">{shot}<div class="say"><h3 id="world-{w["name"].lower()}">{esc(w["name"])}</h3><p>{self.inline(self.words.get(w["name"], "worlds"))}</p>'
                       f'<ul class="kl">{knobs}</ul>' + (f'<p class="dim">Parts: {esc(ends)}</p>' if chans else "") + '</div></div>')
        return "".join(out)

    def named(self, section, names):
        return self.table(("Name", "What it is"), [(esc(n), self.inline(self.words.get(n, section))) for n in names])

    def models(self, effect):
        rows = self.facts["models"].get(effect)
        if not rows:
            raise Wrong(f"no models of {effect}")
        return self.table(("Model", "What it does", "Its CHARACTER knob"), [(esc(n), self.inline(self.words.get(n, effect)), esc(c)) for n, c in rows])

    def cards(self, suit):
        rows = [c for c in self.facts["cards"] if c["suit"] == suit]
        if not rows:
            raise Wrong(f"no cards of {suit}")
        return self.table(("Card", "", "What it does"), [(esc(c["name"]), f"<i>{esc(c['line'])}</i>", esc(c["plain"])) for c in rows])

    def messages(self):
        return self.table(("The screen says", "What to do"), [(self.toast(i), self.inline(self.words.get(i, "messages"))) for i in self.facts["errors"]])

    def points(self):
        """What each engine lets a mover turn beside what every sound has."""
        return self.table(("Engine", "Its own"), [(e, ", ".join(f'<b class="scr">{esc(k)}</b>' for k in names)) for e, names in self.facts["points"].items()])

    def mdtable(self, path):
        """The first table of one of the project's own documents."""
        rows = [[self.inline(c.strip().replace("*", "")) for c in line.strip().strip("|").split("|")] for line in re.search(r"(?:^\|.*\n)+", read(path), re.M).group(0).splitlines()]
        return self.table(rows[0], rows[2:])

    def names(self):
        """The words other machines use, beside Folly's: a table, and what the page's search knows them by."""
        rows = []
        for (section, name), line in self.words.lines.items():
            if section == "names":
                self.words.used.add((section, name))
                ref, words = line.split("|", 1)
                rows.append(f'<tr id="word-{re.sub("[^a-z0-9]+", "-", name.lower())}"><td class="nm">{esc(name)}</td><td>{esc(words)}</td><td>{self.inline(ref)}</td></tr>')
        return '<table class="ref"><thead><tr><th>Elsewhere</th><th>In Folly</th><th>Where</th></tr></thead><tbody>' + "".join(rows) + "</tbody></table>"

    def install(self, heading):
        """A section of docs/INSTALL.txt, the text that ships in the package."""
        text = read("docs/INSTALL.txt").replace("@VERSION@", VERSION).replace("@FILE@", VERSION.replace(".", "_"))
        parts = re.split(r"\n\n\n", text)
        for p in parts:
            head, _, body = p.strip().partition("\n\n")
            if head == heading:
                return self.blocks([(0, re.sub(r"(\S) {3,}", r"\1: ", line)) for line in body.replace("see UPDATING below", "see Updating, below").splitlines()], plain=True)
        raise Wrong(f"docs/INSTALL.txt has no section {heading}")

    def notices(self):
        """THIRD_PARTY_NOTICES.md's tables, without the paths."""
        rows = []
        for line in read("THIRD_PARTY_NOTICES.md").splitlines():
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if line.startswith("|") and len(cells) == 5 and cells[0] != "Where" and not cells[0].startswith("---"):
                plain = [re.sub(r"\s*\((?:in|not in|a separate|generated)[^)]*\)|`", "", c) for c in cells]
                rows.append((esc(plain[1]), esc(plain[2]), esc(plain[3])))
        if len(rows) < 10:
            raise Wrong("THIRD_PARTY_NOTICES.md: its tables are not the ones this reads")
        return self.table(("What", "Whose", "Licence"), rows)

    def panel(self):
        """The front panel, drawn from web/www/panel.js, with what each key does written on it."""
        js = read("web/www/panel.js")
        x0, y0, w, h = 172, 100, 1588, 902
        nums = lambda name: [int(n) for n in re.search(rf"const {name} = \[([\d, ]+)\]", js).group(1).split(",")]
        out = [f'<rect x="{x0}" y="{y0}" width="{w}" height="{h}" rx="18" class="pl"/>', '<rect x="640" y="289" width="649" height="367" rx="8" class="bz"/>',
               f'<image href="{SHOTS}/play_demo.png" x="646" y="295" width="637" height="355"/>']
        self.shot_used.append("play_demo")
        for y in (213, 731):
            out += [f'<circle cx="{x}" cy="{y}" r="33" class="en"/><path d="M{x} {y - 12}V{y - 29}" class="gl"/>' for x in nums("ENC_X")]
        for i, x in enumerate(nums("LAYER_X"), 1):
            out.append(f'<rect x="{x - 46}" y="846" width="92" height="92" rx="12" class="ky ln"/><text x="{x}" y="904" class="lt">{i}</text>')
        for k, x, y in self.places:
            key = self.by_id[k]
            cap = (f'<text x="{x}" y="{y + 8}" class="lt">{key["panel"]}</text>' if len(key["panel"]) == 1
                   else f'<use href="#g-{key["panel"]}" x="{x - 26}" y="{y - 36}" width="52" height="52" class="gl"/>')
            out.append(f'<rect x="{x - 47}" y="{y - 46}" width="94" height="92" rx="12" class="ky{"" if key["built"] else " no"}"/>{cap}<text x="{x}" y="{y + 36}" class="nm">{key["name"]}</text>')
        return (f'<figure class="fig panel"><svg viewBox="{x0 - 6} {y0 - 6} {w + 12} {h + 12}" role="img" aria-label="The front panel, with the name of every key">{"".join(out)}</svg>'
                "<figcaption>The front panel. The large mark is what is printed on the key; the small word is what Folly calls it.</figcaption></figure>")

    # ---- the cheat sheet
    def sheet(self):
        """Every key with its two jobs: the panel, and on a phone the same as a table."""
        with_shift = {g["key"] for g in self.facts["gestures"] if g["how"] == "SHIFT +" and g["where"] == "anywhere" and g["key"] >= 0}
        jobs = [(k, self.words.get(k["name"], "sheet"), self.words.get(k["name"], "sheet SHIFT") if k["key"] in with_shift else "") for k in self.facts["keys"]]
        # the two blocks of keys stand further apart than on the device, so that three lines of words fit under a cap
        near = lambda at, v: min(range(len(at)), key=lambda i: abs(at[i] - v))
        cols, rows = (310, 413, 516, 1420, 1521, 1623), (210, 369, 470, 571, 732, 890)
        place = {k: ((112, 262, 412, 1388, 1538, 1688)[near(cols, x)], (70, 226, 372, 518, 678, 834)[near(rows, y)]) for k, x, y in self.places}
        out = ['<rect x="500" y="150" width="800" height="452" rx="10"/>', f'<image href="{SHOTS}/play_demo.png" x="508" y="158" width="784" height="436"/>']
        self.shot_used.append("play_demo")
        for y in (80, 672):
            out += [f'<circle cx="{x}" cy="{y}" r="34" class="en"/><path d="M{x} {y - 12}V{y - 30}" class="gl"/>' for x in (598, 799, 1001, 1202)]
        for i in range(10):
            out.append(f'<rect x="{487 + i * 83.5}" y="790" width="74" height="74" rx="10" class="ky ln"/><text x="{524 + i * 83.5}" y="839" class="lt">{i + 1}</text>')
        out.append('<text x="900" y="900">the ten lanes: tap to hear one and pick it (on MIX, only pick), with SHIFT to pick in silence</text>')
        for k, tap, shift in jobs:
            x, y = place[k["key"]]
            cap = f'<text x="{x}" y="{y + 14}" class="lt">{k["panel"]}</text>' if len(k["panel"]) == 1 else f'<use href="#g-{k["panel"]}" x="{x - 24}" y="{y - 24}" width="48" height="48" class="gl"/>'
            out.append(f'<rect x="{x - 36}" y="{y - 36}" width="72" height="72" rx="10" class="ky"/>{cap}')
            lines = ([] if k["name"] in NAMELESS else [("nm", esc(k["name"]))]) + [("", esc(tap))] + ([("sh", esc(shift))] if shift else [])
            for i, (css, words) in enumerate(lines):
                dots = f'<use href="#g-grid" x="{x - 7.6 * len(shift) / 2 - 15}" y="{y + 41 + i * 17}" width="15" height="15" class="sh"/>' if css == "sh" else ""
                out.append(f'<text x="{x + (6 if dots else 0)}" y="{y + 53 + i * 17}"{f" class={css}" if css else ""}>{words}</text>{dots}')
        key = "Red is the key's name, and under it what a tap does. Blue, with the nine dots, is what the key does while you hold SHIFT."
        table = self.table(("Key", "Tap", "With SHIFT"), [(self.key(k["name"]), esc(tap), esc(shift)) for k, tap, shift in jobs])
        return (f'<figure class="fig panel sheet"><svg viewBox="20 10 1760 910" role="img" aria-label="The front panel, with what every key does">{"".join(out)}</svg>'
                f'<figcaption>{key}</figcaption></figure><div class="sheet-keys">{table}</div>')

    def sheet_page(self):
        """The cheat sheet to print: the panel, and on its back the chapter's lists. tools/make_manual.sh makes the PDFs of it."""
        self.file = "web/manual/manual.md"
        lines = self.chapter_lines["sheet"]
        start = next(i for i, (_, line) in enumerate(lines) if line.startswith("### "))
        how = next(line for _, line in lines if line.startswith("A comma"))
        groups = re.split(r"(?=<h3>)", self.blocks(lines[start:]))[1:]
        half = [groups[i:i + 2] for i in range(0, len(groups), 2)]
        rules = [("Tap", "a page key to open its page, for the lane you picked. Tap it again to go back."),
                 ("Hold", "STEPS, NOTES, WORLD, MIX, EXCITE, BODY or COLOUR to use its knobs. Let go to be back where you were."),
                 ("SHIFT first", "and the key works on all ten lanes, or the whole song."),
                 ("Eight knobs", "have their names on the screen: four along the top, four along the bottom.")]
        side = "".join(f"<p><b>{a}</b> {b}</p>" for a, b in rules)
        body = (f'{self.symbols()}<main class="doc"><section class="side1"><h1>Folly on one sheet</h1>{self.sheet()}<div class="rules">{side}</div></section>'
                f'<section class="side2"><header><h1>How to</h1><p>{self.inline(how)}</p></header><div class="cols">{"".join("<div>" + "".join(h) + "</div>" for h in half)}</div>'
                f'<footer><span>Folly {esc(VERSION)}, for the Drumboy Pro</span><span>The manual: fouronthefjord.org/folly</span></footer></section></main>')
        return ('<!doctype html>\n<html lang="en" class="cheat">\n<head>\n<!-- Made by web/tools/make_manual_page.py from web/manual: edit that, not this. -->\n<meta charset="utf-8">\n<title>Folly cheat sheet</title>\n'
                f'<link rel="stylesheet" href="site.css">\n<link rel="stylesheet" href="manual.css">\n<link rel="stylesheet" href="cheat-sheet.css">\n</head>\n<body>\n{body}\n</body>\n</html>\n')

    # ---- the text
    TOKEN = re.compile(r"\{\{(\w+)(?::([^{}]+(?:\{\{[^{}]+\}\}[^{}]*)*))?\}\}")

    def expand(self, m):
        kind, arg = m.group(1), m.group(2)
        if arg and "{{" in arg:
            arg = self.inline(arg)
        make = {"key": self.key, "knob": self.knob, "n": lambda a: str(self.number(a)), "word": lambda a: NUMBERS[self.number(a)] if self.number(a) < len(NUMBERS) else str(self.number(a)),
                "list": self.choices, "toast": self.toast, "ref": self.ref, "shot": self.shot, "knobs": self.knobs, "screen": self.screen, "engine": self.engine, "models": self.models,
                "cards": self.cards, "mdtable": self.mdtable, "install": self.install, "include": lambda a: self.blocks(self.source(a)[1])}
        whole = {"panel": self.panel, "sheet": self.sheet, "keys": self.key_table, "worlds": self.world_table, "points": self.points, "messages": self.messages, "notices": self.notices, "names": self.names,
                 "engines": lambda: self.named("engines", self.facts["engines"] + ["SAMPLER"])}
        if arg is None and kind in whole:
            return whole[kind]()
        if arg is None or kind not in make:
            raise Wrong(f"no token {m.group(0)}")
        return make[kind](arg)

    def inline(self, text):
        text = re.sub(r"`([^`]+)`", lambda m: f'<b class="scr">{esc(m.group(1))}</b>', text)
        text = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", text)
        text = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", r'<a href="\2">\1</a>', text)
        return self.TOKEN.sub(self.expand, text)

    def blocks(self, lines, plain=False):
        """Paragraphs, lists (- and 1.), ### and #### headings, > tips and ! warnings; blank lines part them. plain: no markup (INSTALL.txt)."""
        out, run, only = [], [], None
        text = (lambda t: re.sub(r"(https?://\S+)", r'<a href="\1">\1</a>', esc(t))) if plain else self.inline

        def flush():
            if not run:
                return
            first = run[0]
            if first.startswith("- "):
                out.append("<ul>" + "".join(f"<li>{text(r[2:])}</li>" for r in run) + "</ul>")
            elif re.match(r"\d+\. ", first):
                out.append('<ol class="go">' + "".join(f"<li>{text(r.split('. ', 1)[1])}</li>" for r in run) + "</ol>")
            elif first[0] in ">!" and not plain:
                head, _, body = " ".join(r.lstrip(">! ") for r in run).partition(": ")
                out.append(f'<div class="{"tip" if first[0] == ">" else "warn"}"><b class="h">{text(head)}</b><p>{text(body)}</p></div>')
            else:
                body = text(" ".join(run))
                out.append(body if re.match(r"<(figure|div|h3|table|p|ul|ol)\b", body) else f"<p>{body}</p>")
            run.clear()

        for n, line in lines:
            try:
                fence = re.fullmatch(r":::(web|paper)?", line.strip())
                if fence:
                    flush()
                    if bool(fence.group(1)) == bool(only):
                        raise Wrong("`:::web` and `:::paper` open a part, `:::` closes it, and they don't nest")
                    only = fence.group(1)
                    out.append(f'<div class="only-{only}">' if only else "</div>")
                    continue
                item = re.match(r"- |\d+\. ", line)
                heading = re.match(r"(#{3,4}) (.+)", line)
                if not line.strip() or heading or (run and bool(item) != bool(re.match(r"- |\d+\. ", run[0]))):
                    flush()
                if heading:
                    out.append(f"<h{len(heading.group(1))}>{text(heading.group(2))}</h{len(heading.group(1))}>")
                elif line.strip():
                    if run and not item and not re.match(r"- |\d+\. ", run[0]) or item or not run:
                        run.append(line.strip())
                    self.at = n
            except Wrong as e:
                raise Wrong(f"{self.file}:{n}: {e}") from None
        try:
            flush()
            if only:
                raise Wrong(f"`:::{only}` is never closed")
        except Wrong as e:
            raise Wrong(f"{self.file}:{getattr(self, 'at', '?')}: {e}") from None
        return "\n".join(out)

    def source(self, name):
        """A file of web/manual, split."""
        self.file = f"web/manual/{name}"
        return split_head(read(self.file))

    def symbols(self):
        used = sorted({k["panel"] for k in self.facts["keys"] if len(k["panel"]) > 1})
        return '<svg class="defs" aria-hidden="true">' + "".join(f'<symbol id="g-{g}" viewBox="0 0 100 100">{self.glyphs[g]}</symbol>' for g in used) + "</svg>"

    def shell(self, title, about, css, body, skip):
        return f"""<!doctype html>
<html lang="en">
<head>
<!-- Made by web/tools/make_manual_page.py from web/manual: edit that, not this. -->
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<link rel="icon" type="image/png" href="img/icon.png">
<title>{title}</title>
<meta name="description" content="{about}">
<link rel="stylesheet" href="site.css">
<link rel="stylesheet" href="manual.css">
{css}</head>
<body class="site">
<a class="skip" href="#{skip}">Skip to the text</a>
<header id="bar" class="menubar"></header>
{body}
<script src="site.js"></script>
<script src="contents.js"></script>
</body>
</html>
"""

    @staticmethod
    def named_ids(ident, page):
        """Gives each heading and each explained knob of a chapter an id made of its words, for the contents and for a link to it."""
        seen = {}

        def one(m):
            word = re.sub(r"[^a-z0-9]+", "-", html.unescape(re.sub(r"<[^>]+>", "", m[2])).lower()).strip("-")
            seen[word] = seen.get(word, 0) + 1
            return f'{m[1][:-1]} id="{ident}-{word or "key"}{"-" + str(seen[word]) if seen[word] > 1 else ""}">{m[3]}'
        return re.sub(r"(<h3>)(?=(.*?)</h3>)()", one, re.sub(r"(<li>)(?=<b>(.*?)</b><span>)()", one, page))

    def manual(self):
        self.meta, lines = self.source("manual.md")
        parts, self.chapters = [], []   # [(title, line, [(id, title, lines)])]
        for n, line in lines:
            if line.startswith("# "):
                parts.append((line[2:], []))
            elif line.startswith("## "):
                ident, _, title = line[3:].partition(" | ")
                if not title or not parts or ident in dict(self.chapters):
                    raise Wrong(f"{self.file}:{n}: a chapter is `## id | Title`, its id new, under a `# Part`")
                parts[-1][1].append((ident, title, []))
                self.chapters.append((ident, title))
            elif parts and parts[-1][1]:
                parts[-1][1][-1][2].append((n, line))
            elif line.strip():
                raise Wrong(f"{self.file}:{n}: text before the first chapter")
        self.chapter_lines = {ident: text for _, chapters in parts for ident, _, text in chapters}
        no, toc, body = 0, [], []
        for p, (part, chapters) in enumerate(parts):
            toc.append(f"<h4>{esc(part)}</h4><ol class=\"toc\">")
            body.append(f'<section class="part" style="page:p{p}"><h2>{esc(part)}</h2></section>')
            for ident, title, text in chapters:
                no += 1
                self.file = "web/manual/manual.md"
                toc.append(f'<li><a href="#{ident}"><span class="n">{no}</span><b>{esc(title)}</b><i></i><span class="pn" data-page-of="{ident}"></span></a></li>')
                body.append(f'<section class="ch" id="{ident}" style="page:p{p}"><div class="ch-head"><span class="ch-no">{no}</span><h2{" class=long" if len(title) > 24 else ""}>{esc(title)}</h2></div>\n'
                            f'{self.named_ids(ident, self.blocks(text))}\n</section>')
            toc.append("</ol>")
        for page in [k["name"] for k in self.facts["keys"] if k["page"] and k["built"]]:
            if page not in self.page_named and page != "REC":
                self.words.missing.append(f"a chapter with {{{{knobs:{page}}}}}")
        note = f'<div class="warn"><b class="h">Draft</b><p>{self.inline(self.meta["draft"])}</p></div>\n' if "draft" in self.meta else ""
        margin = "font:400 12pt Mansalva,cursive"   # (Chrome has no running strings: each part is a named page with its name in the margin)
        css = "<style>\n" + f'@page{{@bottom-left{{content:"Folly {esc(VERSION)}"}}}}\n' + "".join(
            f'@page p{i}{{@top-right{{content:"{esc(part)}";{margin};color:#4a5a6a;vertical-align:bottom;padding-bottom:2.5mm}}}}\n' for i, (part, _) in enumerate(parts)) + "</style>\n"
        main = f"""{self.symbols()}
<main class="wrap doc">
<section class="cover" aria-label="Cover">
  <p class="name">Folly</p>
  <h1>Manual</h1>
  <p class="sub">Version {esc(VERSION)}, for the Drumboy Pro</p>
  <img src="img/folly.png" width="960" height="540" alt="The screen as Folly starts: its name in stone letters by a moonlit pond, under an arch of lit stones, one for each World">
</section>
{note}<section class="pdf-get"><p class="btns"><a class="btn go" id="pdf" href="downloads/folly-manual.pdf" download>Download the PDF</a> <a class="btn" href="downloads/folly-cheat-sheet.pdf" download>Cheat sheet</a></p></section>
<section id="contents" class="front">
<div class="ch-head"><h2>Contents</h2></div>
{"".join(toc)}
</section>
{chr(10).join(body)}
</main>"""
        return self.shell("Folly manual: every page, key and knob", "The manual for Folly, free firmware for the Drumboy Pro: getting started, making a song, sounds, samples, effects, MIDI, and every key and knob.", css, main, "contents")

    def credits(self):
        _, lines = self.source("credits.md")
        main = f'<main class="wrap doc" id="credits">\n<div class="ch-head"><h1>Credits</h1></div>\n{self.blocks(lines)}\n</main>'
        return self.shell("Folly credits and licences", "Whose work Folly, the free firmware for the Drumboy Pro, is built on, and under what licences.", "", main, "credits")

    # ---- the pictures
    def stale(self):
        now = {f[:-5]: read(f"tests/app/golden/{f}").strip() for f in os.listdir(f"{ROOT}/tests/app/golden") if f.endswith(".hash")}
        states = sorted(set(self.shot_used))
        gone = [s for s in states if s not in now]
        if gone:
            raise Wrong(f"no screen state {', '.join(gone)} (tests/app/ScreenStates.h)")
        return states, now, [s for s in states if self.shots.get(s) != now[s] or not os.path.exists(f"{WWW}/{SHOTS}/{s}.png")]


def draw_shots(m):
    from PIL import Image
    states, now, stale = m.stale()
    os.makedirs(f"{WWW}/{SHOTS}", exist_ok=True)
    if stale:
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run([f"{ROOT}/tests/build/render_shots", tmp, *stale], check=True, stdout=subprocess.DEVNULL)
            for s in stale:
                Image.open(f"{tmp}/{s}.ppm").convert("P", palette=Image.ADAPTIVE, colors=256, dither=Image.Dither.NONE).save(f"{WWW}/{SHOTS}/{s}.png", optimize=True)
    for f in os.listdir(f"{WWW}/{SHOTS}"):
        if f[:-4] not in states:
            os.remove(f"{WWW}/{SHOTS}/{f}")
    m.shots = {s: now[s] for s in states}
    with open(f"{SRC}/shots.json", "w", encoding="utf-8") as f:
        f.write(json.dumps(m.shots, indent=0) + "\n")
    print(f"{len(states)} pictures, {len(stale)} drawn")


def not_on_screen(text, said=set()):
    """The `WORDS` in capitals that no string of the firmware or its content has: the screen says something else now."""
    if not said:
        for path in subprocess.run(["git", "ls-files", "firmware/src", "content"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.splitlines():
            if path.endswith((".h", ".cpp", ".def", ".inc", ".json", ".TXT")):
                said.update(w for quoted in re.findall(r'"((?:[^"\\\n]|\\.)*)"', read(path)) for w in re.findall(r"[A-Z]+", quoted.upper()))
    return [w for w in dict.fromkeys(w for span in re.findall(r"`([^`]+)`", text) for w in re.findall(r"(?<![\w.])[A-Z]{3,}(?![\w.])", span)) if w not in said]


def self_test():
    m = Manual()
    m.meta, m.chapters, m.file = {}, [("here", "Here")], "self-test"
    bad = ["{{key:NOPE}}", "{{knob:HOME/NOPE}}", "{{n:nope}}", "{{list:nope}}", "{{toast:Nope}}", "{{ref:nowhere}}", "{{knobs:NOPE}}", "{{engine:NOPE}}", "{{install:NOPE}}", "{{nope}}", "{{screen:NOPE}}"]
    caught = 0
    for t in bad:
        try:
            m.blocks([(1, t)])
        except Wrong as e:
            caught += str(e).startswith("self-test:1: ")
    good = m.blocks([(1, "{{key:PROJECTS}} and {{knob:HOME/TEMPO}} in {{ref:here}}")])
    ok = caught == len(bad) and all(w in good for w in ("top <b>PROJECTS", ">TEMPO<", 'href="#here"')) and Words("[a]\nX: y").unused() == ["[a] X"]
    ok = ok and not_on_screen("`TEMPO` `ZZGONE 4` `INSTALL.txt`") == ["ZZGONE"]
    ok = ok and split_head("draft: x\n---\n# A\n") == ({"draft": "x"}, [(3, "# A")]) and split_head("---\n# A\n") == ({}, [(2, "# A")]) and split_head("# A\n---\n") == ({}, [(1, "# A"), (2, "---")])
    ok = ok and word_count("<title>A</title><svg><text>B</text></svg><p>One <b>two</b>") == 2
    print(f"make_manual_page self-test: {caught} of {len(bad)} wrong names reported" + ("" if ok else ": FAILED"))
    return 0 if ok else 1


def word_count(page):
    """The words somebody reads on a page: no markup, nothing inside a drawing."""
    return len(re.sub(r"<(svg|style|script|title)\b.*?</\1>|<!--.*?-->|<[^>]+>", " ", page, flags=re.S).split())


def main(args):
    if "--self-test" in args:
        return self_test()
    m = Manual()
    pages = {"manual.html": m.manual(), "credits.html": m.credits(), "cheat-sheet.html": m.sheet_page()}
    if m.words.unused():
        raise Wrong("words.txt describes what no page shows now: " + "; ".join(m.words.unused()))
    if gone := [f"{name}: {w}" for name in ("manual.md", "words.txt") for w in not_on_screen(read(f"web/manual/{name}"))]:
        raise Wrong("the screen never says " + "; ".join(gone))
    if "--shots" in args:
        draw_shots(m)
    _, _, stale = m.stale()
    if (n := word_count(pages["manual.html"])) > MOST_WORDS:
        raise Wrong(f"the manual has {n} words, over the {MOST_WORDS} of MOST_WORDS: say it shorter, or raise that and say why in the pull request")
    if m.words.missing:   # (whoever adds a knob or a message knows best what it is for, and knows it now)
        raise Wrong("web/manual/words.txt has no line for: " + "; ".join(dict.fromkeys(m.words.missing)))
    later = [f"the picture of {s} is not the screen as it is now (--shots)" for s in stale]
    # (a stale picture can wait; a missing one breaks the page, and only main's browser test would see it)
    missing = [s for s in dict.fromkeys(m.shot_used) if not os.path.exists(f"{WWW}/{SHOTS}/{s}.png")]
    if missing:
        raise Wrong(f"no picture of {', '.join(missing)}: ninja -C tests/build render_shots, then web/tools/make_manual_page.py --shots")
    fails = 0
    if "--check" not in args:
        for name, text in pages.items():
            with open(f"{WWW}/{name}", "w", encoding="utf-8") as f:
                f.write(text)
    if "--release" in args:
        later += ["manual.md still says it is a draft"] if "draft" in m.meta else []
        fails |= bool(later)
    for w in later:
        print(f"{'FAILED' if '--release' in args else 'before a release'}: {w}")
    print(f"manual: {len(m.chapters)} chapters, {len(m.words.lines)} described controls and messages, {len(set(m.shot_used))} pictures, {n} words" + ("" if fails else ", ok"))
    return fails


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Wrong as e:
        sys.exit(f"FAILED: {e}")
