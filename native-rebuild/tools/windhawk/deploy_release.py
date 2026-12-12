"""Stage the freshly built release into the install directory.

Paths are resolved relative to this repository. Locked files are never renamed
aside: if a destination cannot be written the deployment fails with a clear
error so a human can close the owning process and retry.
"""
from __future__ import annotations

import filecmp
import os
from pathlib import Path
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "build-artifacts" / "native-rebuild" / "release"
DST = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(r"D:\lume")
TOOLS = REPO / "native-rebuild" / "tools" / "windhawk"
BRAND = TOOLS / "brand_engine.py"
PORTABLE_SETUP = TOOLS / "portable-setup.ps1"

BIN = [
    "Nova.exe", "LumeGlass.dll", "LumeGlass.NOTICE", "LumeIconHost.exe",
    "LumeMinimizeHook32.dll", "LumeMinimizeHook64.dll",
    "LumeMinimizeHost32.exe", "LumeMinimizeHost64.exe",
    "LumeMinimize.NOTICE.md", "LumeMinimize.SOURCES.md",
    "WebView2Loader.dll", "WebView2-LICENSE.txt", "WebView2-NOTICE.txt",
    "lume-mpv-stream.dll",
]
DIRS = ["ui", "Assets", "taskbar-runtime"]


def copy_file(source: Path, destination: Path) -> bool:
    """Copy one file, failing loudly instead of renaming a locked target."""
    same = destination.is_file() and filecmp.cmp(source, destination, shallow=False)
    try:
        shutil.copy2(source, destination)
    except PermissionError as exc:
        raise SystemExit(
            f"locked destination, close the owning process and retry: {destination}"
        ) from exc
    except OSError as exc:
        raise SystemExit(f"cannot write destination: {destination} ({exc})") from exc
    return not same


def brand_target(engine_root: Path, script: Path, environment: dict[str, str]) -> None:
    """Apply the visible-brand patch to the engine copy in the install tree."""
    engine_exe = engine_root / "windhawk.exe"
    if not engine_exe.is_file():
        raise SystemExit(f"engine payload missing: {engine_exe}")

    shutil.copy2(BRAND, engine_root / "brand_engine.py")
    if PORTABLE_SETUP.is_file():
        shutil.copy2(PORTABLE_SETUP, engine_root / "portable-setup.ps1")

    targets = [engine_exe]
    for relative in ("Data/Engine/Mods/64", "Data/Engine/Mods/32"):
        mods = engine_root / relative
        if mods.is_dir():
            targets.extend(sorted(mods.glob("*.dll")))
    locales = engine_root / "UI/resources/app/extensions/windhawk/webview/locales"
    if locales.is_dir():
        targets.extend(sorted(locales.rglob("translation.json")))

    for target in targets:
        result = subprocess.run(
            [sys.executable, str(script), str(target)],
            capture_output=True,
            text=True,
            env=environment,
            check=False,
        )
        if result.returncode != 0:
            raise SystemExit(
                f"branding failed for {target}: {result.stdout.strip()} {result.stderr.strip()}"
            )
        print(f"branded {target.relative_to(DST)}: {result.stdout.strip()}")


def main() -> None:
    if not SRC.is_dir():
        raise SystemExit(f"release directory missing: {SRC}")
    if not BRAND.is_file():
        raise SystemExit(f"branding script missing: {BRAND}")

    copied = changed = 0
    for name in BIN:
        source = SRC / name
        if not source.is_file():
            print("SKIP missing in build:", name)
            continue
        changed += int(copy_file(source, DST / name))
        copied += 1

    for name in DIRS:
        source, destination = SRC / name, DST / name
        if not source.is_dir():
            print("SKIP missing dir:", name)
            continue
        try:
            shutil.copytree(source, destination, dirs_exist_ok=True)
        except PermissionError as exc:
            raise SystemExit(
                f"locked destination tree, close the owning process and retry: {destination}"
            ) from exc
        print("synced dir", name)
    print("files copied", copied, "changed", changed)

    environment = os.environ.copy()
    environment["PYTHONDONTWRITEBYTECODE"] = "1"
    brand_target(DST / "engine", BRAND, environment)


if __name__ == "__main__":
    main()
