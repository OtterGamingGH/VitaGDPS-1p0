#!/usr/bin/env python3
"""Stage a local Geometry Dash 1.0 APK for the Vita loader."""

import argparse
import hashlib
from pathlib import Path, PurePosixPath
import shutil
import zipfile


def stage(apk: Path, data: Path) -> None:
    with zipfile.ZipFile(apk) as archive:
        library = archive.read("lib/armeabi/libgame.so")
        expected = Path(__file__).with_name("libgame.sha256").read_text().strip()
        if hashlib.sha256(library).hexdigest() != expected:
            raise ValueError("This APK has a different native library from the supported Android 1.0 build.")

        data.mkdir(parents=True, exist_ok=True)
        (data / "save").mkdir(exist_ok=True)
        if apk.resolve() != (data / "game.apk").resolve():
            shutil.copyfile(apk, data / "game.apk")
        (data / "libgame.so").write_bytes(library)
        for member in archive.infolist():
            if member.is_dir() or not member.filename.startswith("assets/"):
                continue
            relative = PurePosixPath(member.filename)
            if ".." in relative.parts or relative.is_absolute():
                raise ValueError(f"Unexpected APK asset path: {relative}")
            output = data.joinpath(*relative.parts)
            output.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(member) as source, output.open("wb") as target:
                shutil.copyfileobj(source, target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apk", type=Path)
    parser.add_argument("destination", type=Path, help="directory corresponding to ux0:data/vitagdps")
    args = parser.parse_args()
    try:
        stage(args.apk, args.destination)
    except (OSError, KeyError, ValueError, zipfile.BadZipFile) as error:
        parser.exit(1, f"{error}\n")
