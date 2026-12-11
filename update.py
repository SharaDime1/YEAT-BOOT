#!/usr/bin/env python3
"""Preview, update or restore an existing x64 YEAT application on a mounted GPT ESP."""
import argparse
import contextlib
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import sys
import tempfile

ESP_TYPE = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
STATE = Path("/var/lib/yeat-boot")
IMAGE = "visor_x64.efi"
MAX_IMAGE = 32 * 1024 * 1024


def require(condition, message):
    if not condition:
        raise ValueError(message)


def query(*args):
    return subprocess.check_output(args, text=True, env={"PATH": "/usr/sbin:/usr/bin:/sbin:/bin", "LC_ALL": "C"}).strip()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def read_image(path):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as stream:
        info = os.fstat(fd)
        require(stat.S_ISREG(info.st_mode) and 256 <= info.st_size <= MAX_IMAGE, "Invalid image file or size")
        data = stream.read(MAX_IMAGE + 1)
    require(len(data) == info.st_size and data[:2] == b"MZ", "Invalid or changing PE image")
    offset = struct.unpack_from("<I", data, 60)[0]
    require(offset + 94 <= len(data) and data[offset:offset + 6] == b"PE\0\0\x64\x86"
            and data[offset + 24:offset + 26] == b"\x0b\x02"
            and data[offset + 92:offset + 94] == b"\x0a\0", "Expected x64 EFI application")
    return data


def sync_dir(path):
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def write_new(path, data):
    with path.open("xb") as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--esp", type=Path, required=True, help="exact GPT ESP mount point")
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--image", type=Path, help="locally built and tested EFI")
    action.add_argument("--restore", metavar="BACKUP_ID")
    parser.add_argument("--old-sha256", help="expected installed EFI digest")
    parser.add_argument("--new-sha256", help="digest of the tested build")
    parser.add_argument("--apply", action="store_true", help="prompt before writing")
    args = parser.parse_args()
    esp = args.esp.resolve(strict=True)
    target = esp / "EFI/YEAT" / IMAGE
    require(target.resolve(strict=True) == target, "Unexpected link in target path")
    def mount(field):
        return query("findmnt", "-rn", "-M", str(esp), "-o", field)
    require(mount("FSTYPE") == "vfat" and mount("FSROOT") == "/", "Expected whole mounted FAT filesystem")
    require(mount("ID") == query("findmnt", "-rn", "-T", str(target), "-o", "ID"), "Nested mount")
    device = mount("SOURCE")
    require(query("lsblk", "-dnro", "PARTTYPE", device).lower() == ESP_TYPE, "Expected GPT ESP type")
    part = query("lsblk", "-dnro", "PARTUUID", device).lower()
    require(re.fullmatch(r"[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}", part), "Missing partition identity")
    # Keep the target filesystem mounted throughout and serialize cooperating updates.
    with contextlib.ExitStack() as stack:
        parent = os.open(target.parent, os.O_RDONLY | os.O_DIRECTORY)
        stack.callback(os.close, parent)
        fcntl.flock(parent, fcntl.LOCK_EX | fcntl.LOCK_NB)
        pinned = Path("/proc/self/fd") / str(parent)
        require(os.fstat(parent).st_dev == os.stat(device).st_rdev, "Target device changed")
        old = read_image(pinned / IMAGE)
        if args.image:
            require(all(re.fullmatch(r"[0-9a-f]{64}", x or "") for x in (args.old_sha256, args.new_sha256)),
                    "Supply both expected SHA-256 digests")
            new = read_image(args.image)
            require(digest(old) == args.old_sha256 and digest(new) == args.new_sha256, "Image digest mismatch")
        else:
            require(not (args.old_sha256 or args.new_sha256) and re.fullmatch(r"save-[a-z0-9_]{8}", args.restore or ""),
                    "Invalid restore arguments")
            saved = STATE / args.restore
            record = json.loads((saved / "record.json").read_text())
            new = read_image(saved / IMAGE)
            require(record == {"partition": part, "old": digest(new), "new": digest(old)}, "Backup or target mismatch")
        require(old != new, "Target already contains the requested bytes")
        print(f"{device} mounted at {esp}\n{target}\nCurrent {digest(old)}\nRequested {digest(new)}", flush=True)
        if not args.apply:
            print("Preview complete.")
            return
        require(os.geteuid() == 0, "Root privileges required to apply")
        with open("/dev/tty", "w") as tty, open("/dev/tty", "r") as keyboard:
            tty.write(f"Type CHANGE {target} to confirm: ")
            tty.flush()
            require(keyboard.readline().rstrip("\n") == f"CHANGE {target}", "Cancelled")
        os.umask(0o077)
        if args.image:
            require(STATE.parent.stat().st_dev != os.fstat(parent).st_dev, "Backup must be outside the ESP")
            STATE.mkdir(mode=0o700, exist_ok=True)
            info = STATE.lstat()
            require(stat.S_ISDIR(info.st_mode) and info.st_uid == 0 and info.st_mode & 0o077 == 0
                    and info.st_dev != os.fstat(parent).st_dev, "Unsafe backup directory")
            saved = Path(tempfile.mkdtemp(prefix="save-", dir=STATE))
            write_new(saved / IMAGE, old)
            require(read_image(saved / IMAGE) == old, "Backup verification failed")
            record = {"partition": part, "old": digest(old), "new": digest(new)}
            write_new(saved / "record.json", json.dumps(record).encode())
            for directory in (saved, STATE, STATE.parent):
                sync_dir(directory)
            print(f"Backup ID {saved.name}", flush=True)
        with tempfile.NamedTemporaryFile(dir=pinned, delete=False) as stream:
            temp = Path(stream.name)
            stack.callback(temp.unlink, missing_ok=True)
            stream.write(new)
            stream.flush()
            os.fsync(stream.fileno())
        require(read_image(temp) == new and read_image(pinned / IMAGE) == old, "Staging verification failed")
        os.replace(temp, pinned / IMAGE)
        os.fsync(parent)
        require(read_image(pinned / IMAGE) == new, "Post-write verification failed")
        print("Verified.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"Stopped: {error}")
