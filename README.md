# AI Agent Manager

A Linux tray application that installs, configures, checks, updates and moves your AI agents: Claude Code, Codex CLI, Gemini CLI, GitHub Copilot CLI, Mistral Vibe, Qwen Code, OpenCode and the products of 22 vendors. C++23, Qt 6, MIT license.

[![License: MIT](https://img.shields.io/badge/license-MIT-12707c.svg)](LICENSE)

![Dashboard with the installed agents and their usage](docs/assets/screenshots/dashboard.png)

## What it does

- **Finds what you already have**: agents, versions, configuration, editors, models, whatever the tool that installed them. Announces what your agents change meanwhile, with a resync button.
- **Installs agents without touching the system**: private runtime, optional sandbox, return to the previous version.
- **Explores your past sessions**: full-text search in all of them and inside each one, tokens, effort, tools, modified files; resume in a terminal or in the browser.
- **Measures the usage**: by agent, model, directory, period, effort and tool.
- **Prepares repositories**: instructions, skills, agent and Git hooks, MCP servers, with a preview of every change.
- **Edits skills and instructions** with validation and history.
- **Moves everything to another computer**: verified ZIP (optionally encrypted) or tar.gz.
- **Fits a company**: policy, proxy, certificate authorities, audit journal, unattended installation.
- **Twelve languages**, light and dark themes. The help is in English and French.

## Screenshots

| | |
|---|---|
| **Sessions**: search, inspect, resume<br>![Sessions](docs/assets/screenshots/sessions.png) | **Agents and products** of each vendor<br>![Agents and products](docs/assets/screenshots/agents.png) |
| **Repositories**: readiness and setup<br>![Repositories](docs/assets/screenshots/repositories.png) | **Environment**: what is already installed<br>![Environment](docs/assets/screenshots/environment.png) |
| **Backup and transfer**<br>![Backup and transfer](docs/assets/screenshots/backup.png) | **Dark theme**<br>![Dark theme](docs/assets/screenshots/dashboard-dark.png) |

The data of these images is invented (`tools/demo_home.py`). `make screenshots` draws them again.

## Install

```bash
git clone https://github.com/thierryg/ai-agent-installer-linux
cd ai-agent-installer-linux
./install.sh            # for you, in ~/.local
./install.sh --system   # for every user
```

The script detects the distribution and the desktop, installs the missing packages, then asks whether to start with the session and whether to start now. `./uninstall.sh` undoes everything.

Supported: Debian 12+, Ubuntu 22.04+, Linux Mint 21+, Fedora, RHEL 9 and rebuilds, Gentoo. On GNOME, the tray icon needs the *AppIndicator* extension; without it, the window opens from the menu.

## Build

```bash
make              # installs the minimal dependencies if they are missing, then builds
make run
make test
make check-leaks  # every test with AddressSanitizer and LeakSanitizer
make help
```

## Command line

```bash
aamctl list
aamctl install claude-code --mode user
aamctl sessions list "parser" --agent codex
aamctl sessions resume <id>
aamctl export --format tar.gz
```

## Privacy

Nothing is sent anywhere, except the requests to the official registries and to the vendor when you test a key. API keys stay in the keyring of the system.

## Documentation

[Architecture](docs/README.md) · [PDF](docs/AI-Agent-Manager-Architecture.pdf) · [Contributing](CONTRIBUTING.md) · [Changelog](CHANGELOG.md)

## License

```text
MIT License

Copyright (c) 2026 Thierry GAYET

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The names and logos of the vendors belong to their owners and are not covered by this license: see [NOTICE](NOTICE). This project is not affiliated with them.
