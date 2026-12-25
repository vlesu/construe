#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

"""The export stamp of a Windows import library (docs/product/modules/README.md «Пересборка без смены экспорта»).

  implib_exports.py <import library .lib> <stamp file>

Reads the symbol names of the archive's first linker member (the symbol table of a COFF archive: big-endian count,
offsets, then null-terminated names), sorts them and writes them one per line into the stamp file — only when the text
differs from the file's present text. The stamp keeps its time while the exports stay the same, so the consumers,
which depend on the stamp and not on the import library, are not relinked. Standard library only.
"""

import pathlib
import struct
import sys

ARCH_MAGIC = b"!<arch>\n"
HEADER_SIZE = 60

def archive_symbols(data: bytes) -> list[str]:
    """Symbol names of the first linker member of a COFF archive (import library)."""
    if not data.startswith(ARCH_MAGIC):
        raise ValueError("not an archive (no !<arch> signature)")
    pos = len(ARCH_MAGIC)
    while pos + HEADER_SIZE <= len(data):
        header = data[pos:pos + HEADER_SIZE]
        name = header[0:16].decode("ascii", "replace").strip()
        size = int(header[48:58].decode("ascii").strip())
        body = data[pos + HEADER_SIZE:pos + HEADER_SIZE + size]
        if name == "/":
            count = struct.unpack(">I", body[0:4])[0]
            names = body[4 + 4 * count:].split(b"\0")[:count]
            return sorted({n.decode("utf-8", "replace") for n in names})
        pos += HEADER_SIZE + size + (size & 1)
    raise ValueError("no linker member in the archive")

def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    lib, stamp = pathlib.Path(argv[1]), pathlib.Path(argv[2])
    try:
        text = "".join(f"{s}\n" for s in archive_symbols(lib.read_bytes()))
    except (OSError, ValueError) as e:
        print(f"implib_exports: {lib}: {e}", file=sys.stderr)
        return 1
    if stamp.exists() and stamp.read_text(encoding="utf-8") == text:
        return 0
    stamp.parent.mkdir(parents=True, exist_ok=True)
    with open(stamp, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv))
