# SPDX-License-Identifier: GPL-3.0-or-later
"""Arnix: its Malay texts keep up with the English ones, on PC and on Android.

A text that is changed in the code silently falls back to English, so the build has to say so."""

import re
import unittest
import xml.etree.ElementTree as ElementTree
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RESOURCES = ROOT / "src/android/app/src/main/res"
# Where the English texts are
SOURCES = ("src/lichii", "src/qt_common", "src/frontend_common")


def literals(text):
    """Every C++ string in `text`, adjacent ones joined as the compiler does."""
    escapes = {"n": "\n", "t": "\t", '"': '"', "\\": "\\", "'": "'"}
    for match in re.finditer(r'"(?:[^"\\\n]|\\.)*"(?:\s*"(?:[^"\\\n]|\\.)*")*', text):
        parts = re.findall(r'"((?:[^"\\\n]|\\.)*)"', match.group(0))
        yield re.sub(r"\\(.)", lambda m: escapes.get(m.group(1), m.group(1)), "".join(parts))


def android_strings(folder):
    root = ElementTree.parse(RESOURCES / folder / "strings.xml").getroot()
    return {
        item.get("name"): "".join(item.itertext())
        for item in root
        if item.tag in ("string", "plurals") and item.get("name").startswith("arnix_")
    }


class MalayTest(unittest.TestCase):
    def test_pc_texts_are_still_in_the_code(self):
        known = set()
        for folder in SOURCES:
            for file in (ROOT / folder).rglob("*.cpp"):
                known.update(literals(file.read_text(encoding="utf-8", errors="replace")))
        # "<reason>: {}" is translated without its detail.
        known.update(text[: -len(": {}")] for text in list(known) if text.endswith(": {}"))
        tree = ElementTree.parse(ROOT / "dist/languages/ms.ts").getroot()
        stale = [
            source.text for source in tree.iter("source") if source.text not in known
        ]
        self.assertEqual(stale, [])

    def test_pc_placeholders_match(self):
        for message in ElementTree.parse(ROOT / "dist/languages/ms.ts").getroot().iter("message"):
            source = message.find("source").text
            translation = "".join(message.find("translation").itertext())
            with self.subTest(source=source):
                self.assertEqual(
                    sorted(set(re.findall(r"%(?:\d|n)", source))),
                    sorted(set(re.findall(r"%(?:\d|n)", translation))),
                )

    def test_android_texts_match(self):
        english = android_strings("values")
        malay = android_strings("values-ms")
        self.assertEqual(sorted(english), sorted(malay))
        for name, text in english.items():
            with self.subTest(name=name):
                self.assertEqual(
                    set(re.findall(r"%\d\$[sd]|%d", text)),
                    set(re.findall(r"%\d\$[sd]|%d", malay[name])),
                )


if __name__ == "__main__":
    unittest.main()
