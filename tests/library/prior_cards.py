"""Synthetic campaign records for the C importer. No real saves or accounts."""

from collections.abc import Callable
from enum import IntEnum
from hashlib import sha256
import json


# These values are the test input protocol shared with import.c.
class Status(IntEnum):
    NONE = 0
    PENDING = 1
    DAMAGED = 2
    UNRELATED = 3
    SPARE = 4
    CONFLICT = 5
    READY = 6


class Condition(IntEnum):
    NORMAL = 0
    UNSETTLED = 1
    WRONG_MEMBER = 2
    WRONG_PAIR = 3
    INVALID_SLOT = 4
    FOREIGN_PROFILE = 5


OWNER = "11" * 32
MEMBER = "22" * 32
PAIR = "33" * 32
# The importer assigns this identity to legacy records that predate the field.
LEGACY_PROFILE = "0495eea0e14e12d54db8b42975eef8f4f651872d33254256f5ada80e910218ad"


def card(
    *,
    v1: bool = False,
    edit: Callable[[bytes], bytes] | None = None,
    **replace: object,
) -> bytes:
    record = dict(
        Version=1 if v1 else 2,
        Slot=27,
        Owner=OWNER,
        Partner=PAIR,
        ID=list(range(16)),
        Members=[OWNER, MEMBER],
        Name="RAVENS",
        Wing="Wing 雪",
        Legacy=True,
        Initialized=True,
        Started=True,
        Paired=True,
        Created=1730000000000,
        Entered=1730000000100,
        Book=dict(Cleared=(1 << 58) + 3, Locked=16, Available=32, Chapter=1, Cycle=2),
        Mission=2010,
    )
    if not v1:
        record["Profile"] = LEGACY_PROFILE
    record.update(replace)
    body = json.dumps(record, ensure_ascii=False, separators=(",", ":")).encode()
    # Edit before computing the digest to exercise the parser, not just the checksum.
    if edit:
        body = edit(body)
    checksum = sha256(body).hexdigest().encode()
    return b'{"Data":' + body + b',"SHA256":"' + checksum + b'"}'


def invalid_records(good: bytes) -> list[bytes]:
    return [
        card(v1=True, Profile="aa" * 32),
        card(Profile=""),
        card(Version=3),
        card(Profile="55" * 32),
        card(Profile="00" * 32),
        card(Wing="a\0b"),
        card(Paired=1),
        card(Members=[OWNER, OWNER]),
        card(Members=[MEMBER, OWNER]),
        card(Members=[OWNER, MEMBER, PAIR]),
        card(Partner="AB" * 32),
        card(ID=list(range(15))),
        card(ID=[256] * 16),
        card(Slot=3.0),
        card(Book=dict(Cleared=1 << 59, Available=1, Locked=0, Cycle=2, Chapter=1)),
        card(Book=dict(Cleared=1 << 63, Available=1, Locked=0, Cycle=2, Chapter=1)),
        card(edit=lambda b: b.replace(b'{"Version":2', b'{"Slot":27,"Version":2')),
        card(edit=lambda b: b.replace(b'"Name":', b'"Extra":1,"Name":')),
        good.replace(b"RAVENS", b"XXXXXX"),  # edited after checksum
        good + b" ",
    ]


def cases() -> bytes:
    """Each case is three lines: expected result and condition, primary, spare."""
    good = card()
    old = card(v1=True)
    other = card(Legacy=False, Profile="45" * 32)
    normal = Condition.NORMAL
    rows = [
        (Status.READY, normal, good, good),
        (Status.READY, normal, good, old),
        (Status.READY, normal, old, b""),
        (Status.READY, Condition.FOREIGN_PROFILE, other, other),
        (Status.READY, normal, good, card(Entered=1730000000010, Wing="Old name")),
        (Status.NONE, normal, b"", b""),
        (Status.SPARE, normal, b"", old),
        (Status.DAMAGED, normal, good[:-5], old),
        (Status.PENDING, Condition.UNSETTLED, good, good),
        (Status.PENDING, normal, card(Paired=False), b""),
        (Status.PENDING, normal, card(Started=False, Entered=0, Legacy=False), b""),
        (Status.UNRELATED, Condition.WRONG_MEMBER, good, good),
        (Status.UNRELATED, Condition.WRONG_PAIR, good, good),
        (Status.DAMAGED, Condition.INVALID_SLOT, good, good),
        (Status.UNRELATED, normal, card(Slot=4), b""),
        (Status.UNRELATED, normal, card(Owner=MEMBER), b""),
        (Status.CONFLICT, normal, other, old),
        (Status.CONFLICT, normal, good, card(Name="OTHER")),
        (Status.CONFLICT, normal, good, card(Created=1730000000011)),
        (Status.CONFLICT, normal, good, card(ID=list(range(5, 21)))),
        (Status.CONFLICT, normal, good, card(Partner=MEMBER)),
    ]
    rows.extend((Status.DAMAGED, normal, broken, good) for broken in invalid_records(good))
    return b"".join(
        f"{status:d} {condition:d}\n".encode() + primary + b"\n" + spare + b"\n"
        for status, condition, primary, spare in rows
    )
