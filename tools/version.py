"""Emit Windows File Properties for the game module and the Go launcher.

Both linkers accept the same COFF resource object. Only the description,
internal name and file type differ between the DLL and the application.
"""

import argparse
from pathlib import Path
from struct import pack


def wide(text):
    return (text + "\0").encode("utf-16-le")


def align(data):
    return data + bytes(-len(data) % 4)


def node(key, value=b"", *, binary=False, children=()):
    # Windows counts text in UTF-16 units, binary fields in bytes.
    size = len(value) if binary else len(value) // 2
    block = align(pack("<HHH", 0, size, int(not binary)) + wide(key)) + value
    for child in children:
        block = align(block) + child
    return pack("<H", len(block)) + block[2:]


def version_info(version, source_id, module):
    major, minor, patch = map(int, version.split("."))
    high, low = major << 16 | minor, patch << 16
    # VS_FIXEDFILEINFO: builds before 1.0 are marked as pre-release.
    fixed = pack(
        "<13I", 0xFEEF04BD, 0x10000, high, low, high, low, 0x3F,
        2 if major == 0 else 0, 0x40004, 2 if module else 1, 0, 0, 0,
    )
    fields = {
        "FileDescription": "Tandem campaign module" if module else "Tandem campaign launcher",
        "FileVersion": version,
        "InternalName": "tandem" if module else "campaign",
        "ProductName": "Tandem",
        "ProductVersion": version,
        "Comments": "Build " + source_id,
    }
    strings = node("040904B0", children=[node(k, wide(v)) for k, v in fields.items()])
    translation = node("Translation", pack("<HH", 0x409, 1200), binary=True)
    return node("VS_VERSION_INFO", fixed, binary=True, children=[
        node("StringFileInfo", children=[strings]),
        node("VarFileInfo", children=[translation]),
    ])


def assembly(info):
    # Three single-entry directories (type, ID, language), then the
    # 16-byte data entry. The linker supplies the resource's final RVA.
    lines = ['.section .rsrc,"dr"', "directory_base:"]
    for key, child in ((16, 0x80000018), (1, 0x80000030), (0x409, 72)):
        lines += [".long 0,0,0,0x10000", f".long {key},{child}"]
    lines += [".rva directory_base+88", f".long {len(info)},1200,0"]
    for i in range(0, len(info), 24):
        lines.append(".byte " + ",".join(map(str, info[i:i + 24])))
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=("module", "launcher"))
    parser.add_argument("version")
    parser.add_argument("source_id")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = version_info(args.version, args.source_id, args.kind == "module")
    args.output.write_text(assembly(data), encoding="ascii")
