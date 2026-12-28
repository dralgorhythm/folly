#!/usr/bin/env python3
"""Films the site's demos and writes its lessons: every script in web/film, played by tests/build/film_lessons.

    python3 web/tools/film.py [NAME ...]     film all but the lessons, or these (needs ffmpeg with libx264, libsvtav1 and libaom)
    python3 web/tools/film.py --check        play every script and film nothing: each still works, its lesson is as
                                             written
    python3 web/tools/film.py --lessons      write web/www/lessons.json: the lessons played along with on the panel's
                                             page, in the order of LESSONS
    --tool PATH                              the filming tool, if it is not tests/build/film_lessons

Writes to web/www/film, not in git (the release makes them):
    NAME.mp4, NAME.avif, NAME.json   screen and sound; a still, shown until it plays; its steps, and every key, knob,
                                     light
    sound-NAME                       the script makes only a sound, sound-NAME.mp3
    page-NAME                        a screen the page runs by itself, packed smaller; page-NAME-quiet.mp4: no sound
                                     (AV1)
"""
import concurrent.futures, json, os, pathlib, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DATA, SCRIPTS, OUT = f"{ROOT}/web/www/data", f"{ROOT}/web/film", f"{ROOT}/web/www/film"
LESSONS = ["play-it", "make-a-beat", "find-a-sound", "give-a-lane-to-a-world", "play-the-band", "break-and-build", "an-effect-that-moves", "find-its-place",
           "throw-an-echo", "play-a-card", "change-songs"]
TAUGHT = f"{ROOT}/web/www/lessons.json"  # in git: the panel's page needs them, also without films (web/www/app-lesson.js)
STILL = 0.6  # how far in the still is taken


def play(tool, name):
    """What went wrong, and the lesson the script is, if it is one."""
    r = subprocess.run([tool, DATA, f"{SCRIPTS}/{name}.film", *(["--lesson"] if name in LESSONS else [])], capture_output=True, text=True)
    if r.returncode:
        return r.stderr.strip() or f"stopped with {r.returncode}", ""
    return "", r.stdout.replace("{", f'{{"name":"{name}",', 1).strip()


def check(tool, name):
    wrong, lesson = play(tool, name)
    if lesson and not wrong and lesson not in pathlib.Path(TAUGHT).read_text(encoding="utf-8"):
        return f"{os.path.relpath(TAUGHT, ROOT)} is not what the script does now: python3 web/tools/film.py --lessons"
    return wrong


def teach(tool):
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        played = list(pool.map(lambda n: play(tool, n), LESSONS))
    for name, (wrong, _) in zip(LESSONS, played):
        if wrong:
            print(f"FAILED: web/film/{name}.film: {wrong}")
    if any(wrong for wrong, _ in played):
        return True
    pathlib.Path(TAUGHT).write_text("[\n" + ",\n".join(lesson for _, lesson in played) + "\n]\n", encoding="utf-8")
    print(f"films: {len(LESSONS)} lessons written to {os.path.relpath(TAUGHT, ROOT)}")
    return False


def film(tool, name):
    # A drawn screen mostly stands still and nothing seeks in a film, so a whole picture every 10 s is enough.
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
    """The sound alone, levelled: a page plays several one after the other."""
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
    names = [a for a in args if not a.startswith("--")] or sorted(n for f in os.listdir(SCRIPTS) if f.endswith(".film") and ((n := f[:-5]) not in LESSONS or checking))
    if not os.path.exists(tool):
        sys.exit(f"FAILED: no {tool}: ninja -C tests/build film_lessons")
    # the sounds, as the page has them
    subprocess.run([sys.executable, f"{ROOT}/web/tools/make_data.py"], check=True, stdout=subprocess.DEVNULL)
    if lessons:
        return teach(tool)
    if not checking:
        can = subprocess.run(["ffmpeg", "-hide_banner", "-encoders"], capture_output=True, text=True).stdout.split()
        if missing := [e for e in ("libx264", "libsvtav1", "libaom-av1") if e not in can]:
            sys.exit(f"FAILED: this ffmpeg cannot write {', '.join(missing)}: ffmpeg -encoders lists what it has")
    os.makedirs(OUT, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        wrong = {n: w for n, w in zip(names, pool.map(lambda n: (check if checking else record if n.startswith("sound-") else film)(tool, n), names)) if w}
    for n, w in wrong.items():
        print(f"FAILED: web/film/{n}.film: {w}")
    print(f"films: {len(names) - len(wrong)} of {len(names)} {'still work' if checking else 'made in web/www/film'}")
    return bool(wrong)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
