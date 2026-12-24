# Data and formats

## Locations

| File | Content |
|---|---|
| `~/.config/ai-agent-manager/settings.json` | Preferences, with a schema number |
| `~/.config/ai-agent-manager/policy.json` | Additional restrictions of the user |
| `/etc/ai-agent-manager/policy.json` | Policy of the organization |
| `~/.local/share/ai-agent-manager/installs.json` | Managed agents |
| `.../agents/<product>/<version directory>/` | Isolated installations |
| `.../runtimes/` | Private Node.js and Python |
| `.../sessions.sqlite` | Index of the sessions, which can be deleted and rebuilt |
| `.../inventory.json` | Last inventory |
| `.../watch.json` | Dates, sizes and digests of the watched files at the last analysis |
| `.../backups/` | History of the edited files |
| `.../speech/` | Voice engines and their voices, installed on request |
| `.../library/` | Shared skills |
| `.../audit.jsonl` | Audit journal |
| `.../aam.log` | Log, 2 MiB with rotation |

The files are written to a temporary file, then renamed: a crash never leaves half a file. JSON files that contain comments are modified in place, and their comments are kept.

## Catalog

One file by vendor in `catalog/`. A product declares only what is documented by its vendor:

- `install`: registry, package, command, minimal runtime version, or `none` with the reason;
- `auth`: supported methods, environment variables, sign-in arguments, verification request;
- `files`: instructions, skills, commands, subagents, settings, MCP;
- `hooks`: dialect, files, events;
- `sessions`: format, directory, resume, copy and browser arguments;
- `backup`: additional files to export, by group (`instructions`, `settings`, `memories`, `hooks`, `sessions`). They must be inside the directory of the agent.

`Catalog::load` rejects a duplicate identifier, an unknown type, an address that is not HTTPS and an installable product without a package.

## Session index

SQLite database in WAL mode. The tables hold the files (size and date, for the incremental update), the sessions, the messages, the turns, the tools and the modified files. An FTS5 table without diacritics gives the full-text search.

Token rules, identical for every agent:

- `input` excludes the cache; `cacheRead` and `cacheWrite` are apart;
- `output` includes `reasoning`;
- Claude Code repeats the counters of one response on several lines: they are counted once by response identifier;
- Codex and similar agents record running totals: the difference is used.

## Backup archive

`ai-agents-<host>-<yyyyMMdd-HHmmss>.zip` or `.tar.gz`:

```text
manifest.json     schema, date, home directory, agents and versions, SHA-256 of each file
home/...          files relative to the home directory
library/...       shared skills
hooks.json        hooks, imported disabled
```

Credentials (`.credentials.json`, `auth.json`, `.env`, `*.key`, ...) and `.git` directories are refused by the export and by the import. The executable permission of the scripts is kept. The archive is read as a stream, file by file, so that its size is not limited by the memory; the import verifies the checksums again.

The formats of ZIP with AES-256 are read by 7-Zip and libarchive; the old `unzip` program does not support this encryption.

## Repository files

| File | Content |
|---|---|
| `.aam/hooks.json` | Git hooks of the repository, enabled or not |
| `.aam/hooks/` | Dispatcher called by Git (`core.hooksPath`) |

The dispatcher is a POSIX shell script: the repository works on a computer without this application.

## Audit journal

One JSON object by line. `hash` is the SHA-256 of the entry and of the previous hash. `AuditLog::verify` returns the first broken line. The journal reveals a modification by a careless user or program. It does not stop an attacker who rewrites the whole file: send it to a central server for that.
