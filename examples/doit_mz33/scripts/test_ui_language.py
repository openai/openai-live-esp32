"""检查屏幕文案、格式占位符和 C/C++ 语言头的一致性。"""
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from gen_lang import render_header

ROOT = Path(__file__).resolve().parents[1]
LOCALES = ROOT / "main/assets/locales"


def strings(lang):
    return json.loads((LOCALES / lang / "language.json").read_text(encoding="utf-8"))["strings"]


class UiLanguageTest(unittest.TestCase):
    def test_page_strings(self):
        keys = set()
        for page in (ROOT / "ui/page").glob("*/*.c"):
            if page.name.startswith("font_"):
                continue
            source = page.read_text(encoding="utf-8")
            keys.update(re.findall(r"\bUI_([A-Z0-9_]+)\b", source))
        en = strings("en-US")
        zh = strings("zh-CN")
        self.assertTrue(keys)
        self.assertFalse(keys - en.keys())
        self.assertFalse(keys - zh.keys())
        for key in keys:
            self.assertTrue(en[key] and zh[key], key)
            self.assertNotRegex(en[key], r"[一-龥]")
            self.assertEqual(re.findall(r"%.", en[key]), re.findall(r"%.", zh[key]), key)

    def test_generated_headers(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "lang_config.h"
            for lang in ("en-US", "zh-CN", "ja-JP"):
                # 日语尚未翻译新页面，已有状态应保留日语，其余回退到英文。
                subprocess.run([
                    sys.executable, str(ROOT / "scripts/gen_lang_fix.py"),
                    "--input", str(LOCALES / lang / "language.json"),
                    "--input_fix", str(ROOT / "firmware/_common/assets_fix" / lang / "language.json"),
                    "--output", str(out)
                ], check=True, stdout=subprocess.DEVNULL)
                expected = strings("en-US") | strings(lang)
                header = out.read_text(encoding="utf-8")
                for key in ("SETTINGS", "LISTENING", "SPEAKING", "STANDBY", "CONNECTING", "WIFI_CONFIG_MODE"):
                    literal = json.dumps(expected[key], ensure_ascii=False)
                    self.assertIn(f"#define UI_{key} {literal}\n", header)
                    self.assertIn(f"constexpr const char* {key} = {literal};", header)

    def test_literal_escaping(self):
        header = render_header("en-US", {"TEST": 'Line 1\n"hello"\\'}, [])
        self.assertIn(r'#define UI_TEST "Line 1\n\"hello\"\\"', header)


if __name__ == "__main__":
    unittest.main()
