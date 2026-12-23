# Dépôts

L'analyse trouve les langages, les commandes de compilation et de test, l'intégration continue et les agents déjà configurés. Le score additionne les points des critères affichés, rien de plus.

## Configuration

Choisissez les agents, puis les éléments voulus :

- **Instructions** : `AGENTS.md` rédigé à partir de l'analyse, auquel le fichier de chaque agent est relié.
- **Sécurité** : protection des fichiers sensibles, `.gitignore`.
- **Hooks d'agent** et **hooks Git** : voir la rubrique *Hooks*.
- **Skills** : relecture, tests, notes de version.
- **Intégrations** : fichier MCP, extensions recommandées.

L'aperçu montre la différence exacte de chaque fichier. Les fichiers existants sont complétés, jamais écrasés. Si une écriture échoue, tout est restauré. Ensuite, relisez avec `git diff` et validez dans Git.
