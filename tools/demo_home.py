#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Create a home directory with invented agents, sessions and models, for the screenshots.

    python3 tools/demo_home.py DIRECTORY      (must be empty or absent)

Nothing is real: the "agents" are scripts that only print a version number.
"""
import datetime as dt
import json
import random
import subprocess
import sys
from pathlib import Path

TASKS = [("weather-api", "Add retry with backoff to the forecast client"), ("weather-api", "Fix the time zone of hourly forecasts"),
         ("weather-api", "Write unit tests for the cache"), ("weather-api", "Explain the rate limiter"),
         ("photo-sorter", "Sort pictures by capture date"), ("photo-sorter", "Read EXIF data without loading the image"),
         ("photo-sorter", "Speed up duplicate detection"), ("home-lab", "Review the Ansible playbook"),
         ("home-lab", "Migrate the services to Podman"), ("home-lab", "Add a backup timer")]
FILES = {"weather-api": "src/client.py", "photo-sorter": "src/main.rs", "home-lab": "site.yml"}


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, "utf-8")


def lines(items: list) -> str:
    return "".join(json.dumps(item) + "\n" for item in items)


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    home = Path(sys.argv[1]).resolve()
    if home.exists() and any(home.iterdir()):
        print(f"{home} is not empty", file=sys.stderr)
        return 1
    rng = random.Random(7)
    now = dt.datetime.now(dt.timezone.utc).replace(microsecond=0)

    for command, version in (("claude", "2.1.357 (Claude Code)"), ("codex", "codex-cli 0.180.0"), ("gemini", "0.74.1")):
        write(home / ".local/bin" / command, f"#!/bin/sh\necho '{version}'\n")
        (home / ".local/bin" / command).chmod(0o755)

    for project, body in (("weather-api", "[project]\nname = 'weather-api'\n"), ("photo-sorter", ""), ("home-lab", "")):
        root = home / "projects" / project
        write(root / "README.md", f"# {project}\n")
        write(root / FILES[project], "\n" * 40)
        if body:
            write(root / "pyproject.toml", body)
            write(root / "tests/test_client.py", "def test_client():\n    pass\n")
        subprocess.run(["git", "init", "-q", "-b", "main", str(root)], check=True)
    write(home / "projects/weather-api/AGENTS.md", "# weather-api\n\nRun `pytest` before you finish.\n")

    for number in range(64):
        project, title = TASKS[number % len(TASKS)]
        directory = str(home / "projects" / project)
        start = now - dt.timedelta(days=int(28 * rng.random() ** 1.3), minutes=rng.randint(40, 600))
        effort = rng.choice(["medium", "high", "high", "xhigh"])
        uid = f"{rng.getrandbits(32):08x}-{rng.getrandbits(16):04x}-4{rng.getrandbits(12):03x}-a{rng.getrandbits(12):03x}-{rng.getrandbits(48):012x}"
        stamp = lambda n: (start + dt.timedelta(seconds=75 * n)).strftime("%Y-%m-%dT%H:%M:%S.000Z")
        turns = rng.randint(3, 14)
        if number % 4 == 3:
            rows = [{"timestamp": stamp(0), "type": "session_meta", "payload": {"id": uid, "cwd": directory, "cli_version": "0.180.0", "git": {"branch": "main"}}},
                    {"timestamp": stamp(0), "type": "turn_context", "payload": {"model": "gpt-codex", "effort": effort}},
                    {"timestamp": stamp(0), "type": "event_msg", "payload": {"type": "user_message", "message": title}}]
            used = cached = out = 0
            for n in range(1, turns):
                used += rng.randint(3000, 16000); cached = int(used * .6); out += rng.randint(300, 2600)
                rows.append({"timestamp": stamp(n), "type": "event_msg", "payload": {"type": "token_count", "info": {"total_token_usage": {
                    "input_tokens": used, "cached_input_tokens": cached, "output_tokens": out, "total_tokens": used + out}}}})
            write(home / f".codex/sessions/{start:%Y/%m/%d}/rollout-{start:%Y-%m-%dT%H-%M-%S}-{uid}.jsonl", lines(rows))
            continue
        rows = [{"type": "user", "sessionId": uid, "timestamp": stamp(0), "cwd": directory, "gitBranch": "main", "version": "2.1.357",
                 "message": {"role": "user", "content": title}}]
        model = rng.choice(["claude-opus-5-6", "claude-sonnet-5-6", "claude-sonnet-5-6"])
        for n in range(1, turns):
            tool = rng.choice(["Read", "Edit", "Bash", "Grep"])
            block = {"type": "tool_use", "name": tool, "input": {"file_path": f"{directory}/{FILES[project]}"} if tool in ("Read", "Edit") else {}}
            rows.append({"type": "assistant", "sessionId": uid, "timestamp": stamp(n), "cwd": directory, "effort": effort,
                         "message": {"id": f"{uid}-{n}", "model": model, "content": [{"type": "text", "text": "I read the module, changed it and ran the tests."}, block],
                                     "usage": {"input_tokens": rng.randint(200, 3000), "output_tokens": rng.randint(300, 3200),
                                               "cache_read_input_tokens": rng.randint(8000, 40000), "cache_creation_input_tokens": rng.randint(500, 5000)}}})
        write(home / ".claude/projects" / directory.replace("/", "-") / f"{uid}.jsonl", lines(rows))

    write(home / ".claude/settings.json", json.dumps({"hooks": {"PostToolUse": [{"matcher": "Edit", "hooks": [{"type": "command", "command": "ruff format --quiet ."}]}]}}))
    write(home / ".claude/CLAUDE.md", "# Preferences\n\n- Answer briefly.\n- Run the tests before you finish.\n")
    write(home / ".claude/skills/release-notes/SKILL.md", "---\nname: release-notes\ndescription: Write release notes from the Git history. Use before a release.\n---\n\n# Release notes\n\n1. Read the commits since the last tag.\n2. Group them by theme.\n")
    write(home / ".codex/config.toml", "")
    write(home / ".gemini/settings.json", "{}")
    for model, tag, size in (("qwen3-coder", "30b", 18_600_000_000), ("mistral-small", "24b", 14_300_000_000)):
        write(home / f".ollama/models/manifests/registry.ollama.ai/library/{model}/{tag}", json.dumps({"layers": [{"size": size}]}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
