#!/usr/bin/env python3
"""Make playlists for the player out of the folders on its SD card.

Put the card in a computer and point this at a folder on it:

    make_playlists.py /media/SD/Music                   one playlist, "Music"
    make_playlists.py /media/SD/Music --per-subfolder   one for each folder in it

The .m3u files go into the card's Playlist folder. On the player, take them in
with Music > Playlists > Import. The player can also do this by itself: More >
File explorer, the three dots beside a folder.

Entries are written relative to the Playlist folder, so they work wherever the
card is mounted. Run it again after adding music; it overwrites its own files
and leaves any other playlist alone unless --force is given.
"""

import argparse
import os
import re
import sys
from pathlib import Path

# The same list as playlist_is_playable_file() in src/system/playback/playlist.c.
EXTENSIONS = {".wav", ".mp3", ".flac", ".ogg", ".m4b", ".m4a", ".alac", ".aac", ".dsf", ".dff",
              ".aif", ".aiff", ".aifc", ".caf", ".opus", ".wv", ".ape"}
JUNK = {"__macosx", "$recycle.bin", "system volume information"}
HEADER = "#EXTM3U\n#[Sonix Playlist]\n"
MADE_BY = "#made by make_playlists.py\n"
IMPORT_LIMIT = 5000  # IMPORT_MAX_ENTRIES in src/system/library/playlists.c


def natural(path):
    """Sorts 2 before 10."""
    return [(0, int(p), "") if p.isdecimal() else (1, 0, p) for p in re.split(r"(\d+)", path.name.casefold()) if p]


def listing(folder):
    """The folders and tracks lying in `folder`, each in order."""
    dirs, tracks = [], []
    try:
        entries = sorted(folder.iterdir(), key=natural)
    except OSError as error:
        print(f"skipped {folder}: {error.strerror}", file=sys.stderr)
        return dirs, tracks
    for entry in entries:
        if entry.name.startswith(".") or entry.name.casefold() in JUNK:
            continue
        if entry.is_dir():
            if not entry.is_symlink():  # a link can lead back up
                dirs.append(entry)
        elif entry.suffix.lower() in EXTENSIONS:
            tracks.append(entry)
    return dirs, tracks


def walk(folder):
    """Every track under `folder`, in the player's order: subfolders first."""
    dirs, tracks = listing(folder)
    return [t for d in dirs for t in walk(d)] + tracks


def card_root(folder):
    """The top of the filesystem `folder` is on."""
    while not os.path.ismount(folder) and folder != folder.parent:
        folder = folder.parent
    return folder


def write(out_dir, name, tracks, force):
    name = re.sub(r'[\\/:*?"<>|]', "_", name).strip(" .") or "Playlist"
    while len(name.encode()) > 180:  # the player takes names up to 200 bytes
        name = name[:-1]
    target = out_dir / f"{name}.m3u"
    if target.exists() and not force and MADE_BY not in target.read_text("utf-8", "replace"):
        print(f"kept    {target.name}: not made by this script (--force replaces it)", file=sys.stderr)
        return False
    lines = [os.path.relpath(t, out_dir).replace(os.sep, "/") for t in tracks]
    temp = target.with_suffix(".m3u.tmp")
    temp.write_text(HEADER + MADE_BY + "".join(f"{line}\n" for line in lines), "utf-8", newline="\n")
    temp.replace(target)
    print(f"wrote   {target.name}: {len(tracks)} tracks")
    if len(tracks) > IMPORT_LIMIT:
        print(f"        the player imports only the first {IMPORT_LIMIT}", file=sys.stderr)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path, help="the main folder, on the card")
    parser.add_argument("-s", "--per-subfolder", action="store_true",
                        help="one playlist for each folder inside it, and one for tracks lying loose in it")
    parser.add_argument("-n", "--name", help="name of the single playlist (default: the folder's)")
    parser.add_argument("--card", type=Path, help="top of the card (default: worked out from the folder)")
    parser.add_argument("--force", action="store_true", help="replace playlists this script did not make")
    args = parser.parse_args()

    folder = args.folder.resolve()
    if not folder.is_dir():
        parser.error(f"{args.folder} is not a folder")
    if args.name and args.per_subfolder:
        parser.error("--name is for a single playlist")
    root = args.card.resolve() if args.card else card_root(folder)
    if folder != root and root not in folder.parents:
        parser.error(f"{folder} is not on the card {root}")
    if not args.card and root == Path(root.anchor):
        parser.error("cannot tell where the card starts; give it with --card")

    if args.per_subfolder:
        dirs, loose = listing(folder)
        taken = {d.name.casefold() for d in dirs}
        own = folder.name + (" 2" if folder.name.casefold() in taken else "")
        jobs = [(d.name, walk(d)) for d in dirs] + [(own, loose)]
    else:
        jobs = [(args.name or folder.name or "All music", walk(folder))]
    jobs = [(name, tracks) for name, tracks in jobs if tracks]
    if not jobs:
        print("no music found", file=sys.stderr)
        return 1

    out_dir = root / "Playlist"
    out_dir.mkdir(exist_ok=True)
    results = [write(out_dir, name, tracks, args.force) for name, tracks in jobs]
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
