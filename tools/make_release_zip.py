#!/usr/bin/env python3
"""Build a release ZIP whose bytes depend only on its inputs.

Files under version control are taken from the git object store
(the committed blob of HEAD), not from the working tree, so the
checkout's core.autocrlf setting cannot change them. Built binaries are
added from disk. Every entry gets the same timestamp (the commit time of
HEAD, or SOURCE_DATE_EPOCH), fixed attributes and a sorted position, and
the archive carries sha256sums.txt for its own contents.

Usage:
  make_release_zip.py --out X.zip \
      --git Resources/assets=assets \
      --git Resources/edgeviewer.ini=edgeviewer.ini.sample \
      --file path/EdgeViewer-x64.dll=EdgeViewer.wlx64 [--file ...] \
      [--text BUILDINFO.txt=path/to/buildinfo.txt]
"""
import argparse
import hashlib
import os
import subprocess
import sys
import time
import zipfile


def git(*args, binary=False):
    out = subprocess.run(["git", *args], check=True, stdout=subprocess.PIPE).stdout
    return out if binary else out.decode("utf-8")


def git_tree_files(src):
    """(path in repo, blob bytes) for a file or every file below a folder at HEAD."""
    listing = git("ls-tree", "-r", "-z", "HEAD", "--", src, binary=True)
    for record in filter(None, listing.split(b"\0")):
        meta, path = record.split(b"\t", 1)
        mode, kind, sha = meta.decode().split()
        if kind != "blob":
            continue
        if mode == "120000":
            sys.exit(f"refusing symlink in release: {path.decode()}")
        yield path.decode("utf-8"), git("cat-file", "blob", sha, binary=True)


def source_date():
    epoch = os.environ.get("SOURCE_DATE_EPOCH") or git("log", "-1", "--format=%ct").strip()
    t = time.gmtime(int(epoch))
    return max((t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec - t.tm_sec % 2),
               (1980, 1, 1, 0, 0, 0))


def split_map(item):
    src, sep, dest = item.partition("=")
    if not sep or not src:
        sys.exit(f"expected SRC=DEST, got {item!r}")
    return src.rstrip("/"), dest.strip("/")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--git", action="append", default=[], help="repo path (file or folder)=archive path")
    ap.add_argument("--file", action="append", default=[], help="file on disk=archive path")
    args = ap.parse_args()

    entries = {}
    for item in args.git:
        src, dest = split_map(item)
        found = False
        for path, data in git_tree_files(src):
            found = True
            rel = path[len(src):].lstrip("/")
            name = "/".join(p for p in (dest, rel) if p)
            entries[name] = data
        if not found:
            sys.exit(f"nothing committed at {src}")
    for item in args.file:
        src, dest = split_map(item)
        with open(src, "rb") as f:
            entries[dest] = f.read()

    sums = "".join(f"{hashlib.sha256(entries[n]).hexdigest()}  {n}\n" for n in sorted(entries))
    entries["sha256sums.txt"] = sums.encode("ascii")

    stamp = source_date()
    with zipfile.ZipFile(args.out, "w") as z:
        for name in sorted(entries):
            info = zipfile.ZipInfo(name, date_time=stamp)
            info.create_system = 0           # MS-DOS: same bytes on every host OS
            info.external_attr = 0x20        # FILE_ATTRIBUTE_ARCHIVE
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, entries[name], compresslevel=9)

    with open(args.out, "rb") as f:
        print(f"{hashlib.sha256(f.read()).hexdigest()}  {os.path.basename(args.out)}")


if __name__ == "__main__":
    main()
