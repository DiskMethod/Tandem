"""Run one storage fixture in an empty directory with no accounts or game files."""

import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from prior_cards import cases


def run_fixture(scenario: str, binary: Path, root: Path) -> None:
    def run(*args: object, data: bytes = b"", expect: int = 0) -> bytes:
        result = subprocess.run(
            [binary, *map(str, args)], cwd=root, input=data, stdout=subprocess.PIPE
        )
        sys.stdout.buffer.write(result.stdout)
        if result.returncode != expect:
            raise RuntimeError(
                f"{scenario}: expected status {expect}, got {result.returncode}"
            )
        return result.stdout

    host = root / "host.db"
    guest = root / "guest.db"
    if scenario == "library.import":
        run(host, data=cases())
    elif scenario == "library.save_images":
        # A storage worker must never follow a link into an unrelated file,
        # nor replace the solo or title save when allocating a campaign slot.
        slots = [root / "Tandem fixture Å", root / "Tandem fixture ２"]
        sentinel = root / "unrelated"
        sentinel.write_bytes(b"x" * 24)
        controls = {"AC60000.sl2": b"solo-control", "AC60000.tmenu": b"title-control"}
        for folder in slots:
            folder.mkdir()
            (folder / "AC60000.tc0035").symlink_to(sentinel)
            (folder / "AC60000.tc0036").hardlink_to(sentinel)
            for name, payload in controls.items():
                (folder / name).write_bytes(payload)
        run(host, guest, *slots)
        if sentinel.read_bytes() != b"x" * 24:
            raise RuntimeError("modified the link target")
        for folder in slots:
            for name, payload in controls.items():
                if (folder / name).read_bytes() != payload:
                    raise RuntimeError(f"overwrote {name}")
    elif scenario == "library.rotation":
        # The child deliberately exits mid-write in steps 1, 2 and 3.
        # Subsequent processes must reopen the same two databases.
        for phase, status in enumerate((0, 73, 74, 75, 0, 0)):
            run(phase, host, guest, expect=status)
            if phase == 1 and not (root / "host.db-journal").stat().st_size:
                raise RuntimeError("interruption did not leave a rollback journal")
    elif scenario == "library.handover":
        result = run()
        if result.count(b"Two local copies, one shared receipt") != 12:
            raise RuntimeError("incomplete paired handover coverage")
        if result.count(b"One-sided missed capture healed") != 6:
            raise RuntimeError("incomplete split-stage coverage")
    elif scenario in {"library.pairing", "library.restore"}:
        run(host, guest)
    else:
        raise ValueError(f"unknown storage fixture: {scenario}")


if __name__ == "__main__":
    with TemporaryDirectory(prefix="Tandem test ") as directory:
        run_fixture(sys.argv[1], Path(sys.argv[2]).resolve(strict=True), Path(directory))
