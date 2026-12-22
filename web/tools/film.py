#!/usr/bin/env python3
"""Films the site's lessons and demos: every script in web/film, played on the instrument by tests/build/film_lessons (web/film/film.cpp says what a script can order).
For each it writes web/www/film/NAME.mp4 (screen and sound) and NAME.json (its steps, and every key, knob and light, for the page to draw the panel
around the picture). They are not in git: the release makes them, so they always show the instrument it ships.

    python3 web/tools/film.py [NAME ...]     film them all, or these (needs ffmpeg)
    python3 web/tools/film.py --check        play every script and film nothing: does each still work? (ctest: films)
    --tool PATH                              the filming tool, if it is not tests/build/film_lessons"""
import concurrent.futures, os, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DATA, SCRIPTS, OUT = f"{ROOT}/web/www/data", f"{ROOT}/web/film", f"{ROOT}/web/www/film"


def check(tool, name):
    r = subprocess.run([tool, DATA, f"{SCRIPTS}/{name}.film"], capture_output=True, text=True)
    return "" if r.returncode == 0 else r.stderr.strip() or f"stopped with {r.returncode}"


def film(tool, name):
    with tempfile.TemporaryDirectory() as tmp:
        picture = f"{tmp}/picture.mp4"
        play = subprocess.Popen([tool, DATA, f"{SCRIPTS}/{name}.film", f"{tmp}/sound.wav", f"{OUT}/{name}.json"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=False)
        see = subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "960x540", "-r", "30", "-i", "-",
                              "-c:v", "libx264", "-preset", "fast", "-crf", "20", "-pix_fmt", "yuv420p", "-g", "60", picture], stdin=play.stdout, capture_output=True, text=True)
        said = play.stderr.read().decode()
        if play.wait() or see.returncode:
            return (said + see.stderr).strip()
        both = subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", picture, "-i", f"{tmp}/sound.wav", "-c:v", "copy", "-c:a", "aac", "-b:a", "160k",
                               "-movflags", "+faststart", "-shortest", f"{OUT}/{name}.mp4"], capture_output=True, text=True)
        return both.stderr.strip()


def main(args):
    tool = f"{ROOT}/tests/build/film_lessons"
    if "--tool" in args:
        at = args.index("--tool")
        tool = args[at + 1]
        del args[at:at + 2]
    checking = "--check" in args
    names = [a for a in args if a != "--check"] or sorted(f[:-5] for f in os.listdir(SCRIPTS) if f.endswith(".film"))
    if not os.path.exists(tool):
        sys.exit(f"FAILED: no {tool}: ninja -C tests/build film_lessons")
    subprocess.run([sys.executable, f"{ROOT}/web/tools/make_data.py"], check=True, stdout=subprocess.DEVNULL)   # the sounds, as the page has them
    os.makedirs(OUT, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        wrong = {n: w for n, w in zip(names, pool.map(lambda n: (check if checking else film)(tool, n), names)) if w}
    for n, w in wrong.items():
        print(f"FAILED: web/film/{n}.film: {w}")
    print(f"films: {len(names) - len(wrong)} of {len(names)} {'still work' if checking else 'made in web/www/film'}")
    return bool(wrong)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
