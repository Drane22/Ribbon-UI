#!/usr/bin/env python3
"""The start-up mark's boot-logo JPEGs (src/gui/shell/bootmark.c).

    python3 tools/make_boot_logos.py jpegs <path to bootlogo_frames>
        Writes the boot-logo JPEGs: frame 0 of the mark (the ghost of the
        wordmark) for every model, theme and accent. The
        firmware shows them before the player runs; the boot splash then
        writes the word over exactly that picture.

`make boot-logos` builds tools/bootlogo_frames and runs this.
"""

import os
import subprocess
import sys
import tempfile

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PLAYER = os.path.join(HERE, "..")
ASSETS = os.path.join(PLAYER, "..", "sonix-packer", "assets")
ACCENTS = ["blue", "orange", "yellow", "green", "purple", "pink"]  # theme.c's order
MODELS = (("R1", 800), ("R3PII", 720))


def write_jpegs(tool):
    with tempfile.TemporaryDirectory() as tmp:
        for model, height in MODELS:
            folder = os.path.join(ASSETS, model, "etc", "boot-logo")
            for theme, dark in (("dark", 1), ("light", 0)):
                for index, name in enumerate(ACCENTS):
                    ppm = os.path.join(tmp, "frame.ppm")
                    subprocess.run([tool, "480", str(height), str(dark), str(index), "0", ppm], check=True)
                    out = os.path.join(folder, f"{theme}-theme-{name}.jpeg")
                    with Image.open(ppm) as frame:
                        # Baseline JPEG with the default chroma subsampling, as the
                        # stock firmware's cmd_jpeg_display has always been given.
                        frame.convert("RGB").save(out, quality=94)
                    print("wrote", os.path.relpath(out, os.path.join(PLAYER, "..")))


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "jpegs":
        write_jpegs(sys.argv[2])
    else:
        sys.exit(__doc__)
