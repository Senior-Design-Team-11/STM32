"""Back up a connected bench board, program a selected build and verify readback."""
import argparse
import hashlib
import json
from datetime import datetime
from pathlib import Path

import bench


def program(board, image, folder):
    uid = bench.identify(board)
    size = bench.targets[board][1]
    binary = image.read_bytes()
    if not 8 <= len(binary) <= size:
        raise ValueError("Image does not fit the target")
    sp = int.from_bytes(binary[:4], "little")
    reset = int.from_bytes(binary[4:8], "little")
    ram_size = 320 * 1024 if board == "scanner" else 8 * 1024
    if not (sp == 0x20000000 + ram_size and
            reset & 1 and 0x08000000 <= reset - 1 < 0x08000000 + len(binary)):
        raise ValueError("Invalid stack or reset vector for this target")
    folder.mkdir(parents=True, exist_ok=False)
    backup = folder / "before.bin"
    verify = folder / "readback.bin"
    for dest in (backup, verify):
        bench.swd("-u", "0x08000000", size, dest)
    if backup.stat().st_size != size or bench.digest(backup) != bench.digest(verify):
        raise ValueError("Full flash backup failed verification")
    before = backup.read_bytes()
    if bench.identify(board) != uid:
        raise ValueError("Target changed during backup")
    already_installed = before.startswith(binary)
    if not already_installed:
        output = bench.swd("-d", image, "0x08000000", "-v", "-rst", mode="NORMAL")
        if "verified successfully" not in output.lower():
            raise ValueError("Programmer did not verify the image")
    bench.swd("-u", "0x08000000", len(binary), verify)
    if verify.read_bytes() != binary or bench.identify(board) != uid:
        raise ValueError("Program readback or target UID mismatch")
    report = dict(board=board, uid=uid, image=image.name, bytes=len(binary),
                  sha256=hashlib.sha256(binary).hexdigest(),
                  backup_sha256=bench.digest(backup), already_installed=already_installed)
    (folder / "verification.json").write_text(json.dumps(report, indent=2))
    print(json.dumps(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board", choices=bench.targets)
    parser.add_argument("image", type=Path)
    parser.add_argument("backup_root", type=Path)
    args = parser.parse_args()
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    program(args.board, args.image.resolve(), args.backup_root / (args.board + "-" + stamp))
