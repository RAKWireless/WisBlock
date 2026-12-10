#!/usr/bin/env python3
"""List all examples of RAKWireless/WisBlock as a nested Markdown list.

An "example" is any folder that directly contains an .ino file, or a
PlatformIO project (platformio.ini).

  python3 list_examples.py                      # read from GitHub, print
  python3 list_examples.py -o EXAMPLES.md       # write to a file
  python3 list_examples.py --local ./WisBlock   # scan the files in a local clone
  python3 list_examples.py --absolute           # full https:// links

Needs git and Python 3.8+. No third-party packages.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from urllib.parse import quote

REPO, BRANCH, ROOT = "RAKWireless/WisBlock", "master", "examples"

# Friendly names for category folders; anything not listed uses the folder name.
TITLES = {
    "examples": "Examples",
    "examples/common": "Common for all WisBlock Cores",
    "examples/common/sensors": "Slot A - D Modules",
    "examples/common/IO": "IO Slot Modules",
    "examples/common/communications": "Communications",
}

SKIP = {"IDE-Patches", "rakwireless"}   # IDE patches and board definitions
FIRST = ["common", "sensors", "IO"]     # same order as the README


def sort_key(name):
    """README order first, then natural sort (RAK1901 before RAK12002)."""
    rank = FIRST.index(name) if name in FIRST else len(FIRST)
    digits = [int(t) if t.isdigit() else t for t in re.split(r"(\d+)", name.lower())]
    return rank, digits


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True,
                          text=True, encoding="utf-8").stdout


def disk_files(repo_dir):
    """Files under examples/ as they are on disk, committed or not."""
    top = os.path.join(repo_dir, ROOT)
    if not os.path.isdir(top):
        sys.exit(f"No '{ROOT}' folder in {repo_dir}")
    files = []
    for folder, subfolders, names in os.walk(top):
        # don't descend into .pio, .git etc.: downloaded libraries have examples too
        subfolders[:] = [d for d in subfolders if not d.startswith(".")]
        rel = Path(folder).relative_to(repo_dir).as_posix()
        files += [f"{rel}/{n}" for n in names]
    return files


def github_files():
    """Clone just the file tree (no file contents, no checkout), then list it."""
    with tempfile.TemporaryDirectory() as tmp:
        git("clone", "--quiet", "--depth", "1", "--filter=blob:none", "--no-checkout",
            "--branch", BRANCH, f"https://github.com/{REPO}.git", tmp)
        return git("-C", tmp, "-c", "core.quotePath=false",
                   "ls-tree", "-r", "--name-only", "HEAD", ROOT).splitlines()


def build_tree(files):
    """Nested dict of only those folders that lead to an example."""
    tree = {}
    for f in files:
        parts = f.split("/")
        name = parts[-1].lower()
        if parts[0] != ROOT or not (name.endswith(".ino") or name == "platformio.ini"):
            continue
        folders = parts[:-1]
        if SKIP.intersection(folders):
            continue
        # PlatformIO keeps sources in src/: the example is the parent folder
        if folders[-1] == "src":
            folders = folders[:-1]
        node = tree
        for folder in folders:
            node = node.setdefault(folder, {})
    return tree


def render(node, prefix, base_url, depth=0):
    lines = []
    for name in sorted(node, key=sort_key):
        path = f"{prefix}/{name}" if prefix else name
        title = TITLES.get(path, name)
        lines.append(f"{'    ' * depth}- [{title}]({base_url}/{quote(path)}/)")
        lines += render(node[name], path, base_url, depth + 1)
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--local", metavar="DIR", help="path to a local clone")
    ap.add_argument("--absolute", action="store_true", help="use full GitHub URLs")
    ap.add_argument("-o", "--output", help="output file (default: stdout)")
    args = ap.parse_args()

    files = disk_files(args.local) if args.local else github_files()
    base_url = f"https://github.com/{REPO}/tree/{BRANCH}" if args.absolute else ""
    text = "### Examples\n\n" + "\n".join(render(build_tree(files), "", base_url)) + "\n"

    if args.output:
        Path(args.output).write_text(text, encoding="utf-8")
    else:
        print(text, end="")


if __name__ == "__main__":
    main()