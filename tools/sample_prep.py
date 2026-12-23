#!/usr/bin/env python3
"""Gets a folder of your own samples onto the card (issue C10 #338; design 16.5 route 1, T51 in section 17). Runs on your computer;
nothing leaves it.

    sample_prep.py scan SRC[=FOLDER] [...] -o CARD [--list FILE] [--max-mb N] [--rate HZ]
    sample_prep.py --self-test

For every .wav under SRC (or every path in --list, one per line, relative to the first SRC or absolute): read it (PCM 8/16/24/32 or
float 32, any channel count, any rate), fold to mono, resample to 48 kHz, trim silence at both ends (a 1 ms lead and a 10 ms fade are
kept), normalise the peak to -1 dBFS, and guess a role from the file's name and folders, else from its sound. Exact duplicates (same
audio after all that) are written once. Out:
    CARD/Sample/<FOLDER>/<name>.wav   48 kHz mono 16-bit. FOLDER is the role (app/Roles.h names: KICK SNARE HAT RIDE PERC TOM BASS
                                      CHORD LEAD PAD) or one of BREAK FOLEY VOX; SRC=FOLDER puts everything from SRC in FOLDER instead
                                      (a drum machine kept together as a kit; at most 11 characters, the board's category name). The
                                      board's folder is its category today, so this works with no firmware change (route 2). Names are at most 23 printable ASCII characters
                                      (app/SampleLib.h kSampleNameLen 24 with its NUL), unique in their folder.
    CARD/Sample/<FOLDER>/TAGS.TXT     one line a file, tab-separated: file name, role, root note (MIDI, or -), loudness (RMS dBFS),
                                      tempo (BPM from the name, or -), seconds. One per folder, so packs and your own never collide. The
                                      device reads name, role and root at boot (app/SampleLib.h applyTags): BROWSE's ROLE, and a pitched
                                      BASS/CHORD/LEAD/PAD sample tuned to the project's key.
    CARD/Sample/REPORT.TXT            counts and sizes per folder, what was skipped and why, and the RAM rule (16.5): Floor and Motion
                                      samples at most 1.5 s each; a kit's samples at most 1.5 MB.
--rate 22050 (or 11025) writes a lo-fi pack: the same files at that rate, so they take 2.2 (4.4) times less of the card and of the board's
sample memory, sound like an old sampler, and need nothing from the firmware (it plays any rate). Loudness, role and root are still judged
at 48 kHz. A second run onto the same card is fine if its folders are others (SRC=FOLDER): a folder's TAGS.TXT is the last run's.
The card's 4,096-file and 64-folder limits (SampleLib.h) and --max-mb (default 2048) stop the scan with a message. Licences are yours to
judge: this tool copies nothing anywhere but CARD. Needs numpy."""
import hashlib, os, re, struct, sys, tempfile

try:
    import numpy as np
except ImportError:  # pragma: no cover
    sys.exit("sample_prep.py needs numpy (pip install numpy)")

RATE = 48000
NAME_LEN = 23                 # app/SampleLib.h kSampleNameLen 24, less the NUL
MAX_FILES, MAX_FOLDERS = 4096, 64   # app/SampleLib.h kMaxSamples, kMaxSampleCats
MAX_SECONDS = 120             # board/Card.cpp readWav keeps at most 120 s
SILENCE_DB = -60.0
LATE_S, STRUCK_S = 0.005, 0.010   # a sound that is quiet for longer than the first and then hits within the second speaks late (to_attack)
PEAK_DB = -1.0
SHORT_ROLES = {"KICK", "SNARE", "HAT", "RIDE", "PERC", "TOM"}   # Floor and Motion: the 1.5 s rule
SHORT_LIMIT = 1.5
KIT_BYTES = 1.5 * 1024 * 1024
FOLDERS = ["KICK", "SNARE", "HAT", "RIDE", "PERC", "TOM", "BASS", "CHORD", "LEAD", "PAD", "BREAK", "FOLEY", "VOX"]

# Name and folder words, first match wins. Order matters: "snare roll" is a snare, "808 kick" a kick, a "drum loop" a break.
WORDS = [
    ("BREAK", r"break|breaks|loop|groove|amen|fill"),
    ("VOX", r"vox|vocal|voice|choir|chant|acapella|adlib|spoken|speech"),
    ("FOLEY", r"foley|field|ambien|nature|rain|footstep|paper|coins?|gravel|wood ?hit|kitchen|sfx|noise ?fx"),
    ("KICK", r"kick|kik|\bbd\b|bassdrum|bass drum|\bbd\d"),
    ("SNARE", r"snare|\bsd\b|\bsn\b|clap|\bcp\b|rim|snap|stick"),
    ("HAT", r"hi ?hat|hihat|\bhh|\bch\b|\boh\b|\bchh|\bohh|closed|open ?hat|\bhat"),
    ("RIDE", r"ride|crash|cymbal|\bcy\b|shake|tamb|maraca|cabasa|splash|china"),
    ("TOM", r"\btom|\btm\b|\blt\b|\bmt\b|\bht\b"),
    ("PERC", r"perc|conga|bongo|cowbell|clave|block|agogo|timbale|triangle|guiro|cuica|djembe|tabla|zap|blip"),
    ("BASS", r"bass|\bsub\b|808"),
    ("CHORD", r"chord|stab|organ|piano|keys|rhodes|wurli|\bep\b|guitar|strings?|brass|horn"),
    ("PAD", r"pad|atmos|drone|texture|swell|evolv"),
    ("LEAD", r"lead|bell|pluck|arp|synth|flute|sax|reed|mallet|marimba|vibe|glock"),
]
WORD_RES = [(f, re.compile(p, re.I)) for f, p in WORDS]
BPM_RE = re.compile(r"(\d{2,3}(?:\.\d)?) ?bpm", re.I)
NOTE_RE = re.compile(r"(?:^|[ _\-(])([A-G])([#b]?)(-?\d)?(?:m|min|maj)?(?=$|[ _\-).])")
NOTE_BASE = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


# ---------------------------------------------------------------- reading

def read_wav(path):
    """(samples as float64 mono in -1..1, rate) or raises ValueError."""
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a RIFF/WAVE file")
    pos, fmt, pcm = 12, None, None
    while pos + 8 <= len(data):
        tag, n = data[pos:pos + 4], struct.unpack_from("<I", data, pos + 4)[0]
        body = data[pos + 8:pos + 8 + n]
        if tag == b"fmt " and len(body) >= 16:
            code, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", body)
            if code == 0xFFFE and len(body) >= 26:
                code = struct.unpack_from("<H", body, 24)[0]
            fmt = (code, ch, rate, bits)
        elif tag == b"data":
            pcm = body
        pos += 8 + n + (n & 1)
    if not fmt or pcm is None:
        raise ValueError("no fmt or data chunk")
    code, ch, rate, bits = fmt
    if not (1 <= ch <= 8 and 4000 <= rate <= 192000):
        raise ValueError(f"{ch} channels at {rate} Hz")
    width = bits // 8
    usable = len(pcm) - len(pcm) % (width * ch)
    raw = pcm[:usable]
    if code == 1 and bits == 8:
        x = (np.frombuffer(raw, np.uint8).astype(np.float64) - 128.0) / 128.0
    elif code == 1 and bits == 16:
        x = np.frombuffer(raw, "<i2").astype(np.float64) / 32768.0
    elif code == 1 and bits == 24:
        b = np.frombuffer(raw, np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        x = (np.where(v & 0x800000, v - 0x1000000, v)).astype(np.float64) / 8388608.0
    elif code == 1 and bits == 32:
        x = np.frombuffer(raw, "<i4").astype(np.float64) / 2147483648.0
    elif code == 3 and bits == 32:
        x = np.frombuffer(raw, "<f4").astype(np.float64)
    elif code == 3 and bits == 64:
        x = np.frombuffer(raw, "<f8").astype(np.float64)
    else:
        raise ValueError(f"format {code}, {bits} bit")
    x = x.reshape(-1, ch).mean(axis=1) if ch > 1 else x
    return np.nan_to_num(x), rate


def resample(x, rate, to=RATE):
    if rate == to or len(x) == 0:
        return x
    n = int(round(len(x) * to / rate))
    spec = np.fft.rfft(x)
    m = n // 2 + 1
    out = np.zeros(m, complex)
    k = min(m, len(spec))
    out[:k] = spec[:k]
    return np.fft.irfft(out, n) * (n / len(x))


def db(v):
    return 20.0 * np.log10(max(v, 1e-12))


def trim(x):
    """Silence off both ends (below SILENCE_DB of full scale), keeping a 1 ms lead and fading the last 10 ms."""
    if len(x) == 0:
        return x
    floor = 10 ** (SILENCE_DB / 20)
    loud = np.nonzero(np.abs(x) > floor)[0]
    if len(loud) == 0:
        return x[:0]
    a = max(0, loud[0] - RATE // 1000)
    b = min(len(x), loud[-1] + 1)
    y = x[a:b].copy()
    fade = min(len(y), RATE // 100)
    if fade:
        y[-fade:] *= np.linspace(1.0, 0.0, fade)
    return y


def to_attack(x):
    """A struck sound from its attack: a recording's hiss or handling before the hit plays every note late. A sound that swells is left as it is."""
    if not len(x):
        return x
    loud = np.abs(x) / max(1e-12, float(np.max(np.abs(x))))
    first, hit = int(np.argmax(loud > 0.03)), int(np.argmax(loud > 0.3))
    if first <= LATE_S * RATE or hit - first > STRUCK_S * RATE:
        return x
    lead = RATE // 1000
    y = x[first - 2 * lead:].copy()
    y[:lead] *= np.linspace(0.0, 1.0, lead)
    return y


# ---------------------------------------------------------------- what a sample is

def centroid(x):
    seg = x[: RATE // 2]
    if len(seg) < 64:
        return 0.0
    mag = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    f = np.fft.rfftfreq(len(seg), 1.0 / RATE)
    return float((mag * f).sum() / max(mag.sum(), 1e-12))


def root_note(x):
    """MIDI note of a steady pitch (autocorrelation over 40 ms..240 ms in), or None if it has none."""
    seg = x[int(0.04 * RATE): int(0.24 * RATE)]
    if len(seg) < 2048:
        return None
    seg = seg - seg.mean()
    ac = np.fft.irfft(np.abs(np.fft.rfft(seg, 2 * len(seg))) ** 2)[: len(seg)]
    if ac[0] <= 0:
        return None
    lo, hi = RATE // 2000, RATE // 30          # 30 Hz .. 2 kHz
    lag = lo + int(np.argmax(ac[lo:hi]))
    if ac[lag] / ac[0] < 0.6:
        return None
    hz = RATE / lag
    return int(round(69 + 12 * np.log2(hz / 440.0)))


def note_from_name(text):
    m = NOTE_RE.search(text)
    if not m:
        return None
    n = NOTE_BASE[m.group(1)] + (1 if m.group(2) == "#" else -1 if m.group(2) == "b" else 0)
    octave = int(m.group(3)) if m.group(3) is not None else 3
    return (octave + 1) * 12 + n


def guess_role(rel, seconds, cent, root):
    name = os.path.splitext(os.path.basename(rel))[0].replace("_", " ")
    for text in (name, rel.replace("_", " ")):        # the file's own name first, then its folders
        for folder, rx in WORD_RES:
            if rx.search(text):
                return folder, "name" if text is name else "folder"
    # by sound: long and pitched is a pad or a lead, long and not is a break or foley; short by brightness
    if seconds > 4.0:
        return ("PAD" if root is not None else "BREAK"), "sound"
    if root is not None and root < 48:
        return "BASS", "sound"
    if root is not None:
        return "LEAD", "sound"
    if cent < 600:
        return "KICK", "sound"
    if cent > 6000:
        return "HAT", "sound"
    return "PERC", "sound"


def short_stem(rel):
    """The file's name without the words it repeats from its folders ("Reverb LinnDrum Sample Pack_Kick" in a folder of that name
    is "Kick"), so a 23-character card name keeps the part that tells samples apart."""
    stem = os.path.splitext(os.path.basename(rel))[0]
    for d in sorted(rel.replace("\\", "/").split("/")[:-1], key=len, reverse=True):
        d = d.strip()
        if len(d) >= 4 and d.lower() in stem.lower():
            i = stem.lower().index(d.lower())
            rest = (stem[:i] + " " + stem[i + len(d):]).strip(" _-.")
            if rest:
                stem = rest
    return re.sub(r"(?i)\b(sample pack|samples?)\b", "", stem).strip(" _-.") or stem


def card_name(stem, taken):
    s = re.sub(r"[^A-Za-z0-9 _\-.()]", "", stem.replace("&", "and")).strip(" ._-")
    s = re.sub(r"\s+", " ", s) or "sample"
    base, n = s[:NAME_LEN].rstrip(" ._-"), 1
    out = base
    while out.lower() in taken:
        n += 1
        suffix = f"_{n}"
        out = base[: NAME_LEN - len(suffix)].rstrip(" ._-") + suffix
    taken.add(out.lower())
    return out


# ---------------------------------------------------------------- the scan

def sources(srcs, listfile):
    """(full path, path shown, FOLDER or None) for every .wav."""
    if listfile:
        with open(listfile, encoding="utf-8") as f:
            for line in f:
                p = line.strip()
                if p and not p.startswith("#"):
                    p, _, folder = p.partition("=")
                    full = p if os.path.isabs(p) else os.path.join(srcs[0], p)
                    yield full, os.path.relpath(full, srcs[0]), folder.strip().upper()[:11].strip() or None
        return
    for spec in srcs:
        src, _, folder = spec.partition("=")
        folder = folder.strip().upper()[:11].strip() or None
        for root, dirs, files in os.walk(src):
            dirs[:] = sorted(d for d in dirs if not d.startswith("."))
            for fn in sorted(files):
                if fn.lower().endswith(".wav") and not fn.startswith("._"):
                    full = os.path.join(root, fn)
                    yield full, os.path.relpath(full, os.path.dirname(os.path.abspath(src))), folder


def scan(srcs, card, listfile=None, max_mb=2048, log=print, rate_out=RATE):
    out_dir = os.path.join(card, "Sample")
    os.makedirs(out_dir, exist_ok=True)
    taken, seen, rows, skipped = {}, set(), [], []
    total = 0
    for full, rel, fixed in sources(srcs, listfile):
        try:
            x, rate = read_wav(full)
        except (OSError, ValueError) as e:
            skipped.append((rel, str(e)))
            continue
        x = trim(resample(x[: int(MAX_SECONDS * rate)], rate))
        peak = float(np.max(np.abs(x))) if len(x) else 0.0
        if peak < 10 ** (SILENCE_DB / 20):
            skipped.append((rel, "silent"))
            continue
        x = x * (10 ** (PEAK_DB / 20) / peak)
        y = resample(x, RATE, rate_out)
        y = y * (10 ** (PEAK_DB / 20) / max(float(np.max(np.abs(y))), 1e-9)) if rate_out != RATE else x
        pcm16 = np.clip(np.round(y * 32767.0), -32768, 32767).astype("<i2").tobytes()
        h = hashlib.sha1(pcm16).hexdigest()
        if h in seen:
            skipped.append((rel, "duplicate"))
            continue
        seconds = len(x) / RATE
        root = note_from_name(os.path.basename(rel)) or root_note(x)
        role, why = guess_role(rel, seconds, centroid(x), root)
        folder = fixed or role
        if folder not in taken and len(taken) >= MAX_FOLDERS:
            skipped.append((rel, "the card's folder limit"))
            continue
        if len(rows) >= MAX_FILES or total + len(pcm16) + 44 > max_mb * 1024 * 1024:
            skipped.append((rel, "the file limit or --max-mb"))
            break
        seen.add(h)
        name = card_name(short_stem(rel), taken.setdefault(folder, set()))
        os.makedirs(os.path.join(out_dir, folder), exist_ok=True)
        with open(os.path.join(out_dir, folder, name + ".wav"), "wb") as f:
            f.write(b"RIFF" + struct.pack("<I", 36 + len(pcm16)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate_out, rate_out * 2, 2, 16)
                    + b"data" + struct.pack("<I", len(pcm16)) + pcm16)
        total += len(pcm16) + 44
        bpm = BPM_RE.search(rel)
        rms = db(float(np.sqrt(np.mean(x * x))))
        rows.append(dict(path=f"{folder}/{name}.wav", role=role, folder=folder, root=root, rms=rms, bpm=bpm.group(1) if bpm else None,
                         sec=seconds, bytes=len(pcm16) + 44, src=rel, why=why))
    for folder in sorted({r["folder"] for r in rows}):
        with open(os.path.join(out_dir, folder, "TAGS.TXT"), "w", encoding="ascii") as f:
            f.write("# name\trole\troot\trms_db\tbpm\tseconds  (tools/sample_prep.py)\n")
            for r in rows:
                if r["folder"] == folder:
                    name = r["path"].split("/", 1)[1]
                    f.write(f"{name}\t{r['role']}\t{r['root'] if r['root'] is not None else '-'}\t{r['rms']:.1f}\t{r['bpm'] or '-'}\t{r['sec']:.3f}\n")
    report = make_report(rows, skipped, total)
    with open(os.path.join(out_dir, "REPORT.TXT"), "w", encoding="utf-8") as f:
        f.write(report)
    log(report)
    return rows, skipped


def make_report(rows, skipped, total):
    L = [f"{len(rows)} samples, {total / 1048576:.1f} MB, {len(skipped)} skipped", "", "role     files     MB  longest  by name/folder/sound"]
    for folder in FOLDERS:
        rs = [r for r in rows if r["role"] == folder]
        if not rs:
            continue
        why = [sum(r["why"] == w for r in rs) for w in ("name", "folder", "sound")]
        L.append(f"{folder:7s} {len(rs):6d} {sum(r['bytes'] for r in rs) / 1048576:6.1f} {max(r['sec'] for r in rs):7.1f}s  {why[0]}/{why[1]}/{why[2]}")
    folders = sorted({r["folder"] for r in rows} - set(FOLDERS))
    if folders:
        L += ["", "folder        files     MB"] + [f"{f:11s} {sum(r['folder'] == f for r in rows):7d} {sum(r['bytes'] for r in rows if r['folder'] == f) / 1048576:6.1f}" for f in folders]
    long_ = [r for r in rows if r["role"] in SHORT_ROLES and r["sec"] > SHORT_LIMIT]
    L += ["", f"RAM rule (design 16.5): {len(long_)} Floor/Motion samples over {SHORT_LIMIT} s; a kit's samples at most {KIT_BYTES / 1048576:.1f} MB."]
    L += [f"  {r['path']}  {r['sec']:.1f} s" for r in long_[:40]]
    by_sound = [r for r in rows if r["why"] == "sound"]
    if by_sound:
        L += ["", f"Guessed from the sound alone (check these): {len(by_sound)}"] + [f"  {r['path']}  <- {r['src']}" for r in by_sound[:60]]
    if skipped:
        L += ["", "Skipped:"] + [f"  {p}: {why}" for p, why in skipped[:200]]
    return "\n".join(L) + "\n"


# ---------------------------------------------------------------- self-test

def self_test():
    fails = []
    def check(c, m):
        if not c:
            fails.append(m)
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "lib", "Drums")
        os.makedirs(src)
        t = np.arange(int(0.3 * 44100)) / 44100
        kick = np.sin(2 * np.pi * 55 * t) * np.exp(-t * 12)
        def save(name, x, rate=44100, bits=16, ch=1):
            data = np.repeat(x[:, None], ch, axis=1).reshape(-1)
            if bits == 16:
                pcm = (data * 32767).astype("<i2").tobytes()
                code = 1
            else:
                pcm = data.astype("<f4").tobytes()
                code = 3
            with open(os.path.join(src, name), "wb") as f:
                f.write(b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " +
                        struct.pack("<IHHIIHH", 16, code, ch, rate, rate * ch * bits // 8, ch * bits // 8, bits) + b"data" + struct.pack("<I", len(pcm)) + pcm)
        save("BD 808 Long Name That Goes On And On.wav", np.concatenate([np.zeros(4410), kick]))
        save("kick copy.wav", np.concatenate([np.zeros(4410), kick]))                 # same audio: a duplicate
        save("Closed HH 01.wav", np.random.default_rng(1).uniform(-0.5, 0.5, 4000) * np.exp(-np.arange(4000) / 600), 96000, 32, 2)
        save("mystery.wav", np.sin(2 * np.pi * 440 * np.arange(48000) / 48000) * 0.5, 48000)
        save("silence.wav", np.zeros(1000))
        with open(os.path.join(src, "broken.wav"), "wb") as f:
            f.write(b"RIFF\0\0\0\0WAVEjunk")
        card = os.path.join(tmp, "card")
        rows, skipped = scan([os.path.join(tmp, "lib")], card, log=lambda s: None)
        by = {r["src"].split("/")[-1]: r for r in rows}
        check(len(rows) == 3, f"3 samples written, got {len(rows)}")
        k = by.get("BD 808 Long Name That Goes On And On.wav")
        check(k and k["role"] == "KICK" and len(k["path"].split("/")[1]) - 4 <= NAME_LEN, "kick: KICK, name within 23")
        check(k and k["sec"] < 0.32, "kick: leading silence trimmed")
        h = by.get("Closed HH 01.wav")
        check(h and h["role"] == "HAT", "hat from its name, 96 kHz float stereo read")
        m = by.get("mystery.wav")
        check(m and m["role"] == "LEAD" and m["root"] == 69 and m["why"] == "sound", f"a steady 440 Hz is a LEAD at A4: {m}")
        reasons = dict(skipped)
        check(reasons.get("Drums/kick copy.wav") == "duplicate" or any(w == "duplicate" for _, w in skipped), "duplicate skipped")
        check(any(w == "silent" for _, w in skipped) and any("RIFF" in w or "chunk" in w for _, w in skipped), "silent and broken skipped")
        x, rate = read_wav(os.path.join(card, "Sample", k["path"]))
        check(rate == RATE and abs(db(np.max(np.abs(x))) - PEAK_DB) < 0.1, "written at 48 kHz, peak -1 dBFS")
        tags = [l for r in sorted({r["folder"] for r in rows}) for l in open(os.path.join(card, "Sample", r, "TAGS.TXT")).read().splitlines()[1:]]
        check(len(tags) == 3 and all(len(l.split("\t")) == 6 and "/" not in l.split("\t")[0] for l in tags), "TAGS.TXT per folder: 3 rows of 6 fields, names only")
        lofi, _ = scan([os.path.join(tmp, "lib")], os.path.join(tmp, "card3"), log=lambda s: None, rate_out=22050)
        x, rate = read_wav(os.path.join(tmp, "card3", "Sample", k["path"]))
        check(rate == 22050 and abs(len(x) / rate - k["sec"]) < 0.001 and abs(db(np.max(np.abs(x))) - PEAK_DB) < 0.1, "--rate 22050: the same length and peak")
        check([(r["path"], r["role"], r["root"]) for r in lofi] == [(r["path"], r["role"], r["root"]) for r in rows], "--rate 22050: the same roles and roots")
        taken = set()
        check(card_name("A" * 30, taken) == "A" * 23 and card_name("A" * 30, taken) == "A" * 21 + "_2", "names cut and made unique")
        rows2, _ = scan([os.path.join(tmp, "lib") + "=my machine kit"], os.path.join(tmp, "card2"), log=lambda s: None)
        check(all(r["folder"] == "MY MACHINE" and r["path"].startswith("MY MACHINE/") for r in rows2) and
              {r["role"] for r in rows2} == {"KICK", "HAT", "LEAD"}, "SRC=FOLDER keeps the kit together, roles still tagged")
        check(short_stem("Reverb LinnDrum Sample Pack/Audio/Reverb LinnDrum Sample Pack_Kick 2.wav") == "Kick 2", "folder words dropped")
        check(guess_role("x/CHH.wav", 0.1, 8000, None)[0] == "HAT" and guess_role("x/DMX_stick.wav", 0.1, 3000, None)[0] == "SNARE", "CHH, stick")
        check(note_from_name("Bass C2 loop") == 36 and note_from_name("Pad F#3") == 54, "root from the name")
    for f in fails:
        print("FAILED", f)
    print(f"sample_prep self-test: {len(fails)} failed")
    return 1 if fails else 0


def main(argv):
    if argv[:1] == ["--self-test"]:
        return self_test()
    if not argv or argv[0] != "scan" or "-o" not in argv:
        print(__doc__)
        return 2
    args = argv[1:]
    card = args[args.index("-o") + 1]
    listfile = args[args.index("--list") + 1] if "--list" in args else None
    max_mb = float(args[args.index("--max-mb") + 1]) if "--max-mb" in args else 2048
    rate_out = int(args[args.index("--rate") + 1]) if "--rate" in args else RATE
    if not 8000 <= rate_out <= RATE:
        print("--rate is 8000 to 48000")
        return 2
    flags = {"-o", "--list", "--max-mb", "--rate"}
    srcs = [a for i, a in enumerate(args) if a not in flags and (i == 0 or args[i - 1] not in flags)]
    srcs = [s.split("=")[0] for s in srcs[:1]] + srcs[1:] if listfile else srcs
    if not srcs:
        print("no source folder")
        return 2
    scan(srcs, card, listfile, max_mb, rate_out=rate_out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
