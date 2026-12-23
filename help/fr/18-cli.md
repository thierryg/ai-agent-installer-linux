# Ligne de commande

`aamctl` offre les fonctions de l'application dans un terminal et dans des scripts.

```
aamctl list                             agents installés
aamctl install claude-code --mode user
aamctl run claude-code -- --help        lancement avec sa clé et ses réglages
aamctl updates --apply
aamctl check
aamctl scan --json

aamctl sessions list "parser" --agent codex --from 2026-12-01
aamctl sessions stats --by model
aamctl sessions resume <id>             le début de l'identifiant suffit

aamctl repository scan
aamctl repository setup --features instructions,git-secrets --yes
aamctl export --format tar.gz
aamctl import archive.tar.gz            montre les changements ; ajoutez --yes pour importer
```

Codes de sortie : 0 succès, 1 échec, 2 utilisation incorrecte, 10 mises à jour disponibles avec `--exit-code`.

`aamctl --help` liste toutes les options. `--debug` affiche les messages détaillés.
