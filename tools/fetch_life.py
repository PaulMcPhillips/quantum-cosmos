"""Fetches the outlines of the life-forms for the scene "Evolution" again.

The file data/evolution/pictures.txt holds one line for each picture, with its number at PhyloPic (a "uuid"). This
script downloads each picture and makes it smaller. The program itself does not need this script, because the
finished pictures are in the folder data/evolution/pictures.

Needs: Python 3.9 and ffmpeg. Use:  python tools/fetch_life.py NEW_FOLDER
"""
import json
import pathlib
import subprocess
import sys
import time
import urllib.request

LONGEST = 440  # pixels of the longest side
ROOT = pathlib.Path(__file__).resolve().parent.parent
API = "https://api.phylopic.org/images/"


def read(url: str) -> bytes:
    """Gets one file. The name of the client is general: it tells nothing about the user."""
    request = urllib.request.Request(url, headers={"User-Agent": "silhouette-fetch/1.0"})
    with urllib.request.urlopen(request, timeout=60) as answer:
        return answer.read()


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for line in (ROOT / "data/evolution/pictures.txt").read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        name, _, _, _, number = line.split("|")[:5]
        target = out / f"{name}.png"
        if target.exists():  # a second run goes on where the first one stopped
            continue
        # The description of the picture lists its files. Take the largest one with pixels.
        files = json.loads(read(API + number))["_links"]["rasterFiles"]
        best = max(files, key=lambda f: int(f["sizes"].split("x")[0]))
        # ffmpeg reads the picture from its input, makes it smaller, and keeps grey and opacity.
        subprocess.run(
            ["ffmpeg", "-v", "error", "-y", "-i", "-", "-vf",
             f"scale={LONGEST}:{LONGEST}:force_original_aspect_ratio=decrease:flags=area,format=ya8", str(target)],
            input=read(best["href"]), check=True)
        print(name)
        time.sleep(.2)  # do not load the free service too much


if __name__ == "__main__":
    main()
