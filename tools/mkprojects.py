#!/usr/bin/env python3
"""
mkprojects.py

Assembles the importable e2 studio projects in projects/ from

    e2studio/template    Eclipse project files and the FSP configuration
    common/hal_entry.c   program entry, copied to <project>/src/hal_entry.c
    common/<module>      shared code, copied to <project>/src/<module>
    apps/<app>           the application, copied to <project>/src/app
    apps/<app>/README.md becomes <project>/README.md (with its images)

Every project is self-contained after this step: it can be zipped and
imported on its own. Edit the code in common/ and apps/, then run this script
again. Files that e2 studio generates (ra, ra_gen, ra_cfg, Debug, ...) are
left alone when a project folder already exists.

Usage
    python3 tools/mkprojects.py            all projects
    python3 tools/mkprojects.py NAME ...   only the named ones
"""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TEMPLATE = os.path.join(ROOT, "e2studio", "template")

# name of the e2 studio project, application folder, shared modules it uses
PROJECTS = [
    ("ra8d1_00_bringup",       "bringup",       ["board", "gfx", "util", "appkit", "vision"]),
    ("ra8d1_01_vision_lab",    "vision_lab",    ["board", "gfx", "util", "appkit", "vision"]),
    ("ra8d1_02_person_detect", "person_detect", ["board", "gfx", "util", "appkit", "vision", "nn"]),
    ("ra8d1_03_digit_touch",   "digit_touch",   ["board", "gfx", "util", "appkit", "nn"]),
]

DOT_NAMES = {"dot_project": ".project", "dot_cproject": ".cproject", "dot_settings": ".settings"}
TEXT_SUFFIXES = (".project", ".cproject", ".launch", ".prefs", ".xml", ".ld")
SKIP = {".DS_Store"}


def copy_tree(src, dst):
    count = 0
    for dirpath, dirs, files in os.walk(src):
        dirs.sort()
        rel = os.path.relpath(dirpath, src)
        out_dir = dst if rel == "." else os.path.join(dst, rel)
        os.makedirs(out_dir, exist_ok=True)
        for name in sorted(files):
            if name in SKIP:
                continue
            shutil.copyfile(os.path.join(dirpath, name), os.path.join(out_dir, name))
            count += 1
    return count


def copy_template(name, dst):
    for dirpath, dirs, files in os.walk(TEMPLATE):
        dirs.sort()
        rel = os.path.relpath(dirpath, TEMPLATE)
        parts = [] if rel == "." else rel.split(os.sep)
        parts = [DOT_NAMES.get(p, p) for p in parts]
        out_dir = os.path.join(dst, *parts)
        os.makedirs(out_dir, exist_ok=True)
        for file_name in sorted(files):
            if file_name in SKIP:
                continue
            out_name = DOT_NAMES.get(file_name, file_name).replace("__PROJECT__", name)
            with open(os.path.join(dirpath, file_name), "rb") as f:
                data = f.read()
            if out_name.endswith(TEXT_SUFFIXES):
                data = data.replace(b"__PROJECT__", name.encode("ascii"))
            with open(os.path.join(out_dir, out_name), "wb") as f:
                f.write(data)


def make(name, app, modules):
    dst = os.path.join(ROOT, "projects", name)
    app_dir = os.path.join(ROOT, "apps", app)

    # Our own files are replaced completely, so that a file deleted in common/ or apps/ disappears here too.
    for stale in ("src", "images", "LICENSES"):
        shutil.rmtree(os.path.join(dst, stale), ignore_errors=True)

    copy_template(name, dst)
    os.makedirs(os.path.join(dst, "src"), exist_ok=True)
    shutil.copyfile(os.path.join(ROOT, "common", "hal_entry.c"), os.path.join(dst, "src", "hal_entry.c"))
    files = 1
    for module in modules:
        files += copy_tree(os.path.join(ROOT, "common", module), os.path.join(dst, "src", module))
    os.makedirs(os.path.join(dst, "src", "app"), exist_ok=True)
    for file_name in sorted(os.listdir(app_dir)):
        if file_name.endswith((".c", ".h")):
            shutil.copyfile(os.path.join(app_dir, file_name), os.path.join(dst, "src", "app", file_name))
            files += 1
    if os.path.isfile(os.path.join(app_dir, "README.md")):
        shutil.copyfile(os.path.join(app_dir, "README.md"), os.path.join(dst, "README.md"))
    if os.path.isdir(os.path.join(app_dir, "images")):
        copy_tree(os.path.join(app_dir, "images"), os.path.join(dst, "images"))
    copy_tree(os.path.join(ROOT, "LICENSES"), os.path.join(dst, "LICENSES"))
    print("%-24s %3d source files from common/{%s} and apps/%s" % (name, files, ",".join(modules), app))


def main(argv):
    wanted = set(argv[1:])
    unknown = wanted - {p[0] for p in PROJECTS}
    if unknown:
        sys.exit("unknown project: " + ", ".join(sorted(unknown)))
    for name, app, modules in PROJECTS:
        if not wanted or name in wanted:
            make(name, app, modules)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
