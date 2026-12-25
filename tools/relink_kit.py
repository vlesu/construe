# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

"""Relink kit of the module library that carries OCCT (LGPL-2.1 §6: OCCT is linked statically into the library of the
module kernel_occt — docs/devtools/spec/packaging.md §16, the third-party list, component «opencascade»): the object
files and libraries of the build folder that the link command of the library uses, and the link script with that
command where files of the vcpkg tree and of Qt become variables VCPKG_PREFIX and QT_PREFIX. Used by the package
scripts of the three systems. A library taken from the module store instead of built has no link command in the build:
with --record the kit comes from the record of the module store (tools/module_store.py: relink/obj/ and
relink/command.json — the same words, made by the build that published it).

Usage: python3 -E tools/relink_kit.py --build-dir <dir> --vcpkg <triplet dir> --qt <Qt dir> --kit <out dir>
       --target <output relative to the build folder> [--command "<link command>" | --ninja-file build-Release.ninja]
       [--flavor gnu|msvc] [--archive <file.tar.xz|file.zip>] [--qt-hint "Qt 6 macos"] [--vcpkg-hint "…"]
       [--record <unpacked record of the module store>]
Exit code: 0 — done, 1 — error.
"""

import argparse
import json
import os
import pathlib
import shlex
import shutil
import subprocess
import sys
import tarfile
import zipfile

VARIABLES = ("VCPKG_PREFIX", "QT_PREFIX")
MSVC_OBJECT_EXT = (".obj", ".lib", ".res", ".o", ".a")
GNU_OBJECT_EXT = (".o", ".a", ".so", ".dylib", ".tbd")

def split_windows(text):
    """Words of a Windows command line by the rules of CommandLineToArgvW (quotes, backslashes before quotes)."""
    words, cur, quoted, have, i = [], [], False, False, 0
    while i < len(text):
        c = text[i]
        if c == "\\":
            n = 0
            while i < len(text) and text[i] == "\\":
                n += 1
                i += 1
            if i < len(text) and text[i] == '"':
                cur.append("\\" * (n // 2))
                if n % 2:
                    cur.append('"')
                    i += 1
            else:
                cur.append("\\" * n)
            have = True
            continue
        if c == '"':
            quoted = not quoted
            have = True
        elif c in " \t" and not quoted:
            if have:
                words.append("".join(cur))
                cur, have = [], False
        else:
            cur.append(c)
            have = True
        i += 1
    if have:
        words.append("".join(cur))
    return words

def link_words(cmd, flavor="gnu"):
    """Words of the link command without the Ninja wrapping: «: && … && :» and «cd <dir> && …» (gnu); «cmd.exe /C "cd .
    && … && cd ."» and the CMake wrapper «cmake -E vs_link_dll|vs_link_exe … -- <linker> …» (msvc)."""
    if flavor == "msvc":
        text = cmd.strip()
        low = text.lower()
        pos = low.find("/c ")
        if pos >= 0 and low[:pos].rstrip().rstrip('"').endswith("cmd.exe"):
            text = text[pos + 3:].strip()
            if text.startswith('"') and text.endswith('"'):
                text = text[1:-1]
        parts = [p.strip() for p in text.split(" && ")]
        parts = [p for p in parts if p and not p.lower().startswith("cd ")]
        words = split_windows(parts[0]) if parts else []
        if any(w.lower() in ("vs_link_dll", "vs_link_exe") for w in words) and "--" in words:
            words = words[words.index("--") + 1:]
        return words
    words = shlex.split(cmd)
    if words[:2] == [":", "&&"] or (words and words[0] == "cd"):
        words = words[words.index("&&") + 1:]
    if "&&" in words:
        words = words[:words.index("&&")]
    return words

def ninja_command(build, ninja_file, target, flavor="gnu", ninja="ninja"):
    """Link command of target from the Ninja build file with response files expanded (ninja -t compdb -x); None — no
    such output."""
    try:
        res = subprocess.run([ninja, "-C", str(build), "-f", ninja_file, "-t", "compdb", "-x"], capture_output=True,
                             text=True)
    except OSError as e:
        raise SystemExit("ERROR: no ninja program (%s): %s" % (ninja, e))
    if res.returncode != 0:
        raise SystemExit("ERROR: ninja -t compdb failed in %s: %s" % (build, res.stderr.strip()))
    want = norm_rel(target, flavor)
    for entry in json.loads(res.stdout or "[]"):
        if norm_rel(entry.get("output", ""), flavor) == want:
            return entry["command"]
    return None

def norm_rel(path, flavor):
    p = path.replace("\\", "/")
    while p.startswith("./"):
        p = p[2:]
    return p.lower() if flavor == "msvc" else p

def _prefixed(path, vcpkg, qt):
    """${VAR}/<rel> for a path inside the vcpkg tree or Qt; None — outside both."""
    for prefix, var in ((vcpkg, "VCPKG_PREFIX"), (qt, "QT_PREFIX")):
        if path == prefix or path.startswith(prefix + os.sep):
            rel = os.path.relpath(path, prefix).replace(os.sep, "/")
            return "${%s}" % var + ("" if rel == "." else "/" + rel)
    return None

def transform(words, build, vcpkg, qt, target="bin/Release/construe", flavor="gnu"):
    """([words of the link script], [build-relative files to copy into obj/]). Paths of the vcpkg tree and of Qt become
    ${VCPKG_PREFIX}/… and ${QT_PREFIX}/…, files of the build folder — obj/<relative path>, the output — its file name
    in the kit; rpath options of the build machine and the debug database are dropped."""
    build, vcpkg, qt = (os.path.realpath(p) for p in (build, vcpkg, qt))
    out_name = pathlib.PurePosixPath(norm_rel(target, "gnu")).name
    want = norm_rel(target, flavor)
    out, copy = [], []

    def path_word(w):
        """The word as a kit path when it names a file of the vcpkg tree, Qt or the build folder; None — otherwise."""
        native = w.replace("\\", "/") if flavor == "msvc" else w
        path = os.path.realpath(os.path.join(build, native))
        hit = _prefixed(path, vcpkg, qt)
        if hit:
            return hit
        if path.startswith(build + os.sep):
            rel = os.path.relpath(path, build).replace(os.sep, "/")
            if norm_rel(rel, flavor) == want:
                return out_name
            if os.path.isfile(path):
                copy.append(rel)
                return "obj/" + rel
        return None

    skip_next = False
    for i, w in enumerate(words):
        if skip_next:
            skip_next = False
            continue
        if flavor == "msvc":
            if i == 0 and w.lower().replace("\\", "/").rsplit("/", 1)[-1] in ("link.exe", "link", "lld-link.exe"):
                out.append("link")
                continue
            low = w.lower()
            if low.startswith(("/pdb:", "-pdb:", "/ilk:", "-ilk:")):
                continue
            if low.startswith(("/out:", "-out:")):
                out.append(w[:5] + out_name)
                continue
            if low.startswith(("/implib:", "-implib:")):
                out.append(w[:8] + pathlib.PurePosixPath(w[8:].replace("\\", "/")).name)
                continue
            if low.startswith(("/libpath:", "-libpath:")):
                d = os.path.realpath(os.path.join(build, w[9:].replace("\\", "/")))
                out.append(w[:9] + (_prefixed(d, vcpkg, qt) or w[9:]))
                continue
            hit = None
            if not w.startswith("-") and ("/" in w or "\\" in w or low.endswith(MSVC_OBJECT_EXT)):
                hit = path_word(w)
            out.append(hit or w)
            continue
        if w.startswith("-Wl,-rpath"):
            continue
        if w == "-rpath":
            skip_next = True
            continue
        if w[:2] in ("-F", "-L") and len(w) > 2:
            d = os.path.realpath(os.path.join(build, w[2:]))
            out.append(w[:2] + (_prefixed(d, vcpkg, qt) or w[2:]))
            continue
        if not w.startswith("-") and ("/" in w or w.endswith(GNU_OBJECT_EXT)):
            out.append(path_word(w) or w)
            continue
        out.append(w)
    return out, copy

def used_variables(words):
    return [v for v in VARIABLES if any("${%s}" % v in w for w in words)]

def script_text(words, vcpkg_hint, qt_hint, out_name="construe", flavor="gnu"):
    hints = {"VCPKG_PREFIX": vcpkg_hint, "QT_PREFIX": qt_hint}
    used = used_variables(words)
    if flavor == "msvc":
        def q(w):
            for v in VARIABLES:
                w = w.replace("${%s}" % v, "%%%s%%" % v)
            return '"%s"' % w if any(c in w for c in ' %&()^') else w
        checks = "".join('if "%%%s%%"=="" (echo %s — %s& exit /b 1)\r\n' % (v, v, hints[v]) for v in used)
        return ("@echo off\r\nrem Links %s again from the object files of this kit (README.txt).\r\n%s"
                'cd /d "%%~dp0"\r\n%s\r\n' % (out_name, checks, " ".join(q(w) for w in words)))
    quoted = " ".join('"%s"' % w if "${" in w else shlex.quote(w) for w in words)
    checks = "".join(': "${%s:?%s — %s}"\n' % (v, v, hints[v]) for v in used)
    return ("#!/bin/sh\n# Links %s again from the object files of this kit (README.txt).\nset -e\n%s"
            'cd "$(dirname "$0")"\n%s\n' % (out_name, checks, quoted))

def archive(kit, target):
    """Packs the kit folder (as its own top folder) into target: .zip or .tar.xz."""
    kit, target = pathlib.Path(kit), pathlib.Path(target)
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.exists():
        target.unlink()
    files = sorted(p for p in kit.rglob("*") if p.is_file())
    if target.suffix.lower() == ".zip":
        with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
            for p in files:
                z.write(p, (pathlib.PurePosixPath(kit.name) / p.relative_to(kit).as_posix()).as_posix())
    else:
        with tarfile.open(target, "w:xz") as t:
            t.add(kit, arcname=kit.name)

def main(argv=None):
    ap = argparse.ArgumentParser(description="construe relink kit (LGPL-2.1 §6)")
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--vcpkg", required=True)
    ap.add_argument("--qt", required=True)
    ap.add_argument("--kit", required=True)
    ap.add_argument("--target", default="bin/Release/construe", help="output of the link, relative to --build-dir")
    ap.add_argument("--command", help="the link command (otherwise — from --ninja-file)")
    ap.add_argument("--ninja-file", default="build-Release.ninja")
    ap.add_argument("--ninja", default="ninja")
    ap.add_argument("--flavor", choices=("gnu", "msvc"), default="msvc" if os.name == "nt" else "gnu")
    ap.add_argument("--archive", help="pack the kit into this .tar.xz or .zip")
    ap.add_argument("--vcpkg-hint", default="vcpkg tree with OCCT (static libraries TK*)")
    ap.add_argument("--qt-hint", default="Qt 6")
    ap.add_argument("--record", help="the unpacked record of the module store of the library: the kit from it when the "
                    "build has no link command of the library")
    args = ap.parse_args(argv)
    cmd = args.command
    if cmd is None:
        cmd = ninja_command(args.build_dir, args.ninja_file, args.target, args.flavor, args.ninja)
    record = pathlib.Path(args.record) if args.record else None
    if cmd:
        words, copy = transform(link_words(cmd, args.flavor), args.build_dir, args.vcpkg, args.qt, args.target,
                                args.flavor)
        source = pathlib.Path(args.build_dir)
    elif record is not None and (record / "relink" / "command.json").is_file():
        stored = json.loads((record / "relink" / "command.json").read_text(encoding="utf-8"))
        if stored.get("flavor") != args.flavor:
            print("ERROR: the record %s is of the flavor %s, not %s" % (record, stored.get("flavor"), args.flavor),
                  file=sys.stderr)
            return 1
        words = stored["words"]
        source = record / "relink" / "obj"
        copy = sorted(p.relative_to(source).as_posix() for p in source.rglob("*") if p.is_file())
        print("relink kit from the module store record %s" % record)
    else:
        print("ERROR: no link command of %s in %s (ninja -t compdb)%s" % (
            args.target, pathlib.Path(args.build_dir) / args.ninja_file,
            " and no relink kit in the record %s" % record if record is not None else ""), file=sys.stderr)
        return 1
    if not copy:
        print("ERROR: the link command has no files of the build folder", file=sys.stderr)
        return 1
    kit = pathlib.Path(args.kit)
    for rel in copy:
        dst = kit / "obj" / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source / rel, dst)
    out_name = pathlib.PurePosixPath(norm_rel(args.target, "gnu")).name
    if args.flavor == "msvc":
        script = kit / "relink.cmd"
        script.write_bytes(script_text(words, args.vcpkg_hint, args.qt_hint, out_name, "msvc").encode("utf-8"))
    else:
        script = kit / "relink.sh"
        script.write_text(script_text(words, args.vcpkg_hint, args.qt_hint, out_name), encoding="utf-8")
        script.chmod(0o755)
    if args.archive:
        archive(kit, args.archive)
    return 0

if __name__ == "__main__":
    sys.exit(main())
