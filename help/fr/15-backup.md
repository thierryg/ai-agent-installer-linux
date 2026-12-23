# Sauvegarde et transfert

## Exporter

Choisissez le contenu, puis le format :

- **ZIP**, qui peut être chiffré par un mot de passe (AES-256) ;
- **TAR + gzip** (`.tar.gz`), sans chiffrement.

Le nom proposé contient le nom de l'ordinateur, la date et l'heure : `ai-agents-<ordinateur>-20261223-175509.zip`.

Les clés API et les connexions ne sont jamais exportées, et les formes connues d'identifiants sont masquées dans les textes. Aucun masquage ne reconnaît tous les secrets : chiffrez l'archive si elle contient des sessions.

### Contenu de chaque choix

| Choix | Contenu, avec l'exemple de Claude Code |
|---|---|
| Instructions et skills | `CLAUDE.md`, skills, commandes, sous-agents, styles de réponse, règles |
| Paramètres et serveurs MCP | `settings.json`, `settings.local.json`, raccourcis clavier, plugins, serveurs MCP de `~/.claude.json` |
| Mémoires | mémoires des projets, plans |
| Hooks | hooks de l'ordinateur, et les scripts de `~/.claude` qu'ils utilisent |
| Sessions | conversations et leurs pièces jointes, historique de saisie, historique des fichiers utilisé pour revenir en arrière |

Exclus : identifiants et clés privées, caches, journaux, état des processus en cours. Un script utilisé par un hook mais rangé ailleurs est signalé pendant l'export : copiez-le vous-même.

Avec les sessions, comptez environ une minute et 500 Mo d'archive par gigaoctet.

## Importer

L'archive est vérifiée (intégrité de chaque fichier, aucun chemin hors de votre dossier personnel), puis chaque fichier est affiché : nouveau, identique ou différent. Par défaut, les fichiers différents sont conservés tels quels. Si vous les remplacez, une copie nommée `.aam-backup-<date>` est gardée.

Le dossier personnel est adapté automatiquement. Si vos projets ont changé de place, ajoutez des lignes comme `/home/ancien/travail = /srv/projets`, pour que les sessions puissent être reprises à leur nouvel emplacement.

Les hooks sont importés désactivés. L'import n'installe pas les agents : installez-les depuis le catalogue, puis saisissez vos clés dans les licences.

Dans un terminal : `aamctl export`, `aamctl export --format tar.gz`, `aamctl import fichier.zip`. La variable `AAM_PASSPHRASE` contient le mot de passe.
