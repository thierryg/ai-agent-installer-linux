# Overview

## Purpose

AI Agent Manager is a Linux desktop application that installs, configures, verifies, updates and moves AI agents. It lives in the notification area and opens a configuration window. The `aamctl` command gives the same functions to scripts.

It serves two kinds of users with the same program:

- an engineer alone on a personal computer, who wants a simple tool with safe default values;
- a company, which needs rules, a proxy, its own certificate authorities, an audit journal and unattended deployment.

## Principles

| Principle | Consequence in the code |
|---|---|
| Never pretend | A product without a verified Linux installation method is not installable: the catalog says why and gives the official link. |
| Discover before acting | The computer is analyzed at the first launch; each start then offers a resync, and later changes are announced. What was installed by hand is shown, never modified. |
| Reversible changes | Installations are transactions. Updates keep the previous version. Edited files have a history. |
| No secret on disk | API keys go to the system keyring. Exports and logs are redacted. |
| No blocked interface | Every file, process and network operation runs in a worker thread and can be cancelled. |
| Data over code | Vendors, products, editors, translations and help are files, not code. |

## Functions

| Domain | Function |
|---|---|
| Agents | Catalog of 22 vendors, three installation modes, optional sandbox, update, return to the previous version |
| Licenses | API key, personal, team and enterprise subscriptions, cloud providers |
| Files | Instructions, skills, commands, subagents, settings and memories of every agent, with validation and history |
| Repositories | Analysis, readiness score, à-la-carte setup, agent hooks, Git hooks, MCP servers |
| Sessions | Full-text search, tokens, effort, tools, modified files, resume in a terminal or in the browser |
| Statistics | Usage by period, model, agent, directory, effort and tool; local models |
| Editors | AI extensions of VS Code, VSCodium and derived editors |
| Migration | ZIP (optionally encrypted) or tar.gz archive with verified content |
| Enterprise | Policy, proxy, certificate authorities, audit journal |

## Known limits

- The numbers of tokens come from the files written by the agents. They are not an invoice.
- A session stored only on the servers of a vendor is neither indexed nor exported.
- The policy governs the actions of this application. It does not prevent a user from running other programs.
- The names and logos of the vendors remain their property: see `NOTICE`.

## Platforms

| Distribution | Compiler used |
|---|---|
| Debian 12, 13 | default GCC |
| Ubuntu 22.04 / Linux Mint 21 | `g++-12` package |
| Ubuntu 24.04 / Linux Mint 22 | default GCC |
| Fedora | default GCC |
| RHEL 9 and rebuilds | `gcc-toolset-13`; Qt 6 from EPEL |
| Gentoo | GCC 12 or later |

[Testing](07-testing.md) states what is verified automatically and what is not.
