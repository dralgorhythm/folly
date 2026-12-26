#!/usr/bin/env python3
"""Factory sample packs (issue C12 #340; design 16.5, 16.7, 16.8 E8 E10, T44 T45): one-shots from a licence-clean upstream, cut to the
card's rules, with a provenance line per file. tools/bake_pack.py check runs the check below on every pack that has src/samples.json.

    sample_pack.py build PACKDIR     fetch each upstream file (pinned commit, sha256 checked; cached in ~/.cache/folly-packs), cut it,
                                     and rewrite PACKDIR/Sample/, PACKDIR/CREDITS.TXT. The one step that needs the network.
    sample_pack.py check [PACKDIR]   no network: what is on disk is what samples.json lists and keeps the rules; exit 1 on a finding
    sample_pack.py levels [check]    each file's level, measured (tools/phrase_level.py, so tests/build/card_kit) and written to its TAGS.TXT;
                                     check: exit 1 when one is over a dB off
    sample_pack.py --self-test       planted faults are each reported

Folder convention (C01's, plus samples): content/packs/NAME/ holds src/samples.json, CREDITS.TXT and Sample/<FOLDER>/*.wav; the card gets
/FOLLY/SAMPLES/<FOLDER>/ (the sampler's folders: tools/make_sd_content.py copies them) and /FOLLY/PACKS/NAME/CREDITS.TXT. FOLDER is the pack's
prefix and a role, at most 11 characters (the board's category name: "ATTIC SNARE"). Each folder has a TAGS.TXT, one line a file,
tab-separated: file name, role, root note (MIDI, or -), loudness (RMS dBFS), tempo (-), seconds: the columns of tools/sample_prep.py's,
then level: the dB every hit of the file takes (app/SampleLib.h SampleItem::level) so that the files of a role play equally loud (LEVELS), and
WHOLE for a file that is a whole chord by itself ("whole": true in the data): a chord step plays its root alone (app/ChordSound.h). It is
per folder so packs and your own samples never write the same file (the device reads them in C11 #339).

src/samples.json: "upstream" {name, repo, commit, licence, author, url}: where every file comes from; "prefix"; "caps" {ROLE: seconds}
(a sample is cut there with a 20 ms fade); "samples" [{role, name, src, sha256}] (src: the path in the upstream repo; licence and author
may be given per sample). The cut: fold to mono, 48 kHz, trim silence (sample_prep.py's trim), start a struck sound at its hit (to_attack), cap, normalise the peak to -1 dBFS, 16-bit.
A sample that plays a note also gives "note" (its root, MIDI) and "cents" (what brings the recording onto that note; VCSL's names count octaves
two ways, so both are measured), and may give "start", the seconds into the recording where it has begun to speak. It is brought to full scale
before the trim, tuned, and faded over the last third of a second.

A pack may also make its samples (M26: SHED's breaks, foley and voices): "upstreams" {key: as "upstream", or with "archive" {url, sha256} in
place of repo and commit: a tar whose members are the files}, "sources" {alias: {up, src, sha256}}, and samples [{folder, role, name, make}]
with "from" [aliases] (a break names its own in its lanes). "folder" is one of FOLDERS, in the folder's name where a one-shot's role
is (a folder of mixed roles, DRUMS or TONES or HANDS, keeps a pack to few of the card's places for folders); "role" is what the device tags it with, "-" for none. "make" is tools/sample_make.py's recipe. A voice's root is the note it was made on.

`check` needs only the standard library (CI has no numpy); `build` needs numpy (and what sample_make.py says). The rules: licence one of
CC0-1.0, CC-BY-3.0 or CC-BY-4.0 (NC, ND, private or stock refused: E10); every file listed, every listed file there, 48 kHz
mono 16-bit; a Floor or Motion one-shot, and foley, at most 1.5 s (E8), a loop at most LOOP_LIMIT; the pack at most MAX_MB; names at most 23 printable characters, unique per
folder; CREDITS.TXT and each TAGS.TXT exactly what the data makes."""
import hashlib, json, math, os, re, struct, sys, tarfile, tempfile, urllib.parse, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

LATE_S, STRUCK_S = 0.005, 0.010   # = tools/sample_prep.py's, as the next line's
RATE, NAME_LEN, SHORT_LIMIT = 48000, 23, 1.5   # = tools/sample_prep.py's (imported only to build: CI's check runs without numpy)
PACKS = os.path.join(REPO, "content", "packs")
CACHE = os.path.join(os.path.expanduser("~"), ".cache", "folly-packs")
ALLOWED = {"CC0-1.0": "https://creativecommons.org/publicdomain/zero/1.0/", "CC-BY-3.0": "https://creativecommons.org/licenses/by/3.0/",
           "CC-BY-4.0": "https://creativecommons.org/licenses/by/4.0/"}   # ... and its text, which CC BY wants named beside the credit
NOTICES = ("web/www/LICENSES.txt", "THIRD_PARTY_NOTICES.md")   # what a release says of each pack
SHORT = {"KICK", "SNARE", "HAT", "RIDE", "PERC", "TOM"}   # Floor and Motion: the 1.5 s rule (design 16.5)
ROLES = SHORT | {"BASS", "CHORD", "LEAD", "PAD"}
FOLDERS = {"BREAK", "FOLEY", "VOX", "DRUMS", "HANDS", "TONES"}   # a made sample's folder, beside the role folders
LOOPS = ("break", "take")   # kinds that wrap: their length is exact, their first sound where it was played
LOOP_LIMIT = 8.0        # s: a loop, or a held tone, is the cache's budget (design 16.5)
MAX_MB = 6.0            # T45: the first factory pack, under 6 MB on the card
FOLDER_LEN = 11         # the board's category name (app/SampleLib.h)
FADE_S, NOTE_FADE_S = 0.02, 0.35   # s: a one-shot's end at its cap, and a note's, which rings on past it
# LUFS of a role's phrase (tools/phrase_level.py) at COLOUR LEVEL and trim 0: about what the packs' files of that role had by themselves, so the
# offsets go both ways. A sampler lane's start trim (app/Panel.cpp samplerStartTrim) is the way from here to content/engines/presets.json's targets.
LEVELS = {"KICK": -31.0, "SNARE": -36.0, "HAT": -33.0, "RIDE": -33.0, "PERC": -34.0, "TOM": -34.0, "BASS": -25.0, "CHORD": -25.0, "LEAD": -25.0,
          "PAD": -25.0, "BREAK": -29.0, "VOX": -25.0,
          "TONES": -34.0}   # a tone with no role is a bed: it lies under the song
LEVEL_MAX, LEVEL_TOL = 24.0, 1.0   # dB: the device's range (app/SampleLib.cpp), and how far `levels check` lets a file be off


def folder_of(data, s):
    return "%s %s" % (data["prefix"], s.get("folder") or s["role"])


def cap_of(data, s):
    return (data.get("caps") or {}).get(s.get("folder") or s["role"])


def licence_of(data, s):
    return s.get("licence", (data.get("upstream") or {}).get("licence"))


def aliases(s):
    """The sources a made sample plays: its "from", its break lanes', its take's hits' or its hit layers'."""
    if s["make"].get("kind") == "hit":
        return sorted({l["from"] for l in s["make"]["layers"]})
    if s["make"].get("kind") == "take":
        return sorted({hit[0] for bus in s["make"]["buses"] for hit in bus["hits"]})
    if s["make"].get("kind") == "break":
        return sorted({a for lane in s["make"]["lanes"] for pool in lane["from"].values() for a in pool})
    return s.get("from", [])


def root_of(s):
    if "note" in s:
        return str(s["note"])
    return str(s["make"]["note"]) if "note" in s.get("make", {}) and s["role"] != "-" else None


def bpm_of(s):
    return "%g" % s["make"]["bpm"] if s.get("make", {}).get("kind") in LOOPS else "-"


def wav_bytes(pcm):
    return (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16)
            + b"data" + struct.pack("<I", len(pcm)) + pcm)


def cut(raw_path, cap):
    import sample_prep as sp
    x, rate = sp.read_wav(raw_path)
    return pcm_of(sp.to_attack(sp.trim(sp.resample(x, rate))), cap)


def cut_note(raw_path, cap, s):
    """A pitched sample's PCM: tuned onto its note, from where it speaks."""
    import sample_prep as sp
    x, rate = sp.read_wav(raw_path)
    x = x[int(s.get("start", 0) * rate):]
    y = sp.resample(x / max(1e-9, float(sp.np.max(sp.np.abs(x)))), rate * 2 ** (s["cents"] / 1200))
    if s.get("start"):
        n = sp.RATE // 200
        y[:n] *= sp.np.linspace(0.0, 1.0, n)
    return pcm_of(sp.to_attack(sp.trim(y)), cap, fade=NOTE_FADE_S)


def read_source(path, name):
    """A source recording. FLAC goes through ffmpeg first (build only)."""
    import sample_prep as sp
    if not name.lower().endswith(".flac"):
        return sp.read_wav(path)
    import subprocess
    with tempfile.TemporaryDirectory() as t:
        wav = os.path.join(t, "x.wav")
        subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-c:a", "pcm_s24le", wav], check=True)
        return sp.read_wav(wav)


def made(data, s):
    """A made sample's PCM (tools/sample_make.py), from its sources. A loop keeps its exact length: no trim, no fade."""
    import sample_make as sm
    import sample_prep as sp
    src = {}
    for a in aliases(s):
        x, rate = read_source(fetch(data["upstreams"][data["sources"][a]["up"]], data["sources"][a]), data["sources"][a]["src"])
        src[a] = sp.resample(x, rate)
        if s["make"]["kind"] == "break":
            src[a] = sp.trim(src[a])
    x = sm.make(s["name"], s["make"], src)
    x = x / max(1e-9, float(sp.np.max(sp.np.abs(x))))   # (a quiet recording: the trim's floor is under full scale)
    return pcm_of(x if s["make"]["kind"] in LOOPS else sp.to_attack(sp.trim(x)), cap_of(data, s), fade=0 if s["make"]["kind"] in LOOPS else FADE_S)


def pcm_of(x, cap, fade=FADE_S):
    import sample_prep as sp
    np = sp.np
    n = min(len(x), int(cap * sp.RATE))
    x = x[:n].copy()
    f = min(n, int(fade * sp.RATE))
    if f:
        x[n - f:] *= np.linspace(1.0, 0.0, f)
    peak = float(np.max(np.abs(x))) if n else 0.0
    if peak < 10 ** (sp.SILENCE_DB / 20):
        raise ValueError("silent")
    x = x * (10 ** (sp.PEAK_DB / 20) / peak)
    return np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2").tobytes()


def tags_line(name, role, pcm, note=None, bpm="-", whole=False):
    """TAGS.TXT's line for a file (build: root note for a TOM, loudness)."""
    import sample_prep as sp
    x = sp.np.frombuffer(pcm, "<i2").astype(sp.np.float64) / 32768.0
    root = note or (sp.root_note(x) if role == "TOM" else None)
    rms = sp.db(float(sp.np.sqrt(sp.np.mean(x * x))))
    return "%s.wav\t%s\t%s\t%.1f\t%s\t%.3f\t0.0%s" % (name, role, root if root is not None else "-", rms, bpm, len(x) / RATE, "\tWHOLE" if whole else "")


def credits(data):
    said_of = lambda licence: "%s (%s)" % (licence, ALLOWED[licence])
    lines = ["%s: factory sample pack for the Folly firmware (tools/sample_pack.py)" % data["name"], ""]
    if "upstreams" in data:
        lines += ["Made for Folly from recordings in these collections (tools/sample_make.py; the recipes are in the repository, src/samples.json):"]
        for key, u in data["upstreams"].items():
            at = "commit %s" % u["commit"] if u.get("commit") else "sha256 %s" % u["archive"]["sha256"]
            lines.append("  %s: %s (%s), by %s, %s, licence %s%s" % (key, u["name"], u["url"], u["author"], at, said_of(u["licence"]), ". " + u["note"] if u.get("note") else ""))
        lines += ["Changes: cut, played as patterns, pitched, stretched, filtered, coloured and normalised (mono, 48 kHz).", "", "file <- the recordings it is made from"]
        for s in data["samples"]:
            src = [data["sources"][a] for a in aliases(s)]
            said = ["%s: %s%s" % (x["up"], urllib.parse.unquote(x["src"]), " [%s]" % x["credit"] if x.get("credit") else "") for x in src]
            lines.append("%s/%s.wav <- %s" % (folder_of(data, s), s["name"], "; ".join(said)))
        return "\n".join(lines) + "\n"
    u = data["upstream"]
    lines += ["Every sound here comes from %s (%s), by %s, at commit %s, licence %s." % (u["name"], u["url"], u["author"], u["commit"], said_of(u["licence"])),
              "Cut to one-shots (mono, 48 kHz, trimmed, capped, peak-normalised%s); nothing else was added." % (", tuned to the nearest semitone" if any("note" in s for s in data["samples"]) else ""), "",
              "file <- upstream path [licence, author where it differs]"]
    for s in data["samples"]:
        extra = []
        if licence_of(data, s) != u["licence"]:
            extra.append(said_of(licence_of(data, s)))
        if s.get("author"):
            extra.append(s["author"])
        lines.append("%s/%s.wav <- %s%s" % (folder_of(data, s), s["name"], s["src"], (" [%s]" % ", ".join(extra)) if extra else ""))
    return "\n".join(lines) + "\n"


def data_errs(data):
    errs = []
    for u in (data.get("upstreams") or {"": data.get("upstream") or {}}).values():
        for k in ("name", "licence", "author", "url") + (("archive",) if u.get("archive") else ("repo", "commit")):
            if not u.get(k):
                errs.append("upstream has no %s" % k)
        if u.get("licence") not in ALLOWED:
            errs.append("upstream %s: licence %r is not shippable (E10)" % (u.get("name"), u.get("licence")))
        if u.get("archive") and len(u["archive"].get("sha256", "")) != 64:
            errs.append("upstream %s: its archive has no sha256" % u.get("name"))
    for a, x in (data.get("sources") or {}).items():
        if x.get("up") not in data.get("upstreams", {}) or not x.get("src") or len(x.get("sha256", "")) != 64:
            errs.append("source %s: no provenance (up, src and the file's sha256)" % a)
    pre = data.get("prefix", "")
    if not pre or not pre.isalnum() or pre != pre.upper():
        errs.append("prefix is upper case letters and digits")
    names = set()
    for i, s in enumerate(data.get("samples", [])):
        tag = "sample %d %r" % (i + 1, s.get("name"))
        lic = licence_of(data, s)
        if "make" in s:
            if s.get("folder") not in FOLDERS or not aliases(s) or any(a not in data.get("sources", {}) for a in aliases(s)):
                errs.append("%s: a made sample has a folder (%s) and sources the pack lists" % (tag, ", ".join(sorted(FOLDERS)))); continue
        elif lic not in ALLOWED:
            errs.append("%s: licence %r is not shippable (E10: %s only; NC, ND, private and stock are refused)" % (tag, lic, ", ".join(sorted(ALLOWED))))
        if s.get("role") not in ROLES and not ("make" in s and s.get("role") == "-"):
            errs.append("%s: role is one of %s" % (tag, ", ".join(sorted(ROLES)))); continue
        if len(folder_of(data, s)) > FOLDER_LEN:
            errs.append("%s: folder %r is over %d characters" % (tag, folder_of(data, s), FOLDER_LEN))
        n = s.get("name")
        if not isinstance(n, str) or not 1 <= len(n) <= NAME_LEN or not all(32 <= ord(c) < 127 for c in n) or n.strip() != n:
            errs.append("%s: name is 1..%d printable ASCII characters" % (tag, NAME_LEN))
        key = (folder_of(data, s), (n or "").lower())
        if key in names:
            errs.append("%s: the name is taken in its folder" % tag)
        names.add(key)
        if "make" not in s and (not s.get("src") or len(s.get("sha256", "")) != 64):
            errs.append("%s: no provenance (src and the upstream file's sha256)" % tag)
        if "make" not in s and s.get("role") in ROLES - SHORT and not (isinstance(s.get("note"), int) and 24 <= s["note"] <= 96 and abs(s.get("cents", 99)) <= 60):
            errs.append("%s: a sound that plays notes gives its note (MIDI) and the cents that tune it to it" % tag)
        cap, kind = cap_of(data, s), s.get("folder") or s["role"]
        limit = SHORT_LIMIT if kind in SHORT | {"FOLEY", "DRUMS", "HANDS"} else LOOP_LIMIT if kind in ("BREAK", "TONES") else None
        if limit and (cap is None or cap > limit):
            errs.append("%s: %s needs a cap of at most %.1f s (E8)" % (tag, kind, limit))
    return errs


def read_wav16(path):
    """The PCM bytes of a plain 48 kHz mono 16-bit WAVE file, or ValueError."""
    b = open(path, "rb").read()
    if len(b) < 44 or b[:4] != b"RIFF" or b[8:16] != b"WAVEfmt ":
        raise ValueError("not a plain WAVE file")
    _, code, ch, rate, _, _, bits = struct.unpack_from("<IHHIIHH", b, 16)
    if (code, ch, rate, bits) != (1, 1, RATE, 16) or b[36:40] != b"data":
        raise ValueError("not 48 kHz mono 16-bit")
    n = struct.unpack_from("<I", b, 40)[0]
    if 44 + n != len(b) or n % 2:
        raise ValueError("its data chunk does not fill the file")
    return b[44:]


def tags_ok(line, s, pcm):
    """Whether a TAGS.TXT line is this sample's: name, role, tempo, a voice's root, and seconds as the file is (loudness and a tom's root are
    build's, unchecked; its level is `levels check`'s)."""
    f = line.split("\t")
    return f[7:] == ["WHOLE"] * bool(s.get("whole")) and len(f) >= 7 and re.fullmatch(r"-?\d+\.[05]", f[6]) and abs(float(f[6])) <= LEVEL_MAX and f[0] == s["name"] + ".wav" and f[1] == s["role"] and f[2] == (root_of(s) or f[2]) and f[4] == bpm_of(s) and f[5] == "%.3f" % (len(pcm) / 2 / RATE)


def late(pcm):
    """The seconds a struck sound waits before its hit, or 0 (sample_prep.to_attack's rule, without numpy)."""
    import array
    a = array.array("h", pcm)
    if sys.byteorder == "big":
        a.byteswap()
    top = max(max(a, default=0), -min(a, default=0))
    first = next((i for i, v in enumerate(a) if abs(v) > 0.03 * top), 0)
    hit = next((i for i, v in enumerate(a) if abs(v) > 0.3 * top), 0)
    return first / RATE if first > LATE_S * RATE and hit - first <= STRUCK_S * RATE else 0


def notice_errs(name, data):
    """A shipped pack is named in the release's notices, with everybody whose licence asks for a credit."""
    errs = []
    owed = {u["author"].split(",")[0] for u in (data.get("upstreams") or {"": data.get("upstream")}).values() if u and u.get("licence") != "CC0-1.0"}
    for f in NOTICES:
        t = open(os.path.join(REPO, f), encoding="utf-8").read()
        errs += ["%s does not name %s" % (f, who) for who in [name, *sorted(owed)] if who not in t]
    return errs


def check_pack(d, log=print):
    name = os.path.basename(os.path.normpath(d))
    data = json.load(open(os.path.join(d, "src", "samples.json")))
    errs = data_errs(data)
    if data.get("name") != name:
        errs.append("samples.json name %r is not the folder's %r" % (data.get("name"), name))
    total, want = 0, {}
    if not errs:
        for s in data["samples"]:
            want.setdefault(folder_of(data, s), []).append(s)
        sdir = os.path.join(d, "Sample")
        have = set(os.listdir(sdir)) if os.path.isdir(sdir) else set()
        for f in sorted(have - set(want)):
            errs.append("Sample/%s is no folder of the data" % f)
        for folder, ss in sorted(want.items()):
            fdir = os.path.join(sdir, folder)
            files = set(os.listdir(fdir)) if os.path.isdir(fdir) else set()
            listed = {s["name"] + ".wav" for s in ss} | {"TAGS.TXT"}
            for f in sorted(files - listed):
                errs.append("Sample/%s/%s is in no sample of the data" % (folder, f))
            tp = os.path.join(fdir, "TAGS.TXT")
            tags = open(tp).read().splitlines() if os.path.exists(tp) else []
            if len(tags) != len(ss):
                errs.append("Sample/%s/TAGS.TXT has %d lines for %d files (tools/sample_pack.py build)" % (folder, len(tags), len(ss)))
                tags = [""] * len(ss)
            for k, s in enumerate(ss):
                p = os.path.join(fdir, s["name"] + ".wav")
                if not os.path.exists(p):
                    errs.append("Sample/%s/%s.wav is missing (tools/sample_pack.py build)" % (folder, s["name"])); continue
                try:
                    pcm = read_wav16(p)
                except ValueError as e:
                    errs.append("Sample/%s/%s.wav: %s" % (folder, s["name"], e)); continue
                total += os.path.getsize(p)
                if cap_of(data, s) and len(pcm) / 2 > cap_of(data, s) * RATE + 1:
                    errs.append("Sample/%s/%s.wav is %.2f s, over its cap" % (folder, s["name"], len(pcm) / 2 / RATE))
                if s.get("make", {}).get("kind") not in LOOPS and late(pcm):
                    errs.append("Sample/%s/%s.wav waits %.0f ms before its hit (tools/sample_pack.py build)" % (folder, s["name"], 1000 * late(pcm)))
                if tags[k] and not tags_ok(tags[k], s, pcm):
                    errs.append("Sample/%s/TAGS.TXT line %d is not %s.wav's (tools/sample_pack.py build)" % (folder, k + 1, s["name"]))
        cp = os.path.join(d, "CREDITS.TXT")
        if not os.path.exists(cp) or open(cp).read() != credits(data):
            errs.append("CREDITS.TXT is not what samples.json makes (tools/sample_pack.py build)")
        if os.path.dirname(os.path.abspath(d)) == PACKS:
            errs += notice_errs(name, data)
        if total > MAX_MB * 1024 * 1024:
            errs.append("the pack is %.2f MB, over %.1f MB (T45)" % (total / 1048576, MAX_MB))
    for e in errs:
        log("%s: %s" % (name, e))
    if not errs:
        by = ", ".join("%s %d" % (f.split(" ", 1)[1], len(ss)) for f, ss in sorted(want.items()))
        ups = (data.get("upstreams") or {"": data.get("upstream")}).values()
        log("%s: ok, %d samples (%s), %.2f MB, %s" % (name, len(data["samples"]), by, total / 1048576,
                                                      ", ".join("%s from %s" % (u["licence"], u["name"]) for u in ups)))
    return errs


def get(url):
    with urllib.request.urlopen(url, timeout=300) as r:
        return r.read()


def keep(p, b):
    open(p + ".part", "wb").write(b)
    os.replace(p + ".part", p)


def fetch(u, s):
    """The upstream file `s` (src, sha256) of upstream `u`, in the cache."""
    os.makedirs(CACHE, exist_ok=True)
    p = os.path.join(CACHE, s["sha256"])
    if not os.path.exists(p) and u.get("archive"):
        a = os.path.join(CACHE, u["archive"]["sha256"])
        if not os.path.exists(a):
            keep(a, get(u["archive"]["url"]))
        with tarfile.open(a) as t:
            keep(p, t.extractfile(s["src"]).read())
    elif not os.path.exists(p):
        keep(p, get("https://raw.githubusercontent.com/%s/%s/%s" % (u["repo"], u["commit"], urllib.parse.quote(urllib.parse.unquote(s["src"])))))
    if hashlib.sha256(open(p, "rb").read()).hexdigest() != s["sha256"]:
        raise ValueError("%s: the upstream file's sha256 does not match" % s["src"])
    return p


def build(d):
    data = json.load(open(os.path.join(d, "src", "samples.json")))
    errs = data_errs(data)
    if errs:
        for e in errs:
            print(e)
        return 1
    sdir = os.path.join(d, "Sample")
    tmp = tempfile.mkdtemp(dir=d)
    tags = {}
    for s in data["samples"]:
        folder = folder_of(data, s)
        os.makedirs(os.path.join(tmp, folder), exist_ok=True)
        cap = data["caps"].get(s["role"], 120) if "make" not in s else None
        pcm = made(data, s) if "make" in s else cut_note(fetch(data["upstream"], s), cap, s) if "note" in s else cut(fetch(data["upstream"], s), cap)
        open(os.path.join(tmp, folder, s["name"] + ".wav"), "wb").write(wav_bytes(pcm))
        tags.setdefault(folder, []).append(tags_line(s["name"], s["role"], pcm, root_of(s), bpm_of(s), s.get("whole", False)))
    for folder, t in tags.items():
        open(os.path.join(tmp, folder, "TAGS.TXT"), "w").write("\n".join(t) + "\n")
    if os.path.isdir(sdir):
        import shutil
        shutil.rmtree(sdir)
    os.replace(tmp, sdir)
    open(os.path.join(d, "CREDITS.TXT"), "w").write(credits(data))
    return 1 if check_pack(d) or levels([d]) else 0


def levels(packs, check=False):
    """Each file's level: how far its role's phrase sits from LEVELS, to half a dB. Written to TAGS.TXT, or compared with it; returns how many are off."""
    import engine_presets as ep, phrase_level
    engs_colour = [p["def"] for p in ep.engines()[1]]
    sampler = int(re.search(r"\bSampler = (\d+)", open(os.path.join(REPO, "firmware/src/core/Id.h")).read()).group(1))
    sounds, want = [], {}
    for d in packs:
        data = json.load(open(os.path.join(d, "src", "samples.json")))
        for s in data["samples"]:
            f = "%s/%s.wav" % (folder_of(data, s), s["name"])
            want[f] = LEVELS[s["role"] if s["role"] != "-" else s["folder"]]
            sounds.append({"tag": f, "unit": sampler, "role": 0 if s["role"] == "-" else ep.prs.ROLES.index(s["role"]), "colour": engs_colour,
                           "files": [(f, os.path.join(d, "Sample", f))], "set": {"SLICE\tMODE": "SYNC"} if s.get("folder") == "BREAK" else {}})
    now = phrase_level.measure(sounds)
    off = 0
    for d in packs:
        for folder in sorted(os.listdir(os.path.join(d, "Sample"))):
            p = os.path.join(d, "Sample", folder, "TAGS.TXT")
            lines = [l.split("\t") for l in open(p).read().splitlines()]
            for l in lines:
                f = "%s/%s" % (folder, l[0])
                level = max(-LEVEL_MAX, min(LEVEL_MAX, round((want[f] - now[f]) * 2) / 2))
                if len(l) < 7 or abs(float(l[6]) - level) > LEVEL_TOL:
                    off += 1
                    print("%s: level %s dB, measured %.1f" % (f, l[6] if len(l) >= 7 else "none", level))
                if not check:
                    l[6:7] = ["%.1f" % (level + 0.0)]
            if not check:
                open(p, "w").write("".join("\t".join(l) + "\n" for l in lines))
    print("sample_pack levels: %d files, %d %s" % (len(sounds), off, "FAILED: over %.0f dB off (tools/sample_pack.py levels)" % LEVEL_TOL if check and off else "moved" if off else "off"))
    return off if check else 0


def sample_packs():
    return sorted(os.path.join(PACKS, p) for p in os.listdir(PACKS) if os.path.isfile(os.path.join(PACKS, p, "src", "samples.json")))


def self_test():
    good = {"name": "T", "prefix": "T", "upstream": {"name": "U", "repo": "a/b", "commit": "c", "licence": "CC0-1.0", "author": "x", "url": "u"},
            "caps": {"KICK": 0.9}, "samples": [{"role": "KICK", "name": "One", "src": "a.wav", "sha256": "0" * 64}]}
    plants = [
        ("a non-commercial licence", {"samples": [dict(good["samples"][0], licence="CC-BY-NC-4.0")]}),
        ("a private file", {"samples": [dict(good["samples"][0], licence="private")]}),
        ("no sha256", {"samples": [dict(good["samples"][0], sha256="")]}),
        ("a Floor cap over 1.5 s", {"caps": {"KICK": 3.0}}),
        ("a name taken twice", {"samples": good["samples"] * 2}),
        ("a melodic sound with no note", {"caps": {"LEAD": 1.0}, "samples": [dict(good["samples"][0], role="LEAD")]}),
        ("an unknown role", {"samples": [dict(good["samples"][0], role="KAZOO")]}),
        ("a folder name too long", {"prefix": "LONGPREFIX"}),
        ("no upstream commit", {"upstream": dict(good["upstream"], commit="")}),
    ]
    loop = {"folder": "BREAK", "role": "-", "name": "Loop", "make": {"kind": "break", "bpm": 90, "bars": 1, "lanes": [{"hits": "x" * 16, "from": {"x": ["a"]}}]}}
    made_pack = {"name": "T", "prefix": "T", "upstreams": {"u": good["upstream"]}, "sources": {"a": {"up": "u", "src": "a.wav", "sha256": "0" * 64}},
                 "caps": {"BREAK": 8.0}, "samples": [loop]}
    made_plants = [
        ("a recipe with a source the pack lacks", {"sources": {}}),
        ("a source with no sha256", {"sources": {"a": {"up": "u", "src": "a.wav"}}}),
        ("a non-commercial collection", {"upstreams": {"u": dict(good["upstream"], licence="CC-BY-NC-3.0")}}),
        ("a loop over its limit", {"caps": {"BREAK": 9.0}}),
        ("a made sample in no known folder", {"samples": [dict(loop, folder="KAZOO")]}),
    ]
    missed = 0
    if data_errs(made_pack):
        print("sample_pack self-test: the good made pack is refused:", data_errs(made_pack)); missed += 1
    for what, change in made_plants:
        if not data_errs(dict(made_pack, **change)):
            print("sample_pack self-test: NOT reported:", what); missed += 1
    if data_errs(good):
        print("sample_pack self-test: the good pack is refused:", data_errs(good)); missed += 1
    for what, change in plants:
        if not data_errs(dict(good, **change)):
            print("sample_pack self-test: NOT reported:", what); missed += 1
    # on disk: a stray file, a stereo file, a long file
    with tempfile.TemporaryDirectory() as t:
        d = os.path.join(t, "T")
        os.makedirs(os.path.join(d, "src"))
        json.dump(good, open(os.path.join(d, "src", "samples.json"), "w"))
        os.makedirs(os.path.join(d, "Sample", "T KICK"))
        pcm = struct.pack("<%dh" % (RATE // 2), *[int(16000 * math.sin(i * 0.05)) for i in range(RATE // 2)])
        open(os.path.join(d, "Sample", "T KICK", "One.wav"), "wb").write(wav_bytes(pcm))
        open(os.path.join(d, "Sample", "T KICK", "TAGS.TXT"), "w").write("One.wav\tKICK\t-\t-9.0\t-\t0.500\t-3.5\n")
        open(os.path.join(d, "CREDITS.TXT"), "w").write(credits(good))
        quiet = lambda *a: None
        if check_pack(d, quiet):
            print("sample_pack self-test: the good pack on disk is refused:", check_pack(d)); missed += 1
        open(os.path.join(d, "Sample", "T KICK", "Stray.wav"), "wb").write(wav_bytes(pcm))
        if not check_pack(d, quiet):
            print("sample_pack self-test: NOT reported: a stray file"); missed += 1
        os.remove(os.path.join(d, "Sample", "T KICK", "Stray.wav"))
        open(os.path.join(d, "Sample", "T KICK", "One.wav"), "wb").write(wav_bytes(bytes(RATE // 25) + pcm[RATE // 25:]))
        if not check_pack(d, quiet):
            print("sample_pack self-test: NOT reported: a hit that waits 20 ms"); missed += 1
        open(os.path.join(d, "Sample", "T KICK", "One.wav"), "wb").write(wav_bytes(pcm * 3))
        if not check_pack(d, quiet):
            print("sample_pack self-test: NOT reported: a file over its cap"); missed += 1
    n = len(plants) + len(made_plants) + 3
    print("sample_pack self-test: %d of %d planted faults reported" % (n - missed, n))
    return 1 if missed else 0


def main(argv):
    if argv[:1] == ["build"] and len(argv) == 2:
        return build(argv[1])
    if argv[:1] == ["check"]:
        bad = 0
        for d in argv[1:] or sample_packs():
            bad += bool(check_pack(d))
        return 1 if bad else 0
    if argv in (["levels"], ["levels", "check"]):
        return 1 if levels(sample_packs(), len(argv) == 2) else 0
    if argv[:1] == ["--self-test"]:
        return self_test()
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
