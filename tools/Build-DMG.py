"""Build one drag-to-install disk image per CPU from the universal Release app."""

import plistlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from dmgbuild import build_dmg


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "dist"


def package(source, version, arch, chip):
    name = f"GT-Zone-{version}-macOS-{arch}.dmg"
    with tempfile.TemporaryDirectory(dir=OUTPUT) as work:
        app = Path(work) / source.name
        subprocess.run(["ditto", "--arch", arch, source, app], check=True)
        binary = app / "Contents/MacOS/GT-Zone"
        actual = subprocess.check_output(["lipo", "-archs", binary], text=True).strip()
        if actual != arch:
            raise RuntimeError(f"{name} requires {arch}, got {actual}")

        resources = app / "Contents/Resources"
        shutil.copyfile(ROOT / "LICENSES/RayNeo-SDK-MIT.txt", resources / "RayNeo-SDK-MIT.txt")
        # Only sign the distribution copy. Never embed a local Apple
        # Development identity in either redistributable.
        subprocess.run(["codesign", "--force", "--sign", "-", "--options", "runtime",
                        "--timestamp=none", app], check=True)
        image = Path(work) / name
        build_dmg(str(image), f"GT-Zone {version} ({chip})", settings={
            "files": [str(app)],
            "symlinks": {"Applications": "/Applications"},
            "icon": str(resources / "GT-Zone.icns"),
            "background": "builtin-arrow",
            "window_rect": ((180, 160), (640, 240)),
            "icon_locations": {app.name: (146, 106), "Applications": (494, 106)},
            "icon_size": 112,
            "text_size": 14,
        })
        print(image.replace(OUTPUT / name), flush=True)


def main(source):
    with (source / "Contents/Info.plist").open("rb") as file:
        version = plistlib.load(file)["CFBundleShortVersionString"]
    OUTPUT.mkdir(exist_ok=True)
    for arch, chip in (("arm64", "Apple Silicon"), ("x86_64", "Intel")):
        package(source, version, arch, chip)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
