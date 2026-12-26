"""SYNWAVE-FIRMWARE - the local page of the input module speaks eight languages and hides its key.

Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
"""
from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

PAGE = Path(__file__).resolve().parents[1] / "core" / "input_page"


def read(name: str) -> str:
    return (PAGE / name).read_text(encoding="utf-8")


class InputPage(unittest.TestCase):
    def texts(self) -> dict:
        block = read("input.js").split("const TEXTS = {", 1)[1].split("\n};", 1)[0]
        return json.loads("{" + block + "}")

    def test_eight_languages_with_the_same_texts(self) -> None:
        texts = self.texts()
        self.assertEqual(sorted(texts), sorted(["en", "es", "de", "fr", "it", "ja", "zh", "pt"]))
        for language, table in texts.items():
            self.assertEqual(set(table), set(texts["en"]), language)
            self.assertTrue(all(table.values()), language)

    def test_every_text_that_is_asked_for_exists(self) -> None:
        script = read("input.js")
        asked = set(re.findall(r'\bt\("(\w+)"\)', script))
        asked |= set(re.findall(r'(?:field|section|button)\(\w+, "(\w+)"', script))
        for block in re.findall(r'list\([^\n]*?\[([^\]]+)\]\)', script):
            asked |= set(re.findall(r'"(\w+)"', block))
        self.assertGreater(len(asked), 20)
        self.assertLessEqual(asked, set(self.texts()["en"]))

    def test_the_key_has_an_eye_and_is_not_stored(self) -> None:
        script = read("input.js")
        # A password box is only ever made by field(), which gives it the button that shows and hides it.
        self.assertIn('if (type === "password") eye(label, input);', script)
        self.assertIn('field(access, "key", "password"', script)
        self.assertEqual(re.findall(r'\.type\s*=\s*"password"', script), [])
        self.assertNotRegex(script, r"localStorage|sessionStorage|document\.cookie|innerHTML")

    def test_the_page_has_no_inline_script_or_style(self) -> None:
        self.assertNotRegex(read("input.html"), r'<script>|<style|\sstyle=|\son\w+=|type="password"')


if __name__ == "__main__":
    unittest.main()
