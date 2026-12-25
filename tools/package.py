#!/usr/bin/env python3
"""Builds the two zip archives in dist/.

    python3 tools/package.py

  dist/ek_ra8d1_portfolio.zip            the whole repository under the top folder ek_ra8d1/
  dist/ek_ra8d1_e2studio_projects.zip    only the four project folders, for a direct import into e2 studio

Build results, generated FSP folders, the PC build folder and system leftovers are left out. Every path
is checked for names that Windows cannot store.
"""
import os
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DIST = os.path.join(ROOT, "dist")

SKIP_DIRS = {"Debug", "Release", "ra", "ra_gen", "ra_cfg", "dist", "__pycache__", "__MACOSX"}
KEEP_HIDDEN_DIRS = {".settings"}       # every other folder that starts with a dot is left out
SKIP_FILES = {".DS_Store", "Thumbs.db", "ra_cfg.txt", ".api_xml", ".clangd", ".secure_azone", ".secure_rzone",
              ".secure_xml", "JLinkLog.log"}
SKIP_SUFFIXES = (".pyc", ".o", ".d", ".pincfg", ".jlink")
SKIP_PATHS = {os.path.join("host", "out"), os.path.join("ml", "tflm_compare", "out")}

WINDOWS_BAD_CHARS = set('<>:"|?*')
WINDOWS_BAD_NAMES = {"con", "prn", "aux", "nul"} | {"com%d" % i for i in range(1, 10)} | \
                    {"lpt%d" % i for i in range(1, 10)}
MAX_PATH_IN_ARCHIVE = 150              # leaves room for the folder the archive is unpacked into


def wanted_files(top):
    """Paths of all files below top that belong into an archive, relative to top, sorted."""
    result = []
    for folder, dirs, files in os.walk(top):
        rel_folder = os.path.relpath(folder, top)
        dirs[:] = sorted(d for d in dirs
                         if d not in SKIP_DIRS and (not d.startswith(".") or d in KEEP_HIDDEN_DIRS)
                         and os.path.normpath(os.path.join(rel_folder, d)) not in SKIP_PATHS)
        for name in sorted(files):
            if name in SKIP_FILES or name.endswith(SKIP_SUFFIXES):
                continue
            result.append(os.path.normpath(os.path.join(rel_folder, name)))
    return result


def check_windows(paths):
    """Returns a list of complaints about paths that Windows could not store."""
    problems = []
    seen = {}
    for path in paths:
        for part in path.split("/"):
            if set(part) & WINDOWS_BAD_CHARS:
                problems.append("character not allowed on Windows: %s" % path)
            if part != part.rstrip(" ."):
                problems.append("name ends with a space or a dot: %s" % path)
            if part.split(".")[0].lower() in WINDOWS_BAD_NAMES:
                problems.append("reserved name on Windows: %s" % path)
        if len(path) > MAX_PATH_IN_ARCHIVE:
            problems.append("path longer than %d characters: %s" % (MAX_PATH_IN_ARCHIVE, path))
        if path.lower() in seen:
            problems.append("two names differ only in upper and lower case: %s, %s" % (seen[path.lower()], path))
        seen[path.lower()] = path
    return problems


def write_zip(zip_path, entries):
    """entries: list of (file on disk, name in the archive with forward slashes)."""
    problems = check_windows([name for _, name in entries])
    if problems:
        for line in problems:
            print("  " + line)
        raise SystemExit("not packaged: %s" % os.path.basename(zip_path))
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for source, name in entries:
            z.write(source, name)
    print("%-36s %4d files, %7d bytes, longest path %d characters" % (
        os.path.basename(zip_path), len(entries), os.path.getsize(zip_path), max(len(n) for _, n in entries)))


def main():
    os.makedirs(DIST, exist_ok=True)

    files = wanted_files(ROOT)
    write_zip(os.path.join(DIST, "ek_ra8d1_portfolio.zip"),
              [(os.path.join(ROOT, f), "ek_ra8d1/" + f.replace(os.sep, "/")) for f in files])

    projects = os.path.join(ROOT, "projects")
    files = wanted_files(projects)
    if not files:
        raise SystemExit("no projects found. Run tools/mkprojects.py first.")
    write_zip(os.path.join(DIST, "ek_ra8d1_e2studio_projects.zip"),
              [(os.path.join(projects, f), f.replace(os.sep, "/")) for f in files])
    return 0


if __name__ == "__main__":
    sys.exit(main())
