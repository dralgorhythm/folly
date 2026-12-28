#!/usr/bin/env python3
"""Films the site's lessons and demos: every script in web/film, played on the instrument by tests/build/film_lessons (web/film/film.cpp says what a script can order).
For each it writes web/www/film/NAME.mp4 (screen and sound), NAME.avif (one picture of it, shown until it plays) and NAME.json (its steps, and every key,
knob and light). A script called sound-NAME makes only NAME's sound, sound-NAME.mp3; page-NAME is a screen the page runs by itself, so it is packed
smaller, and page-NAME-quiet.mp4 is the same without sound and smaller still (AV1), for a browser that plays it. They are not in git: the release makes them, so they always show the
instrument it ships. The start page (web/tools/make_start_page.mjs) uses those it finds.

    python3 web/tools/film.py [NAME ...]     film them all, or these (needs ffmpeg with libx264, libsvtav1 and libaom)
    python3 web/tools/film.py --check        play every script and film nothing: does each still work, and is its lesson as it was written? (ctest: films)
    python3 web/tools/film.py --lessons      write the lessons that are played along with on the panel's page (LESSONS), from the same scripts
    --tool PATH                              the filming tool, if it is not tests/build/film_lessons"""
import concurrent.futures, json, os, pathlib, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DATA, SCRIPTS, OUT = f"{ROOT}/web/www/data", f"{ROOT}/web/film", f"{ROOT}/web/www/film"
LESSONS = {"play-it": f"{ROOT}/web/www/lesson-play-it.json"}   # in git: the page needs them, and the panel's page is there without films (web/www/app-lesson.js)
STILL = 0.6   # how far in the picture is taken: every lesson and world is in full swing by then


def check(tool, name, write=False):
    lesson = LESSONS.get(name)
    r = subprocess.run([tool, DATA, f"{SCRIPTS}/{name}.film", *(["--lesson"] if lesson else [])], capture_output=True, text=True)
    if r.returncode:
        return r.stderr.strip() or f"stopped with {r.returncode}"
    if write:
        pathlib.Path(lesson).write_text(r.stdout, encoding="utf-8")
    elif lesson and pathlib.Path(lesson).read_text(encoding="utf-8") != r.stdout:
        return f"{os.path.relpath(lesson, ROOT)} is not what the script does now: python3 web/tools/film.py --lessons"
    return ""


def teach(tool, name):
    return check(tool, name, True)


def film(tool, name):
    # packed as a drawn screen that mostly stands still: a whole picture every 10 s is enough (nothing seeks in a film but to its start), and it is half the size
    with tempfile.TemporaryDirectory() as tmp:
        picture = f"{tmp}/picture.mp4"
        quiet = ["-c:v", "libsvtav1", "-preset", "5", "-crf", "48", "-pix_fmt", "yuv420p", "-g", "300", "-movflags", "+faststart", f"{OUT}/{name}-quiet.mp4"]
        play = subprocess.Popen([tool, DATA, f"{SCRIPTS}/{name}.film", f"{tmp}/sound.wav", f"{OUT}/{name}.json"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=False)
        see = subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "960x540", "-r", "30", "-i", "-",
                              "-c:v", "libx264", "-preset", "slower", "-tune", "animation", "-crf", "27" if name.startswith("page-") else "21", "-pix_fmt", "yuv420p", "-g", "300", picture, *(quiet if name.startswith("page-") else [])], stdin=play.stdout, capture_output=True, text=True)
        said = play.stderr.read().decode()
        if play.wait() or see.returncode:
            return (said + see.stderr).strip()
        both = subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", picture, "-i", f"{tmp}/sound.wav", "-c:v", "copy", "-c:a", "aac", "-b:a", "160k",
                               "-movflags", "+faststart", "-shortest", f"{OUT}/{name}.mp4"], capture_output=True, text=True)
        still = subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", f"{shown(f'{OUT}/{name}.json') * STILL:.2f}", "-i", f"{OUT}/{name}.mp4", "-frames:v", "1", "-pix_fmt", "yuv420p", "-c:v", "libaom-av1", "-still-picture", "1", "-crf", "26", "-cpu-used", "4", f"{OUT}/{name}.avif"],
                               capture_output=True, text=True)
        return (both.stderr + still.stderr).strip()


def shown(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)["seconds"]


def record(tool, name):
    """The sound alone: levelled, because one engine's kick and another's pad are tapped one after the other."""
    with tempfile.TemporaryDirectory() as tmp:
        play = subprocess.run([tool, DATA, f"{SCRIPTS}/{name}.film", f"{tmp}/sound.wav", f"{tmp}/steps.json"], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        if play.returncode:
            return play.stderr.strip()
        end = shown(f"{tmp}/steps.json") - 0.3
        return subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", f"{tmp}/sound.wav", "-af", f"loudnorm=I=-18:TP=-2,afade=t=out:st={end:.2f}:d=0.3", "-ar", "44100", "-b:a", "128k", f"{OUT}/{name}.mp3"],
                              capture_output=True, text=True).stderr.strip()


def main(args):
    tool = f"{ROOT}/tests/build/film_lessons"
    if "--tool" in args:
        at = args.index("--tool")
        tool = args[at + 1]
        del args[at:at + 2]
    checking, lessons = "--check" in args, "--lessons" in args
    names = [a for a in args if not a.startswith("--")] or sorted(LESSONS if lessons else (f[:-5] for f in os.listdir(SCRIPTS) if f.endswith(".film")))
    if not os.path.exists(tool):
        sys.exit(f"FAILED: no {tool}: ninja -C tests/build film_lessons")
    subprocess.run([sys.executable, f"{ROOT}/web/tools/make_data.py"], check=True, stdout=subprocess.DEVNULL)   # the sounds, as the page has them
    if not checking and not lessons:
        can = subprocess.run(["ffmpeg", "-hide_banner", "-encoders"], capture_output=True, text=True).stdout.split()
        if missing := [e for e in ("libx264", "libsvtav1", "libaom-av1") if e not in can]:
            sys.exit(f"FAILED: this ffmpeg cannot write {', '.join(missing)}: ffmpeg -encoders lists what it has")
    os.makedirs(OUT, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        wrong = {n: w for n, w in zip(names, pool.map(lambda n: (check if checking else teach if lessons else record if n.startswith("sound-") else film)(tool, n), names)) if w}
    for n, w in wrong.items():
        print(f"FAILED: web/film/{n}.film: {w}")
    print(f"films: {len(names) - len(wrong)} of {len(names)} {'still work' if checking else 'written as lessons' if lessons else 'made in web/www/film'}")
    return bool(wrong)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
