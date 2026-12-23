# Command line

`aamctl` offers the functions of the application in a terminal and in scripts.

```
aamctl list                             installed agents
aamctl install claude-code --mode user
aamctl run claude-code -- --help        start with its key and settings
aamctl updates --apply
aamctl check
aamctl scan --json

aamctl sessions list "parser" --agent codex --from 2026-12-01
aamctl sessions stats --by model
aamctl sessions resume <id>             the beginning of the ID is enough

aamctl repository scan
aamctl repository setup --features instructions,git-secrets --yes
aamctl export --format tar.gz
aamctl import archive.tar.gz            shows the changes; add --yes to import
```

Exit codes: 0 success, 1 failure, 2 invalid usage, 10 updates available with `--exit-code`.

`aamctl --help` lists every option. `--debug` shows the detailed messages.
