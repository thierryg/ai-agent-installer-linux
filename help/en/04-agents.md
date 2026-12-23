# Agents and products

The catalog lists every product of each vendor. Products that cannot be installed on Linux say why and link to the official page.

## Installation modes

| Mode | Where | When to use it |
|---|---|---|
| Isolated | private directory with its own runtime | default: no effect on the system |
| For me | same, plus a command in `~/.local/bin` | you type the command in a terminal |
| For every user | `/opt` and `/usr/local/bin` | shared computer; asks the administrator password, and needs Node.js or Python from the distribution |

Packages come only from the official npm and PyPI registries. When Node.js or Python is missing or too old, a private copy is downloaded from the official site and its checksum is verified.

## Sandbox

With **Run in a sandbox**, the agent is started through Bubblewrap: the system is read-only, and in your home directory it only sees the current project and its own files. On Ubuntu 24.04 and later, AppArmor may forbid Bubblewrap; the health check tells you.

## Update, return, uninstall

An update is installed next to the current version, tested, then activated. If anything fails, the current version stays. **Return to** goes back to the previous version. **Uninstall** removes the program and keeps your settings and sessions.

Agents installed by another tool are shown but never modified: the details give the command that updates them.
