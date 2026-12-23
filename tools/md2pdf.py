#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Assemble docs/NN-*.md into one PDF.

Steps: Mermaid diagrams -> PNG (cached), links between chapters -> anchors,
pandoc -> HTML, WeasyPrint -> PDF.

Needs Python 3.9 (standard library), pandoc and WeasyPrint. A new or modified diagram
also needs mmdc (mermaid-cli), or Docker to run its official image.

    python3 tools/md2pdf.py [-o FILE] [--keep-html] [--diagrams-only]

Exit codes: 0 success, 1 conversion failure, 2 missing dependency.
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
DIAGRAMS = DOCS / "assets" / "diagrams"
CSS = ROOT / "tools" / "pdf.css"
OUTPUT = DOCS / "AI-Agent-Manager-Architecture.pdf"
IMAGE = "minlag/mermaid-cli:latest"
MERMAID = re.compile(r"^```mermaid[ \t]*\n(.*?)^```[ \t]*$", re.S | re.M)
THEME = ('{"theme":"base","themeVariables":{"primaryColor":"#e3f1f2","primaryBorderColor":"#12707c",'
         '"primaryTextColor":"#1b2333","lineColor":"#52616b","noteBkgColor":"#fff7e0","fontFamily":"DejaVu Sans, sans-serif"}}')


class Failure(Exception):
    def __init__(self, message: str, code: int = 1) -> None:
        super().__init__(message)
        self.code = code


def run(command: list[str], timeout: int = 300) -> None:
    result = subprocess.run(command, capture_output=True, text=True, timeout=timeout, check=False)
    if result.returncode:
        raise Failure(f"{command[0]} failed:\n{(result.stderr or result.stdout).strip()[-1500:]}")


def picture(code: str) -> Path:
    digest = hashlib.sha256((THEME + code.strip()).encode()).hexdigest()[:16]
    return DIAGRAMS / f"{digest}.png"


def draw(code: str) -> None:
    """Draw one diagram, in a private directory, then move it to the cache."""
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        work.chmod(0o777)  # The container runs with another user id.
        (work / "d.mmd").write_text(code, "utf-8")
        (work / "theme.json").write_text(THEME, "utf-8")
        options = ["-b", "white", "-s", "2", "-q"]
        if shutil.which("mmdc"):
            run(["mmdc", "-i", f"{work}/d.mmd", "-o", f"{work}/d.png", "-c", f"{work}/theme.json", *options])
        elif shutil.which("docker"):
            run(["docker", "run", "--rm", "--network=none", "-u", f"{os.getuid()}:{os.getgid()}", "-v", f"{work}:/data",
                 IMAGE, "-i", "/data/d.mmd", "-o", "/data/d.png", "-c", "/data/theme.json", *options])
        else:
            raise Failure("a diagram changed: install mmdc (npm install -g @mermaid-js/mermaid-cli) or Docker", 2)
        DIAGRAMS.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(work / "d.png", picture(code))


def update_diagrams(sources: list[str]) -> int:
    codes = [code for source in sources for code in MERMAID.findall(source)]
    missing = [code for code in codes if not picture(code).exists()]
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(draw, missing))
    wanted = {picture(code).name for code in codes}
    for old in DIAGRAMS.glob("*.png"):
        if old.name not in wanted:
            old.unlink()
    return len(codes)


def prepare(path: Path, text: str) -> str:
    text = re.sub(r"^# (.+)$", lambda m: f"# {m[1]} {{#chapter-{path.stem} .chapter}}", text, count=1, flags=re.M)
    text = MERMAID.sub(lambda m: f'<figure class="diagram"><img src="{picture(m[1]).as_uri()}" alt="Diagram"></figure>', text)
    return re.sub(r"\]\((\d\d-[\w-]+)\.md(#[\w-]+)?\)", lambda m: f"]({m[2] or '#chapter-' + m[1]})", text)


def cover(version: str) -> str:
    today = datetime.date.today()
    return ('<section class="cover"><div class="cover-kicker">Architecture and design</div>'
            '<h1 class="cover-title">AI Agent Manager</h1>'
            '<div class="cover-subtitle">Layers, class and sequence diagrams, data formats, security, tests and packaging</div>'
            f'<div class="cover-meta">Version {html.escape(version)}<br>{today:%Y-%m-%d} · MIT License</div></section>')


def convert(output: Path, keep_html: bool, diagrams_only: bool) -> None:
    chapters = sorted(DOCS.glob("[0-9][0-9]-*.md"))
    if not chapters:
        raise Failure(f"no chapter in {DOCS}")
    sources = [path.read_text("utf-8") for path in chapters]
    count = update_diagrams(sources)
    print(f"{len(chapters)} chapters, {count} diagrams")
    if diagrams_only:
        return
    for tool in ("pandoc", "weasyprint"):
        if not shutil.which(tool):
            raise Failure(f"{tool} is not installed (run: make deps-dev)", 2)
    with tempfile.TemporaryDirectory() as name:
        markdown, page = Path(name) / "all.md", Path(name) / "all.html"
        markdown.write_text("\n\n".join(map(prepare, chapters, sources)), "utf-8")
        run(["pandoc", str(markdown), "-o", str(page), "-f", "markdown+gfm_auto_identifiers+pipe_tables-implicit_figures",
             "-t", "html5", "--standalone", "--toc", "--toc-depth=2", "--metadata", "title=AI Agent Manager",
             "--metadata", "lang=en-US", "--css", CSS.as_uri()])
        text = page.read_text("utf-8")
        text = re.sub(r'<header id="title-block-header">.*?</header>',
                      cover((ROOT / "VERSION").read_text().strip()) + '<h1 class="toc-title">Contents</h1>', text, count=1, flags=re.S)
        page.write_text(text, "utf-8")
        if keep_html:
            shutil.copyfile(page, output.with_suffix(".html"))
        run(["weasyprint", str(page), str(output)])
    print(f"{output} ({output.stat().st_size // 1024} KiB)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Assemble docs/NN-*.md into one PDF.")
    parser.add_argument("-o", "--output", type=Path, default=OUTPUT)
    parser.add_argument("--keep-html", action="store_true")
    parser.add_argument("--diagrams-only", action="store_true")
    options = parser.parse_args()
    try:
        convert(options.output.resolve(), options.keep_html, options.diagrams_only)
    except Failure as failure:
        print(f"error: {failure}", file=sys.stderr)
        return failure.code
    except subprocess.TimeoutExpired as expired:
        print(f"error: {expired.cmd[0]} did not finish in time", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
