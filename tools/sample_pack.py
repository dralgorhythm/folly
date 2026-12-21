#!/usr/bin/env python3
"""Factory sample packs (issue C12 #340; design 16.5, 16.7, 16.8 E8 E10, T44 T45): one-shots from a licence-clean upstream, cut to the
card's rules, with a provenance line per file. tools/bake_pack.py check runs the check below on every pack that has src/samples.json.

    sample_pack.py build PACKDIR     fetch each upstream file (pinned commit, sha256 checked; cached in ~/.cache/folly-packs), cut it,
                                     and rewrite PACKDIR/Sample/, PACKDIR/CREDITS.TXT. The one step that needs the network.
    sample_pack.py check [PACKDIR]   no network: what is on disk is what samples.json lists and keeps the rules; exit 1 on a finding
    sample_pack.py --self-test       planted faults are each reported

Folder convention (C01's, plus samples): content/packs/NAME/ holds src/samples.json, CREDITS.TXT and Sample/<FOLDER>/*.wav; the card gets
/Sample/<FOLDER>/ (the sampler's folders: tools/make_sd_content.py copies them) and /CATHODE/PACKS/NAME/CREDITS.TXT. FOLDER is the pack's
prefix and a role, at most 11 characters (the board's category name: "ATTIC SNARE"). Each folder has a TAGS.TXT, one line a file,
tab-separated: file name, role, root note (MIDI, or -), loudness (RMS dBFS), tempo (-), seconds: the columns of tools/sample_prep.py's,
per folder so packs and your own samples never write the same file (the device reads them in C11 #339).

src/samples.json: "upstream" {name, repo, commit, licence, author, url}: where every file comes from; "prefix"; "caps" {ROLE: seconds}
(a sample is cut there with a 20 ms fade); "samples" [{role, name, src, sha256}] (src: the path in the upstream repo; licence and author
may be given per sample). The cut: fold to mono, 48 kHz, trim silence (sample_prep.py's trim), cap, normalise the peak to -1 dBFS, 16-bit.
`check` needs only the standard library (CI has no numpy); `build` needs numpy. The rules: licence one of CC0-1.0 or CC-BY-4.0 (NC, ND, private or stock refused: E10); every file listed, every listed file there, 48 kHz
mono 16-bit; a Floor or Motion sample at most 1.5 s (E8); the pack at most MAX_MB; names at most 23 printable characters, unique per
folder; CREDITS.TXT and each TAGS.TXT exactly what the data makes. Needs numpy."""
import hashlib, json, math, os, struct, sys, tempfile, urllib.parse, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

RATE, NAME_LEN, SHORT_LIMIT = 48000, 23, 1.5   # = tools/sample_prep.py's (imported only to build: CI's check runs without numpy)
PACKS = os.path.join(REPO, "content", "packs")
CACHE = os.path.join(os.path.expanduser("~"), ".cache", "folly-packs")
ALLOWED = {"CC0-1.0", "CC-BY-4.0"}
SHORT = {"KICK", "SNARE", "HAT", "RIDE", "PERC", "TOM"}   # Floor and Motion: the 1.5 s rule (design 16.5)
ROLES = SHORT | {"BASS", "CHORD", "LEAD", "PAD"}
MAX_MB = 6.0            # T45: the first factory pack, under 6 MB on the card
FOLDER_LEN = 11         # the board's category name (app/SampleLib.h)
FADE_S = 0.02


def folder_of(data, role):
    return "%s %s" % (data["prefix"], role)


def licence_of(data, s):
    return s.get("licence", data["upstream"]["licence"])


def wav_bytes(pcm):
    return (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16)
            + b"data" + struct.pack("<I", len(pcm)) + pcm)


def cut(raw_path, cap):
    import sample_prep as sp
    np = sp.np
    x, rate = sp.read_wav(raw_path)
    x = sp.trim(sp.resample(x, rate))
    n = min(len(x), int(cap * sp.RATE))
    x = x[:n].copy()
    f = min(n, int(FADE_S * sp.RATE))
    if f:
        x[n - f:] *= np.linspace(1.0, 0.0, f)
    peak = float(np.max(np.abs(x))) if n else 0.0
    if peak < 10 ** (sp.SILENCE_DB / 20):
        raise ValueError("silent")
    x = x * (10 ** (sp.PEAK_DB / 20) / peak)
    return np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2").tobytes()


def tags_line(name, role, pcm):
    """TAGS.TXT's line for a file (build: root note for a TOM, loudness)."""
    import sample_prep as sp
    x = sp.np.frombuffer(pcm, "<i2").astype(sp.np.float64) / 32768.0
    root = sp.root_note(x) if role == "TOM" else None
    rms = sp.db(float(sp.np.sqrt(sp.np.mean(x * x))))
    return "%s.wav\t%s\t%s\t%.1f\t-\t%.3f" % (name, role, root if root is not None else "-", rms, len(x) / RATE)


def credits(data):
    u = data["upstream"]
    lines = ["%s: factory sample pack for the Folly firmware (tools/sample_pack.py)" % data["name"], "",
             "Every sound here comes from %s (%s), by %s, at commit %s, licence %s." % (u["name"], u["url"], u["author"], u["commit"], u["licence"]),
             "Cut to one-shots (mono, 48 kHz, trimmed, capped, peak-normalised); nothing else was added.", "",
             "file <- upstream path [licence, author where it differs]"]
    for s in data["samples"]:
        extra = []
        if licence_of(data, s) != u["licence"]:
            extra.append(licence_of(data, s))
        if s.get("author"):
            extra.append(s["author"])
        lines.append("%s/%s.wav <- %s%s" % (folder_of(data, s["role"]), s["name"], s["src"], (" [%s]" % ", ".join(extra)) if extra else ""))
    return "\n".join(lines) + "\n"


def data_errs(data):
    errs = []
    u = data.get("upstream") or {}
    for k in ("name", "repo", "commit", "licence", "author", "url"):
        if not u.get(k):
            errs.append("upstream has no %s" % k)
    pre = data.get("prefix", "")
    if not pre or not pre.isalnum() or pre != pre.upper():
        errs.append("prefix is upper case letters and digits")
    names = set()
    for i, s in enumerate(data.get("samples", [])):
        tag = "sample %d %r" % (i + 1, s.get("name"))
        lic = licence_of(data, s)
        if lic not in ALLOWED:
            errs.append("%s: licence %r is not shippable (E10: %s only; NC, ND, private and stock are refused)" % (tag, lic, ", ".join(sorted(ALLOWED))))
        if s.get("role") not in ROLES:
            errs.append("%s: role is one of %s" % (tag, ", ".join(sorted(ROLES)))); continue
        if len(folder_of(data, s["role"])) > FOLDER_LEN:
            errs.append("%s: folder %r is over %d characters" % (tag, folder_of(data, s["role"]), FOLDER_LEN))
        n = s.get("name")
        if not isinstance(n, str) or not 1 <= len(n) <= NAME_LEN or not all(32 <= ord(c) < 127 for c in n) or n.strip() != n:
            errs.append("%s: name is 1..%d printable ASCII characters" % (tag, NAME_LEN))
        key = (s["role"], (n or "").lower())
        if key in names:
            errs.append("%s: the name is taken in its folder" % tag)
        names.add(key)
        if not s.get("src") or len(s.get("sha256", "")) != 64:
            errs.append("%s: no provenance (src and the upstream file's sha256)" % tag)
        cap = (data.get("caps") or {}).get(s["role"])
        if s["role"] in SHORT and (cap is None or cap > SHORT_LIMIT):
            errs.append("%s: %s needs a cap of at most %.1f s (E8)" % (tag, s["role"], SHORT_LIMIT))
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


def tags_ok(line, name, role, pcm):
    """Whether a TAGS.TXT line is this file's: name, role and seconds as the file is (root and loudness are build's, unchecked)."""
    f = line.split("\t")
    return len(f) == 6 and f[0] == name + ".wav" and f[1] == role and f[5] == "%.3f" % (len(pcm) / 2 / RATE)


def check_pack(d, log=print):
    name = os.path.basename(os.path.normpath(d))
    data = json.load(open(os.path.join(d, "src", "samples.json")))
    errs = data_errs(data)
    if data.get("name") != name:
        errs.append("samples.json name %r is not the folder's %r" % (data.get("name"), name))
    total, want = 0, {}
    if not errs:
        for s in data["samples"]:
            want.setdefault(folder_of(data, s["role"]), []).append(s)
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
                if s["role"] in SHORT and len(pcm) / 2 > data["caps"][s["role"]] * RATE + 1:
                    errs.append("Sample/%s/%s.wav is %.2f s, over its cap" % (folder, s["name"], len(pcm) / 2 / RATE))
                if tags[k] and not tags_ok(tags[k], s["name"], s["role"], pcm):
                    errs.append("Sample/%s/TAGS.TXT line %d is not %s.wav's (tools/sample_pack.py build)" % (folder, k + 1, s["name"]))
        cp = os.path.join(d, "CREDITS.TXT")
        if not os.path.exists(cp) or open(cp).read() != credits(data):
            errs.append("CREDITS.TXT is not what samples.json makes (tools/sample_pack.py build)")
        if total > MAX_MB * 1024 * 1024:
            errs.append("the pack is %.2f MB, over %.1f MB (T45)" % (total / 1048576, MAX_MB))
    for e in errs:
        log("%s: %s" % (name, e))
    if not errs:
        by = ", ".join("%s %d" % (f.split(" ", 1)[1], len(ss)) for f, ss in sorted(want.items()))
        log("%s: ok, %d samples (%s), %.2f MB, %s from %s" % (name, len(data["samples"]), by, total / 1048576, data["upstream"]["licence"],
                                                         data["upstream"]["name"]))
    return errs


def fetch(data, s):
    os.makedirs(CACHE, exist_ok=True)
    p = os.path.join(CACHE, s["sha256"])
    if not os.path.exists(p):
        u = data["upstream"]
        url = "https://raw.githubusercontent.com/%s/%s/%s" % (u["repo"], u["commit"], urllib.parse.quote(urllib.parse.unquote(s["src"])))
        with urllib.request.urlopen(url, timeout=60) as r:
            b = r.read()
        open(p + ".part", "wb").write(b)
        os.replace(p + ".part", p)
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
        folder = folder_of(data, s["role"])
        os.makedirs(os.path.join(tmp, folder), exist_ok=True)
        pcm = cut(fetch(data, s), data["caps"].get(s["role"], 120))
        open(os.path.join(tmp, folder, s["name"] + ".wav"), "wb").write(wav_bytes(pcm))
        tags.setdefault(folder, []).append(tags_line(s["name"], s["role"], pcm))
    for folder, t in tags.items():
        open(os.path.join(tmp, folder, "TAGS.TXT"), "w").write("\n".join(t) + "\n")
    if os.path.isdir(sdir):
        import shutil
        shutil.rmtree(sdir)
    os.replace(tmp, sdir)
    open(os.path.join(d, "CREDITS.TXT"), "w").write(credits(data))
    return 1 if check_pack(d) else 0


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
        ("an unknown role", {"samples": [dict(good["samples"][0], role="KAZOO")]}),
        ("a folder name too long", {"prefix": "LONGPREFIX"}),
        ("no upstream commit", {"upstream": dict(good["upstream"], commit="")}),
    ]
    missed = 0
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
        open(os.path.join(d, "Sample", "T KICK", "TAGS.TXT"), "w").write("One.wav\tKICK\t-\t-9.0\t-\t0.500\n")
        open(os.path.join(d, "CREDITS.TXT"), "w").write(credits(good))
        quiet = lambda *a: None
        if check_pack(d, quiet):
            print("sample_pack self-test: the good pack on disk is refused:", check_pack(d)); missed += 1
        open(os.path.join(d, "Sample", "T KICK", "Stray.wav"), "wb").write(wav_bytes(pcm))
        if not check_pack(d, quiet):
            print("sample_pack self-test: NOT reported: a stray file"); missed += 1
        os.remove(os.path.join(d, "Sample", "T KICK", "Stray.wav"))
        open(os.path.join(d, "Sample", "T KICK", "One.wav"), "wb").write(wav_bytes(pcm * 3))
        if not check_pack(d, quiet):
            print("sample_pack self-test: NOT reported: a file over its cap"); missed += 1
    n = len(plants) + 2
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
    if argv[:1] == ["--self-test"]:
        return self_test()
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
