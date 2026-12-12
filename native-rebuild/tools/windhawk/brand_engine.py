"""Rebrand user-visible strings in bundled Windhawk binaries and locale files.

Fixed-width UTF-16 strings and locale JSON display values are patched. Service
names, registry paths, module IDs, URLs and protocol strings are deliberately
left alone: windhawk.exe looks up its own Windows service by the literal name
"Windhawk".

Usage:
    python brand_engine.py D:\\Nova\\engine\\windhawk.exe
    python brand_engine.py D:\\Nova\\UI\\locales\\en\\translation.json
"""
from pathlib import Path
import json
import os
import shutil
import sys
import time
from typing import Optional, Tuple


def pad(new: bytes, size: int) -> bytes:
    """Keep the original byte length; an early NUL shortens the C string."""
    if len(new) > size:
        raise ValueError("replacement is longer than the original")
    if len(new) == size:
        return new
    return new + b"\x00\x00" + b" \x00" * ((size - len(new)) // 2 - 1)


def write_patched(path: Path, data: bytes) -> Optional[Path]:
    """Write a patched binary, moving a loaded original aside when necessary."""
    backup = path.with_name(path.name + ".before-branding")
    try:
        path.write_bytes(data)
        return None
    except PermissionError:
        # Loaded DLLs usually permit rename even though they deny write-truncate.
        # Preserve the original first, then atomically publish the patched file at
        # the original path so the engine can load it on the next start.
        if not backup.exists():
            shutil.copy2(path, backup)
        stale = path.with_name(path.name + ".stale-" + time.strftime("%Y%m%d-%H%M%S"))
        suffix = 1
        while stale.exists():
            stale = path.with_name(path.name + f".stale-{time.strftime('%Y%m%d-%H%M%S')}-{suffix}")
            suffix += 1
        os.rename(path, stale)
        try:
            path.write_bytes(data)
        except Exception:
            os.rename(stale, path)
            raise
        return stale


def brand(path: Path) -> Tuple[int, Optional[Path]]:
    data = bytearray(path.read_bytes())
    targets = [
        # Window titles and the most common visible tool/error strings.
        " - Windhawk",
        "Windhawk error",
        "打开Windhawk",
        "&Open Windhawk",
        "Open &Windhawk",
        "Open Windhawk",
        "E&xit Windhawk",
        "Exit Windhawk",
        "Windhawk Toolkit",
        "Windhawk toolkit",
        "Could not initialize Windhawk",
        "Could not open the update page, please update Windhawk manually",
        "A new version of Windhawk is available",
        "Windhawk will exit and all mods will be unloaded.",
        "Windows is running in safe mode. Would you like to enable safe mode in Windhawk?",
        "System instability was detected, which might be caused by one of the Windhawk mods.",
        "%s is part of Windhawk and is not meant to be run directly.",
        "Running the %s mod failed. Make sure that Windhawk is running and that %s is not excluded.",
        "Windhawk Desktop Glass Widgets",
        "Open this mod's Settings page in Windhawk",
        "有新版本的 Windhawk 可供更新",
    ]
    changed = 0
    for text in targets:
        old = text.encode("utf-16le")
        new = text.replace("Windhawk", "Nova").encode("utf-16le")
        offset = 0
        while True:
            index = data.find(old, offset)
            if index < 0:
                break
            data[index:index + len(old)] = pad(new, len(old))
            offset = index + len(old)
            changed += 1
    stale = write_patched(path, bytes(data)) if changed else None
    return changed, stale


def brand_json(path: Path) -> Tuple[int, Optional[Path]]:
    """Rebrand display values in a locale JSON without touching keys or URLs."""
    original = path.read_text(encoding="utf-8")
    payload = json.loads(original)
    changed = 0

    def visit(node):
        nonlocal changed
        if isinstance(node, str):
            lowered = node.lower()
            if "windhawk" not in lowered:
                return node
            if "http://" in lowered or "https://" in lowered or "windhawk.net" in lowered:
                return node
            if "windhawk_" in lowered or "${env:" in lowered:
                return node
            changed += 1
            return node.replace("Windhawk", "Nova").replace("windhawk", "nova")
        if isinstance(node, list):
            return [visit(item) for item in node]
        if isinstance(node, dict):
            return {key: visit(value) for key, value in node.items()}
        return node

    patched = json.dumps(visit(payload), ensure_ascii=False, indent=2) + "\n"
    stale = write_patched(path, patched.encode("utf-8")) if changed else None
    return changed, stale


def brand_file(path: Path) -> Tuple[int, Optional[Path]]:
    return brand_json(path) if path.suffix.lower() == ".json" else brand(path)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: brand_engine.py <windhawk.exe>")
    target = Path(sys.argv[1])
    changed, stale = brand_file(target)
    print(f"patched {changed} string(s) in {target}")
    if stale is not None:
        print(f"loaded original moved aside -> {stale.name}")
