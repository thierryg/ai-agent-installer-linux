# Changelog

This project follows [Semantic Versioning](https://semver.org).

## Unreleased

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
