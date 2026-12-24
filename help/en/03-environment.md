# Environment

This page describes what exists on the computer, including what you did by hand: agents, runtimes, configuration files, sign-ins, API key variables, skills, hooks, MCP servers, editors, extensions, models and repositories.

## Changes

Each start of the application shows the last known state and offers a **Resync**. **Analyze again** does the same at any time. The result is compared with the previous one, and the table shows what was added, removed or modified in between.

## Changes made while the application is open

Your agents keep writing files. While the window is visible, the application looks every 20 seconds for new, modified or removed sessions, skills, instructions, settings, hooks, MCP servers, agents, extensions and models.

- A banner above the page counts the changes. Point at it to see the names.
- A dot marks the pages concerned in the sidebar.
- **Resync** reads the changes. **Later** hides the banner until something else changes.

A new session is announced at once. A session that is being written is announced again after one minute without activity. What you change in this application is not announced.

## Agents that are recognized

Every product of the catalog that provides a command is recognized, as well as other known tools (Aider, Goose, Amp, Kiro, Continue, Cursor, Windsurf, ...). The *Source* column tells how each one was installed: npm, pipx, uv, distribution package, vendor installer, this application.

## Privacy

The analysis is read-only and sends nothing. Credential files are only checked for existence. For the variables, only the name and the file are kept, never the value.
