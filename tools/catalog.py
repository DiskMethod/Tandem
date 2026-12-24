"""Compare the compiled profile's identifiers and table sources with catalog.lock.json."""

from __future__ import annotations

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
CONTENT = ROOT / "src" / "content"
LOCK = CONTENT / "catalog.lock.json"
PROFILE = "profile_data.h"

# These tables have individual message schema IDs in addition to the profile ID.
LOCAL_SCHEMAS = {
    "tables/campaign/catalog.inc": "STORY_TABLE",
    "tables/campaign/radio.inc": "RADIO_TABLE",
    "tables/campaign/reels.inc": "REEL_TABLE",
    "tables/campaign/sequence.inc": "SEQUENCE_TABLE",
    "tables/campaign/waves.inc": "WAVE_TABLE",
    "tables/field/catalog.inc": "FIELD_CATALOG",
    "tables/field/geometry.inc": "GEOMETRY_BOOK",
}


def definition(text: str, name: str) -> str:
    rows = re.findall(rf"^#define[ \t]+{name}[ \t]+(.+)$", text, re.MULTILINE)
    if len(rows) != 1:
        raise ValueError(f"expected one definition of {name}")
    return rows[0].strip()


def profile_id(text: str, name: str) -> str:
    value = definition(text, name + "_HEX")
    if not re.fullmatch(r'"[0-9a-f]{64}"', value):
        raise ValueError(f"{name}: expected a 32-byte identifier in lower-case hex")
    literal = definition(text, name + "_BYTES")
    if not re.fullmatch(r"\{\s*0x[\da-f]{2}(?:\s*,\s*0x[\da-f]{2}){31}\s*\}", literal):
        raise ValueError(f"{name}: expected 32 byte literals")
    if "".join(re.findall(r"0x([\da-f]{2})", literal)) != value[1:-1]:
        raise ValueError(f"{name}: textual and wire identifiers disagree")
    return value[1:-1]


def describe(content: Path) -> dict:
    inputs = [content / name for name in (PROFILE, "actors.h", "equipment.inc", "mechanics.h")]
    inputs.extend(
        path for path in (content / "tables").rglob("*") if path.suffix in {".inc", ".h"}
    )
    files = {}
    schemas = {}
    for path in sorted(inputs):
        key = path.relative_to(content).as_posix()
        # read_text normalizes CRLF. A Windows checkout must match a Unix checkout.
        source = path.read_text(encoding="utf-8")
        files[key] = sha256(source.encode()).hexdigest()
        if key in LOCAL_SCHEMAS:
            name = LOCAL_SCHEMAS[key]
            tag = definition(source, name)
            match = re.fullmatch(r"(?:UINT32_C\((0x[\da-f]{8})\)|(0x[\da-f]{8})u)", tag)
            if not match:
                raise ValueError(f"{key}: invalid {name}")
            schemas[name] = match[1] or match[2]
    missing = set(LOCAL_SCHEMAS.values()) - schemas.keys()
    if missing:
        raise ValueError("missing schemas: " + ", ".join(sorted(missing)))
    profile = (content / PROFILE).read_text(encoding="utf-8").replace("\\\n", "")
    return {
        "gameplay": profile_id(profile, "TD_GAMEPLAY"),
        "registry": profile_id(profile, "TD_REGISTRY"),
        "schemas": schemas,
        "files": files,
    }


def differences(current: dict, recorded: dict, *, ids_only: bool) -> list[str]:
    if not isinstance(recorded, dict) or current.keys() != recorded.keys():
        raise ValueError("unexpected catalog manifest fields")
    changed = set()
    for section in ("gameplay", "registry"):
        if current[section] != recorded[section]:
            changed.add(section)
    sections = ("schemas",) if ids_only else ("schemas", "files")
    for section in sections:
        left, right = current[section], recorded[section]
        if not isinstance(right, dict) or not all(isinstance(v, str) for v in right.values()):
            raise ValueError(f"invalid catalog manifest: {section}")
        for key in left.keys() | right.keys():
            if left.get(key) != right.get(key):
                changed.add(key)
    return sorted(changed)


def overhaul_tables(content: Path, name: str) -> tuple[str, str]:
    """Recompute the table ID used by the two campaign peers.

    The download ID also names existing saves. A changed rule must affect
    peer compatibility, not make those saves belong to a different game.
    """
    source = (content / "gameplay.h").read_text(encoding="utf-8").replace("\\\n", "")

    def identifier(kind: str) -> str:
        key = f"TD_{name.upper()}_{kind}"
        data = re.findall(r"0x([0-9a-f]{2})", definition(source, key))
        if len(data) != 32:
            raise ValueError(f"expected 32 bytes for {key}")
        return "".join(data)

    h = sha256((identifier("GAME") + ":tandem.gameplay.v1").encode())
    tables = sorted(
        path
        for group in ("common", name)
        for path in (content / "overhauls" / group).rglob("*")
        if path.suffix in {".h", ".inc"}
    )
    for path in [content / "catalog.lock.json", *tables]:
        h.update(path.relative_to(content).as_posix().encode() + b"\0")
        h.update(path.read_text(encoding="utf-8").encode())
    return identifier("TABLES"), h.hexdigest()


def main() -> int:
    cli = argparse.ArgumentParser(description=__doc__)
    mode = cli.add_mutually_exclusive_group()
    mode.add_argument(
        "--describe", action="store_true", help="print the current manifest; never modify the source"
    )
    mode.add_argument(
        "--ids-only", action="store_true", help="compare profile and schema IDs, not source hashes"
    )
    args = cli.parse_args()
    current = describe(CONTENT)
    if args.describe:
        print(json.dumps(current, indent=2, sort_keys=True))
        return 0
    recorded = json.loads(LOCK.read_text(encoding="utf-8"))
    changes = differences(current, recorded, ids_only=args.ids_only)
    if not args.ids_only and not changes:
        for name in ("armoury", "inferno"):
            actual, expected = overhaul_tables(CONTENT, name)
            if actual != expected:
                changes.append(f"overhauls/{name}: expected registry {expected}")
    if changes:
        print("Catalog differs from catalog.lock.json:", file=sys.stderr)
        for name in changes:
            print(f"  {name}", file=sys.stderr)
        return 1
    print(f"Catalog: {len(current['files'])} inputs, {len(current['schemas'])} message schemas")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        sys.exit(f"Catalog check failed: {error}")
