"""Movers as the content files write them (app/Mover.h): a kit's sounds (tools/card_kits.py, whose text says what each word means) and a preset's
(tools/engine_presets.py)."""
import os, re

POINTS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tests", "core", "ids", "points.ids")
WAVES = ("SINE", "TRIANGLE", "SAW", "SQUARE", "PLUCK", "RANDOM", "WANDER")   # audio/Waves.h
STARTS, FOLLOWS, TARGETS = ("SONG", "NOTE", "ONCE", "HOLD"), ("SMOOTH", "HIT", "BAR"), ("PITCH", "FILTER", "LEVEL", "PAN", "SEND A", "SEND B")
READINGS = ("TENSION", "PHASE", "SPREAD")   # what every World gives, in its order (worlds/*.cpp)
READS = {"BAR": 96, "BEAT": 97, "ENERGY": 98, "VEL": 104, "VALUE": 105, "WHEEL": 106, "TOUCH": 107}   # app/Mover.h; the first three are world zero's (docs/DESIGN.md)
LANES, LATER = 10, ("PUMP", "LOW CUT", "TILT", "WIDTH", "RESO")   # app/Mover.h MSRC_LANE (108) + the lane, core/Capacity.h kLanes; from MTGT_PUMP (74)
OF_SOUND = ("VEL", "VALUE", "WHEEL", "TOUCH")   # ... and app::ofSound: with the waves, what a preset may carry
MIX = ("FILTER", "RESO", "WIDTH", "LOW", "MID", "HIGH", "INTO REVERB", "PUMP")   # app/Mover.h MixTarget, from 160: the whole mix's
HANDS = ("WHEEL", "TOUCH")   # ... and what no song plays by itself
BAR_TICKS = 384   # core/Tick.h


def points():
    """{engine: its own targets, in order}: the listen points as tests/core/ids/points.ids holds them, each line its engine's next index."""
    out = {}
    for line in open(POINTS):
        if line.strip() and not line.startswith("#"):
            engine, index, name = re.fullmatch(r"(\w+)\.(\d+) (.+)", line.strip()).groups()
            own = out.setdefault(engine.upper(), [])
            if int(index) != len(own):
                raise ValueError("%s: %s's point %s is not its next" % (POINTS, engine, index))
            own.append(name.replace("_", " "))   # the list writes a space as _
    return out


def ticks_of(every):
    """"4 BARS", "1 BAR", "1/8", with T a third shorter or . half as long again -> ticks, or None."""
    m = re.fullmatch(r"(\d+) BARS?|1/(\d+)([T.]?)", str(every))
    if not m:
        return None
    t = int(m[1]) * BAR_TICKS if m[1] else BAR_TICKS / int(m[2]) * {"": 1, "T": 2 / 3, ".": 1.5}[m[3]]
    return int(t) if t == int(t) and BAR_TICKS / 32 <= t <= 8 * BAR_TICKS else None


def mover_of(m, engine, points):   # engine "MIX": one of the mix's
    """A mover as stored, app/Mover.h's nine numbers. ValueError: what is wrong with it."""
    odd = set(m) - {"wave", "every", "hz", "start", "skew", "phase", "fade", "from", "follow", "to", "depth"}
    if odd or ("wave" in m) == ("from" in m):
        raise ValueError("%r is not a mover's, or it has not one of wave and from" % sorted(odd))
    own = ["%s %s" % (engine, n) for n in points.get(engine, ())]
    mix = engine == "MIX"
    all_ = MIX if mix else TARGETS + LATER + tuple(own)
    if m.get("to") not in all_:
        raise ValueError("to is one of %s" % ", ".join(all_))
    if mix and (m.get("from") in OF_SOUND or m.get("start", "SONG") != "SONG" or m.get("follow") == "HIT"):
        raise ValueError("the mix has no hit and no keyboard of its own")
    if m["to"] == "PITCH" and engine == "STRING":
        raise ValueError("STRING does not bend: PITCH moves nothing there")
    to = 160 + MIX.index(m["to"]) if mix else own.index(m["to"]) if m["to"] in own else 74 + LATER.index(m["to"]) if m["to"] in LATER else 64 + TARGETS.index(m["to"])
    v = {k: m.get(k, 0) for k in ("depth", "skew", "phase", "fade")}
    for k, (lo, hi) in {"depth": (-1000, 1000), "skew": (-1000, 1000), "phase": (0, 999), "fade": (0, 10000)}.items():
        if type(v[k]) is not int or not lo <= v[k] <= hi:
            raise ValueError("%s is %d..%d" % (k, lo, hi))
    if not v["depth"]:
        raise ValueError("no depth: it moves nothing")
    if "wave" in m:
        rate = ticks_of(m["every"]) if "every" in m else -round(m.get("hz", 0) * 100)
        if m["wave"] not in WAVES or "follow" in m or not rate or rate < -4000 or ("every" in m) == ("hz" in m) or m.get("start", "SONG") not in STARTS:
            raise ValueError("a wave is one of %s, `every` up to 8 BARS or `hz` up to 40, start one of %s" % (", ".join(WAVES), ", ".join(STARTS)))
        return [1 + WAVES.index(m["wave"]), to, STARTS.index(m.get("start", "SONG")), 0, v["depth"], rate, v["skew"], v["phase"], v["fade"]]
    lane = re.fullmatch(r"LANE (\d+)", m["from"])
    if lane:   # that lane's hits: `every` is how long one takes to fall away
        fall = ticks_of(m.get("every", "1 BAR"))
        if not 1 <= int(lane[1]) <= LANES or not fall or set(m) & {"follow", "hz", "start", "skew", "phase"}:
            raise ValueError("a lane's hits: LANE 1 to %d, and `every`, how long each takes to fall away" % LANES)
        return [108 + int(lane[1]) - 1, to, 0, 0, v["depth"], fall, 0, 0, v["fade"]]
    world = re.fullmatch(r"WORLD ([AB]) (%s)" % "|".join(READINGS), m["from"])
    if not world and m["from"] not in READS or m.get("follow", "SMOOTH") not in FOLLOWS or set(m) & {"every", "hz", "start", "skew", "phase"} or (v["fade"] and m.get("follow", "SMOOTH") != "SMOOTH"):
        raise ValueError("from is WORLD A or B and TENSION, PHASE or SPREAD, LANE 1 to 10, or one of %s, follow one of %s" % (", ".join(READS), ", ".join(FOLLOWS)))
    return [32 + "AB".index(world[1]) * 8 + READINGS.index(world[2]) if world else READS[m["from"]], to, 0, FOLLOWS.index(m.get("follow", "SMOOTH")), v["depth"], 0, 0, 0, v["fade"]]
