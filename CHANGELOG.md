# Changelog

This project follows [Semantic Versioning](https://semver.org).

## Unreleased

- End-of-task announcements: soft sound, desktop notification or voice (Piper, Kokoro, eSpeak NG) with a choice of what is said, by agent, for the computer or for one repository. New `aamctl announce` command; `make deps` also installs the tools they need.
- **Working files** page: inspect the temporary files that Claude Code leaves behind its sessions, preview them, open them in the file manager or in an editor, and delete a selection or everything. The files of running sessions are protected.
- Files changed by the agents while the application is open (sessions, skills, instructions, hooks, MCP servers, agents, extensions, models) are announced above every page, with a dot on the pages concerned and a **Resync** button.
- Each launch shows the last known state at once and offers a resync, instead of analyzing the computer silently.
- The editor shows the new content of the open file after a resync, and warns when unsaved changes would replace it.
- Settings: choice of the default applications, web browser (Firefox, Google Chrome, Chromium…) and terminal, now including Terminator.
- **Resume in the browser** opens the page of the selected session in the browser of the settings. When the organization forbids Remote Control in Claude Code, a notice says so and only the page opens.
- The command that resumes the selected session is displayed under its buttons.
- Search inside a session (Ctrl+F), including the messages that a long conversation hides.
- The wheel over a drop-down list, a date or a number scrolls the page instead of changing the value.
- Tables scroll smoothly, and keep their position and selection when the data is refreshed in the background.

## 1.0.0

First version.

- Catalog of 22 vendors; isolated, user and system-wide installation; sandbox; updates and return to the previous version.
- Analysis of the existing environment at each start, with the changes since the previous one.
- License modes, with API keys in the system keyring.
- Session explorer, usage dashboard, local models.
- Editor for skills and instructions; repository setup; agent hooks, Git hooks and MCP servers.
- AI extensions of VS Code and derived editors.
- Export and import in ZIP (AES-256) or tar.gz: instructions, settings, plugins, memories, plans, hooks with their scripts, and complete sessions.
- Policy, proxy, certificate authorities and audit journal.
- Twelve languages; help in English and French.
- The build always uses the linker of the distribution, even when Homebrew or Conda comes first in `PATH`.
