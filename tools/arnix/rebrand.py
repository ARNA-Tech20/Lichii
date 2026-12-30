#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Arnix: turns a Lichii source tree into the same tree with Arnix's name and colours.

The upstream sync (tools/arnix/sync.sh) runs this on Lichii's tree before it merges, so names
and colours never conflict: both sides of the merge already carry them. Only text a player sees
changes. Code names (the lichii target, namespaces, file names), credits and links to Lichii's
own project stay.

    rebrand.py [ROOT]            rewrite the tree
    rebrand.py --check [ROOT]    list what would change and exit 1 if anything would
"""

import pathlib
import re
import sys

# Text a player sees lives here. Tests that compare such text follow it.
TEXT = [
    "src/lichii/**/*.cpp", "src/lichii/**/*.h", "src/lichii/**/*.ui",
    "src/qt_common/**/*.cpp", "src/qt_common/**/*.h", "src/updater/*.cpp",
    "src/common/logging.cpp", "src/frontend_common/profile_import.cpp",
    "src/tests/qt_*/**/*.cpp",
    "src/android/app/src/main/res/values*/strings.xml",
    "src/android/app/src/main/res/values*/panorama*.xml",
]
COLOURS = [
    "src/lichii/**/*.cpp", "src/lichii/**/*.h", "src/lichii/**/*.ui",
    "src/qt_common/**/*.cpp", "src/tests/qt_*/**/*.cpp",
    "dist/qt_themes/lichii/svg/*.svg", "dist/qt_themes/lichii/style.qss",
]
ASSETS = [
    "src/tests/common/update_checker.cpp", "src/qt_common/discord/activity.h",
    "src/tests/qt_common/discord_ipc.cpp",
]
# Lichii's own services, credits and keys that are stored or read elsewhere keep their name.
KEEP = re.compile(r"zortos|github\.com|https?://|X-Lichii|User-Agent|LICHII|iiDB API Key|\[Lichii\]|\"Lichii/")
KEEP_LINE = re.compile(r"setApplicationName|setOrganizationName")
WORD = re.compile(r"(?<![A-Za-z0-9_])Lichii(?![A-Za-z0-9_])")
STRING = re.compile(r'"(?:\\.|[^"\\\n])*"')

# Pink accents to teal, wherever they are written (#hex, 0xhex, #aarrggbb, rgba()).
ACCENTS = {
    "ff6b95": "2dd4bf", "ff8fae": "5eead4", "2a0a14": "042f2e", "a61e53": "0f766e",
    "97234c": "115e59", "f3b9cd": "99f6e4",
    # The deeper pink of the icons, which carry white marks and show on both themes
    "f0386b": "0d9488", "3a2230": "16302f", "8a5f6c": "5f8a84", "5a2f3d": "2f5a55",
}
WARNING_RED = "ff8a80"
RGB = {"255, 107, 149": "45, 212, 191", "255, 143, 174": "94, 234, 212"}
# Backgrounds and ink: only the theme defines these, so only the theme changes them.
THEME = {
    "0x0b0c10": "0x071216", "0x0d0e14": "0x08161a", "0x090a10": "0x061014",
    "0x12131a": "0x0e1d21", "0x0f1016": "0x0b181c", "0x15161e": "0x112226",
    "0x141620": "0x102125", "0x181a24": "0x13262b", "0x0e0f14": "0x0a171b",
    "0x191a22": "0x0e1d21", "0x0f1420": "0x0a1a1e", "0x171619": "0x0e1719",
    "0x202125": "0x14262a", "0x1e1b1f": "0x122124", "0xf6f4f8": "0xf2f8f7",
    "0xfdfbfe": "0xfbfefd", "0xefecf3": "0xe8f2f0", "0xf3eef8": "0xeef7f5",
    "0xf9f6fa": "0xf7fbfa", "0xefebf2": "0xe7f1ef", "0xe9e4ef": "0xe0ece9",
    "0x211d29": "0x12302e", "0xf2f3f7": "0xe6faf6", "0x3c3547": "0x1f4a46",
    "0xffd37a": "0xfbbf24", "0xc9b3ff": "0xfcd34d", "0x673da3": "0x8a5a00",
}
TEXT_WHITE = ("inline QColor Text() { return Pick(0xffffff,", "inline QColor Text() { return Pick(0xf0fdfa,")


def rename(path: pathlib.Path, text: str) -> str:
    if path.suffix in (".cpp", ".h"):
        def in_string(match: re.Match) -> str:
            literal = match.group(0)
            return literal if KEEP.search(literal) else WORD.sub("Arnix", literal)
        lines = []
        for line in text.split("\n"):
            bare = line.lstrip()
            if bare.startswith(("//", "#include", "*")) or KEEP_LINE.search(line):
                lines.append(line)
            else:
                lines.append(STRING.sub(in_string, line))
        return "\n".join(lines)
    # XML (.ui, Android strings): the text between tags, never names or attributes.
    parts = re.split(r"(<!--.*?-->|<[^>]*>)", text, flags=re.S)
    return "".join(part if part.startswith("<") or KEEP.search(part) else WORD.sub("Arnix", part)
                   for part in parts)


def asset_names(path: pathlib.Path, text: str) -> str:
    # Discord fetches the app's picture from the web: Arnix's own.
    text = text.replace("https://raw.githubusercontent.com/zortos293/Lichii/nx2/dist/lichii.png",
                        "https://raw.githubusercontent.com/ARNA-Tech20/Lichii/arnix/dist/lichii.png")
    # The release files have Arnix's name and come from Arnix's own releases.
    text = re.sub(r'(?<=[/"])lichii-(?=(?:linux|windows|macos)\b|" \+)', "arnix-", text)
    text = re.sub(r'"https://github\.com/zortos293/Lichii/releases/download/" \+ ',
                  "DownloadBase() + ", text)
    return re.sub(r'"https://github\.com/zortos293/Lichii/releases/download/(?=build-|nightly/)',
                  'DownloadBase() + "', text)


def recolour(path: pathlib.Path, text: str) -> str:
    # Lichii marks deleting and clearing with its own pink, so turning that teal made them look like
    # any other button. They get a red of their own.
    text = "\n".join(re.sub(r"ff8fae", WARNING_RED, line, flags=re.I)
                     if re.search(r"destructive", line, re.I) else line
                     for line in text.split("\n"))
    if path.name == "msgbox_critical.svg":  # An error, not an accent
        text = re.sub(r"#(ff6b95|2dd4bf)", f"#{WARNING_RED}", text, flags=re.I)
    if path.name == "style.qss":
        text = re.sub(r'(QPushButton\[kind="destructive"\] \{[^}]*?color: )@accentLight@',
                      r"\1@destructive@", text)
    for old, new in ACCENTS.items():
        text = re.sub(rf"(#|0x|#[0-9a-fA-F]{{2}}){old}\b", rf"\g<1>{new}", text, flags=re.I)
    for old, new in RGB.items():
        text = text.replace(f"({old}", f"({new}")
    if path.as_posix().endswith("src/lichii/spotlight/theme.h"):
        for old, new in THEME.items():
            text = text.replace(old, new)
        text = text.replace(*TEXT_WHITE)
    return text


def main() -> int:
    args = [arg for arg in sys.argv[1:] if arg != "--check"]
    check = "--check" in sys.argv[1:]
    root = pathlib.Path(args[0] if args else ".")
    changed = []
    for globs, change in ((TEXT, rename), (COLOURS, recolour), (ASSETS, asset_names)):
        for path in sorted({p for glob in globs for p in root.glob(glob)}):
            before = path.read_bytes().decode("utf-8")
            after = change(path, before)
            if after != before:
                changed.append(path.relative_to(root).as_posix())
                if not check:
                    path.write_bytes(after.encode("utf-8"))
    for name in sorted(set(changed)):
        print(name)
    return 1 if check and changed else 0


if __name__ == "__main__":
    sys.exit(main())
