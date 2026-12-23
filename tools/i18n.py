#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Extract the interface strings and check the translation files.

Usage: i18n.py list            Print every translatable string as JSON.
       i18n.py check           Fail when a language misses a string or breaks a placeholder.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LANGUAGES = ["fr", "de", "nl", "es", "it", "pt", "id", "zh-Hant", "ja", "ru", "ko"]
LITERAL = r'"((?:[^"\\]|\\.)*)"'
CALL = re.compile(r"\bT\(\s*((?:%s\s*)+)\)" % LITERAL)


def unescape(text: str) -> str:
    return text.replace('\\"', '"').replace("\\n", "\n").replace("\\\\", "\\")


def literals(code: str) -> list[str]:
    return [unescape(part) for part in re.findall(LITERAL, code)]


def extract() -> list[str]:
    """Strings passed to T(), plus the core and registry tables shown through T()."""
    found: dict[str, None] = {}
    for path in sorted((ROOT / "src/ui").glob("*.cpp")):
        text = path.read_text(encoding="utf-8")
        for match in CALL.finditer(text):
            found["".join(literals(match.group(1)))] = None
        if path.name == "Shell.cpp":
            for group, title in re.findall(r'\{"[a-z]+", "([^"]+)", "([^"]+)", "[a-z0-9-]+", create', text):
                found[group] = None
                found[title] = None
        if path.name == "PagesOverview.cpp":
            table = re.search(r"names = \{(.*?)\};", text, re.S)
            for name in re.findall(r'\{"[a-z]+", "([^"]+)"\}', table.group(1)):
                found[name] = None
    features = (ROOT / "src/repo/RepoConfigurator.cpp").read_text(encoding="utf-8")
    for line in re.findall(r'^\s+\{"[a-z-]+", (".*"), (?:true|false)\}', features, re.M):
        for text in literals(line):
            found[text] = None
    scanner = (ROOT / "src/repo/RepoScanner.cpp").read_text(encoding="utf-8")
    for text in re.findall(r'\{"[a-z-]+", QStringLiteral\("([^"]+)"\), \d+', scanner):
        found[text] = None
    return list(found)


def placeholders(text: str) -> list[str]:
    return sorted(re.findall(r"%\d", text))


def check() -> int:
    strings = extract()
    errors = 0
    for language in LANGUAGES:
        path = ROOT / "translations" / f"{language}.json"
        table = json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}
        for text in strings:
            if not table.get(text):
                print(f"{language}: missing: {text!r}")
                errors += 1
            elif placeholders(text) != placeholders(table[text]):
                print(f"{language}: placeholders differ: {text!r} -> {table[text]!r}")
                errors += 1
        for text in table.keys() - set(strings):
            print(f"{language}: unused: {text!r}")
            errors += 1
    print(f"{len(strings)} strings, {len(LANGUAGES)} languages, {errors} problems")
    return 1 if errors else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["list"]:
        print(json.dumps(extract(), ensure_ascii=False, indent=0))
    elif sys.argv[1:] == ["check"]:
        sys.exit(check())
    else:
        sys.exit(__doc__)
