# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

"""Launcher of the MSVC compiler for Ninja (docs/devtools/env/setup.md §5 «Зависимости заголовков (Ninja + MSVC)»).

Ninja learns the header dependencies from the /showIncludes lines with the prefix that CMake wrote to rules.ninja
(`msvc_deps_prefix`). The encoding of this prefix depends on how the configuration is run: with a console — the OEM encoding of the console,
without a console (a background process, an automatic CMake restart from Ninja) — UTF-8. A localized cl under Ninja
also writes these lines either in OEM or in UTF-8 (it depends on the process environment). Ninja does not recognize lines in the wrong encoding,
and the dependencies are silently lost. The launcher runs the compiler and re-encodes the output lines with non-ASCII characters
into the encoding of the prefix from rules.ninja of the current build folder (no file, or a prefix of ASCII only — OEM).

Before a command that creates a precompiled header (/Yc) the launcher removes its /Fp file: the compiler cache keys such a
command by the existence of that file (docs/devtools/env/setup-dev.md, section on ccache with MSVC).

Run (CMake adds it itself): python -I -E cl_launcher.py <compiler> <arguments...>
"""

import ctypes
import os
import subprocess
import sys

PREFIX_KEY = b"msvc_deps_prefix = "

def oem_codec():
    try:
        return "cp%d" % ctypes.windll.kernel32.GetOEMCP()
    except Exception:
        return None

def target_codec(oem):
    """Encoding of the prefix in CMakeFiles/rules.ninja (Ninja runs the commands from the build folder)."""
    try:
        with open(os.path.join("CMakeFiles", "rules.ninja"), "rb") as f:
            for line in f:
                s = line.lstrip()
                if s.startswith(PREFIX_KEY) and any(b > 127 for b in s):
                    try:
                        s.decode("utf-8")
                        return "utf-8"
                    except UnicodeDecodeError:
                        return oem
    except OSError:
        pass
    return oem

def convert(data, oem, target):
    if not oem:
        return data
    out = []
    for line in data.splitlines(keepends=True):
        if any(b > 127 for b in line):
            try:
                text = line.decode("utf-8")
            except UnicodeDecodeError:
                text = line.decode(oem, errors="replace")
            line = text.encode(target, errors="replace")
        out.append(line)
    return b"".join(out)

def created_pch(args):
    """The /Fp file of a command that creates a precompiled header (/Yc), or None."""
    path, creates = None, False
    for a in args:
        if a[:1] in "/-" and a[1:3] == "Yc":
            creates = True
        elif a[:1] in "/-" and a[1:3] == "Fp" and len(a) > 3:
            path = a[3:]
    return path if creates else None

def main():
    pch = created_pch(sys.argv[1:])
    if pch:
        try:
            os.remove(pch)
        except OSError:
            pass
    proc = subprocess.run(sys.argv[1:], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    oem = oem_codec()
    target = target_codec(oem) if oem else None
    sys.stdout.buffer.write(convert(proc.stdout, oem, target))
    sys.stderr.buffer.write(convert(proc.stderr, oem, target))
    sys.stdout.flush()
    sys.stderr.flush()
    return proc.returncode

if __name__ == "__main__":
    sys.exit(main())
