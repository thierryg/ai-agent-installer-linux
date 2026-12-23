# Backup and transfer

## Export

Choose the content, then the format:

- **ZIP**, which can be encrypted with a password (AES-256);
- **TAR + gzip** (`.tar.gz`), without encryption.

The proposed name holds the name of the computer, the date and the time: `ai-agents-<computer>-20261223-175509.zip`.

API keys and sign-ins are never exported, and the known forms of credentials are masked in the texts. A masking tool cannot recognize every secret: encrypt the archive when it holds sessions.

### What each choice holds

| Choice | Content, with the example of Claude Code |
|---|---|
| Instructions and skills | `CLAUDE.md`, skills, commands, subagents, output styles, rules |
| Settings and MCP servers | `settings.json`, `settings.local.json`, keyboard shortcuts, plugins, MCP servers of `~/.claude.json` |
| Memories | memories of the projects, plans |
| Hooks | hooks of your computer, and the scripts of `~/.claude` that they use |
| Sessions | conversations with their attachments, input history, file history used to go back |

Left out: credentials and private keys, caches, logs, and the state of running processes. A script used by a hook but stored elsewhere is reported during the export: copy it yourself.

With sessions, allow about one minute and 500 MB of archive for each gigabyte.

## Import

The archive is verified (integrity of each file, no path outside your home directory), then you see every file: *New*, *Identical* or *Different*. By default the different files are kept as they are. If you replace them, a copy named `.aam-backup-<date>` is kept.

The home directory is adapted automatically. If your projects moved, add lines such as `/home/old/work = /srv/projects`, so that the sessions can be resumed at their new place.

Hooks are imported disabled. Agents are not installed by the import: install them in *Agents and products*, then enter your keys in *Licenses*.

In a terminal: `aamctl export`, `aamctl export --format tar.gz`, `aamctl import file.zip`. The variable `AAM_PASSPHRASE` holds the password.
