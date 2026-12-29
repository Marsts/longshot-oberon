"""(2026-12-28, SF1, #63) Which source files of a folder are this version's: the ones its sources.txt names.

The builds compiled every .c file they found in host/. A release unzipped over the folder of an older one leaves the files that one had and
this one renamed or dropped (host/oot_state_tap.c and 13 more, up to 4.0.2): they were compiled with the rest, against headers that no longer
declare what they use, and the build failed. A folder with a sources.txt is built from the names in it alone. A source file there that it does
not name is left as it is, not compiled, and named once.

A new source file is added to its folder's sources.txt (one name a line, sorted; python3 recomp/source_files.py --write writes all three again).
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDERS = {"host": ".c", "host/ps5": ".c", "gpu/vk": ".cpp"}
LIST = "sources.txt"
_told = set()


def names(folder, ext, out=None):
    """The source files (their names, sorted) of a folder that has a sources.txt; every *<ext> in one that has none"""
    here = sorted(f for f in os.listdir(folder) if f.endswith(ext))
    path = os.path.join(folder, LIST)
    if not os.path.isfile(path):
        return here
    with open(path, encoding="utf-8") as f:
        want = sorted({n for n in (line.split("#", 1)[0].strip() for line in f) if n})
    shown = os.path.relpath(folder, ROOT).replace(os.sep, "/")
    missing = [n for n in want if n not in here]
    if missing:
        sys.exit("The source is not whole: %s has no %s. Unzip the release again, into a folder of its own." %
                 (shown, ", ".join(missing[:6]) + (" and %d more" % (len(missing) - 6) if len(missing) > 6 else "")))
    extra = [n for n in here if n not in want]
    if extra and shown not in _told:
        _told.add(shown)
        print("sources: %s: %d file%s of another version left alone, not built: %s" %
              (shown, len(extra), "" if len(extra) == 1 else "s", ", ".join(extra)), file=out or sys.stdout, flush=True)
    return want


def paths(folder, ext):
    """names(), with their folder"""
    return [os.path.join(folder, n) for n in names(folder, ext)]


def write():
    """The three lists made anew from the files that are there"""
    for folder, ext in FOLDERS.items():
        d = os.path.join(ROOT, *folder.split("/"))
        have = sorted(f for f in os.listdir(d) if f.endswith(ext))
        with open(os.path.join(d, LIST), "w", encoding="utf-8", newline="\n") as f:
            f.write("# The source files of %s/ this version builds (recomp/source_files.py). A new one is added here\n" % folder)
            f.writelines(n + "\n" for n in have)
        print("%s/%s: %d files" % (folder, LIST, len(have)))


if __name__ == "__main__":
    if sys.argv[1:] == ["--write"]:
        write()
    elif not sys.argv[1:]:
        for folder_, ext_ in FOLDERS.items():
            print("%s: %d files" % (folder_, len(names(os.path.join(ROOT, *folder_.split("/")), ext_))))
    else:
        sys.exit(__doc__)
