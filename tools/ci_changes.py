#!/usr/bin/env python3
"""Which jobs of .github/workflows/ci.yml a change needs, as key=value lines for $GITHUB_OUTPUT.

    tools/ci_changes.py EVENT           pull_request or push: what HEAD changes on top of HEAD^1. Any other event:
                                        everything
    tools/ci_changes.py --self-test     (a ctest)

parts   the parts of tools/check_all.sh: [] when only docs changed. Never narrower: one file moves other areas' renders
arm     an input of the firmware image, or of what is measured on it, changed
costs   what tools/board_cost.py measures of a pull request, a machine each: "starters", "kits"
web     an input of the WASM build or the site changed; on a pull request, only when it edits the web build itself
"""
import json, re, subprocess, sys

# Read by people and agents only: a change to nothing else stops at the doc checks,
DOCS = re.compile(r"^(research/|\.claude/|docs/|LICENSE)|\.md$")
# except the docs the checks read. first_time plays the manual's chapters.
GATED = ("docs/LEDGER.md", "docs/CONTROLS.md", "docs/KEYMAP.md", "docs/keymap.html", "docs/SCREENS.md", "docs/INSTALL.txt", "docs/VERSION.txt", "web/manual/manual.md")

GATE = ["gate-1", "gate-2"]  # what a pull request waits for, on two machines
SOUNDS = ["content/engines", "content/kits", "content/packs"]  # and every sound measured, on a third
# every job runs again when CI itself changes
CI = [".github/workflows/ci.yml", "tools/ci_changes.py", "tools/ci_apt.sh"]
# What each costly job builds or reads. "!" drops a path under an earlier entry.
JOBS = {
    "arm": ["firmware", "docs/LEDGER.md", "tools/mem_ratchet.py", "tools/mem_owners.py", "tools/qemu_kernels.py", "tools/itcm_cover.py", "tools/boot_check.py", "tools/boot_hardware.py", "tools/stack_check.py", "tools/sample_room.py", "tools/pack_image.py", "tools/squeeze.cpp", "tools/staged_build.sh", "tools/gen_itcm.py", "tools/slice_report.py", "tests/qemu",
            # main watches what a song costs (tools/board_cost.py --watch)
            "tools/board_cost.py", "content/kits/card.json", "content/kits/factory.json", "content/deck/cards.json", "content/phrases/factory.json", "content/engines/presets.json"],
    "web": ["web", "firmware/src", "!firmware/src/board", "!firmware/src/codec",
             "!firmware/src/main.cpp", "!firmware/src/board.cpp", "firmware/dsp",
             "tests/CMakeLists.txt", "tests/share_reach.py", "tests/app", "tests/midi", "tests/play", "content", "tools/prs.py", "tools/bake_banks.cpp", "tools/ci_emsdk.sh",
             "tools/card_files.py", "tools/card_kits.py", "tools/starters.py", "tools/engine_presets.py", "tools/phrase_level.py", "tools/phrases.py",
             "tools/kept.py", "tools/sound_places.py", "tests/engines", "tests/kernels.cmake", "tests/core", "tests/worlds"],
}
# a preset counts with the kits that play it
COSTS = {"starters": ["content/deck/cards.json", "content/kits/factory.json", "content/kits/card.json", "content/phrases/factory.json"],
         "kits": ["content/kits/card.json", "content/engines/presets.json"]}
# the page, its engine, how they are built, or the song the page opens on
WEB_EDITED = [CI[0], "tools/ci_emsdk.sh", "web/test", "web/www", "web/src", "web/CMakeLists.txt", "tests/play/CMakeLists.txt", "tests/kernels.cmake", "firmware/src/sources.cmake", "firmware/src/app/DemoSet.cpp"]


def docs_only(path):
    return bool(DOCS.search(path)) and path not in GATED


def under(path, folders):
    return any(path == f or path.startswith(f + "/") for f in folders)


def touches(path, spec):
    return under(path, [s for s in spec if s[0] != "!"]) and not under(path, [s[1:] for s in spec if s[0] == "!"]) and (not path.endswith(".md") or path in spec)


def needs(event, changed):
    if event not in ("pull_request", "push"):
        return {"parts": GATE + ["rest"], "arm": True, "costs": [], "web": True}
    pr = event == "pull_request"
    out = {"parts": [] if all(map(docs_only, changed)) else GATE if pr else GATE + ["rest"]}
    out.update({job: any(touches(f, spec + CI) for f in changed) for job, spec in JOBS.items()})
    out["costs"] = [part for part, files in COSTS.items() if pr and any(under(f, files) for f in changed)]
    if pr:
        if any(under(f, SOUNDS) for f in changed):
            out["parts"] = GATE + ["measure"]
        out["web"] = any(under(f, WEB_EDITED) for f in changed)
    return out


def self_test():
    none = {"parts": [], "arm": False, "costs": [], "web": False}
    assert needs("push", ["docs/NOTES.md", "tools/README.md", "firmware/README.md"]) == none
    assert needs("pull_request", ["docs/LEDGER.md"]) == {"parts": GATE, "arm": True, "costs": [], "web": False}
    assert needs("pull_request", ["docs/INSTALL.txt"])["parts"] == GATE and needs("pull_request", ["content/engines/presets.json"])["costs"] == ["kits"]
    assert needs("pull_request", ["content/kits/card.json"])["parts"] == GATE + ["measure"]
    assert needs("pull_request", ["content/deck/cards.json"])["costs"] == ["starters"] and needs("push", ["content/kits/card.json"])["arm"] and needs("push", ["content/kits/card.json"])["costs"] == []
    assert needs("pull_request", ["web/manual/manual.md"])["parts"] == GATE
    assert needs("pull_request", ["firmware/src/app/Ui.cpp"]) == {"parts": GATE, "arm": True, "costs": [], "web": False}
    assert needs("push", ["firmware/src/app/Ui.cpp"]) == {"parts": GATE + ["rest"], "arm": True, "costs": [], "web": True}
    assert needs("push", ["firmware/src/board.cpp"])["web"] is False and needs("pull_request", ["web/www/index.html"])["web"]
    assert needs("push", [CI[0]]) == needs("schedule", []) == {"parts": GATE + ["rest"], "arm": True, "costs": [], "web": True}
    print("ci_changes self-test: ok")


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    if argv == ["--self-test"]:
        return self_test()
    changed = subprocess.run(["git", "diff", "--name-only", "--no-renames", "-z", "HEAD^1", "HEAD"], check=True, capture_output=True, text=True).stdout.split("\0")[:-1]
    for k, v in needs(argv[0], changed).items():
        print(f"{k}={json.dumps(v)}")


if __name__ == "__main__":
    main(sys.argv[1:])
