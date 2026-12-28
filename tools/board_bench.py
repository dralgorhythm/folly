#!/usr/bin/env python3
"""What each library preset costs on the board, in % of an audio block. About 5 seconds a preset.

    board_bench.py OUT.json [--ids 10,11,300-310] [--note 57] [--hold 3.0] [--voices N]

Loads each preset (default: all in content/*/*.PRS) into part A and adds the notes of a chord one at a time, from --note
up to the preset's voices or --voices N. Each is held --hold seconds: longer than one, as the numbers are averages over
the last second. No note is added past ABORT_PCT. Records the part's and the effects' load; `perVoicePct` = (part load -
the part's fixed share) / voices sounding; `stepPct` = the median rise per added note, steadier from four notes up. The
degrade governor is off while it runs. The board connection: tools/board_script.py.
"""
import glob, json, os, statistics, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import board_script as bs
import prs

ROOT = os.path.abspath(os.path.join(HERE, ".."))
PART_FIXED_PCT = 5.8  # the part's share with no voice sounding


def library():
    out = {}
    for f in glob.glob(os.path.join(ROOT, "content/*/*.PRS")):
        r = prs.decode(open(f, "rb").read())
        out[r["id"]] = (r["name"], r["voices"])
    return out


def ids_arg(text, lib):
    ids = []
    for part in text.split(","):
        a, _, b = part.partition("-")
        ids += range(int(a), int(b or a) + 1)
    return [i for i in ids if i in lib]


ABORT_PCT = 85.0  # of the block, part plus effects: with the governor off, more would starve the main loop


def measure(bd, pid, name, voices, note, hold, silent=12.0, force=0):
    """Loads the preset, then adds one note at a time and reads the part's load after each."""
    for attempt in range(3):  # the load reads the card: check that the part holds the preset, else ask again
        bd.send(bs.EV["preset"], 0, pid)
        time.sleep(1.0)
        s0 = bd.status()
        if s0["partPreset"][0] == pid:
            break
    else:
        raise bs.Fail("preset %d did not load (part A holds %d)" % (pid, s0["partPreset"][0]))
    if force:
        bd.send(bs.EV["voices"], 0, force)
        time.sleep(0.4)
        s0 = bd.status()
    cfg = max(1, s0["cfgVoices"][0])
    chord = [note + k * 3 + (k // 2) for k in range(cfg)]  # a stack of minor and major thirds
    loads, fx, sounding, on = [], 0.0, 0, 0.0
    held = []
    try:
        for n in chord:
            before = bd.status()
            bd.send(bs.EV["note"], n, 100)
            held.append(n)
            time.sleep(hold)
            s = bd.status()
            # A preset whose wavetable bank is still loading plays silence: wait for it, up to ~10 s.
            for _ in range(7 if not loads else 0):
                if s["partLoad"][0] >= silent:
                    break
                bd.send(bs.EV["note"], n, 0)
                time.sleep(1.2)
                bd.send(bs.EV["note"], n, 100)
                time.sleep(hold)
                s = bd.status()
            loads.append(s["partLoad"][0])
            fx, sounding = s["fxLoad"], s["voices"][0]
            starts = s["starts"] - before["starts"]
            if starts:
                on = (s["startOnSumKc"] - before["startOnSumKc"]) / starts
            if s["partLoad"][0] + s["fxLoad"] + s["samplerLoad"] >= ABORT_PCT:
                break
    finally:
        for n in held:
            bd.send(bs.EV["note"], n, 0)
        time.sleep(0.5)
        # Let the tails die away, or the next preset starts on a loaded board.
        for _ in range(12):
            try:
                if bd.status()["loadAvg"] < 8.0 and bd.status()["load"] < 12.0:
                    break
            except bs.Fail:
                break
            time.sleep(0.7)
    # The slope between the first and the last count, or a single voice less the part's fixed share.
    per = (loads[-1] - loads[0]) / (len(loads) - 1) if len(loads) > 1 else loads[0] - PART_FIXED_PCT
    step = statistics.median(loads[k + 1] - loads[k] for k in range(len(loads) - 1)) if len(loads) > 1 else None
    return dict(id=pid, name=name, recommendedVoices=voices, configuredVoices=cfg, notesPlayed=len(loads), soundingVoices=sounding, loadByVoices=loads,
                perVoicePct=per, stepPct=step, fxLoadPct=fx, noteOnKcycles=on, stoppedAtLimit=loads[-1] + fx >= ABORT_PCT)


def main(argv):
    args = argv[1:]
    if not args or args[0].startswith("-"):
        print(__doc__); return 2
    out_path, note, hold, ids, force = args[0], 57, 2.3, None, 0
    lib = library()
    i = 1
    while i < len(args):
        if args[i] == "--ids": ids = ids_arg(args[i + 1], lib); i += 2
        elif args[i] == "--note": note = int(args[i + 1]); i += 2
        elif args[i] == "--hold": hold = float(args[i + 1]); i += 2
        elif args[i] == "--voices": force = int(args[i + 1]); i += 2
        else: print(__doc__); return 2
    ids = ids or sorted(lib)
    elf = os.path.join(ROOT, "firmware/build/dboy_cathode.elf")
    setup = ("governor off", "solo A")
    bd = bs.Board(elf)
    results = []
    try:
        for n in setup:
            bs.run_line(bd, n, 0, ".")
        for k, pid in enumerate(ids):
            name, voices = lib[pid]
            r = None
            for attempt in (1, 2):
                try:
                    # 1.2: the share that says a part is sounding
                    r = measure(bd, pid, name, voices, note, hold, 1.2, force)
                    break
                except bs.Fail as e:  # the board stalled: reset it and try this preset once more
                    print("   %d: %s -> resetting" % (pid, e), flush=True)
                    bd.reset()
                    for n in setup:
                        bs.run_line(bd, n, 0, ".")
            if r is None:
                r = dict(id=pid, name=name, recommendedVoices=voices, error="the board stalled twice")
            results.append(r)
            if "error" in r:
                print("%3d/%d  %4d %-26s %s" % (k + 1, len(ids), pid, name[:26], r["error"]), flush=True)
            else:
                print("%3d/%d  %4d %-26s cfg %d  load by voices %s  fx %4.1f%%  a voice ~%4.1f%%  noteOn %3.0f kc" % (k + 1, len(ids), pid, name[:26], r["configuredVoices"],
                      "/".join("%.0f" % x for x in r["loadByVoices"]), r["fxLoadPct"], r["perVoicePct"], r["noteOnKcycles"]), flush=True)
            json.dump(dict(note=note, hold=hold, results=results), open(out_path, "w"), indent=1)
        bs.run_line(bd, "governor on", 0, ".")
        return 0
    except bs.Fail as e:
        print("board_bench: " + str(e), file=sys.stderr)
        return 1
    finally:
        try:  # leave the board as a player would have it
            bd.problem = None
            bd.send(bs.EV["governor"], 0, 1)
            bd.send(bs.EV["solo"], 255)
        except Exception:
            pass
        bd.ocd.close()


if __name__ == "__main__":
    sys.exit(main(sys.argv))
