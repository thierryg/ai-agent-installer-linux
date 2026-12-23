# Hooks

Un hook est une commande exécutée automatiquement : quand un agent va utiliser un outil, termine son tour ou démarre une session, ou quand Git enregistre ou envoie des modifications.

- Décochez un hook pour le désactiver sans le perdre.
- Le test l'exécute une fois avec un événement d'exemple.
- Pour un hook d'agent, l'événement arrive en JSON sur l'entrée standard. Le code de sortie 2 bloque l'action, pour les agents qui le permettent.
- Les hooks Git s'enchaînent : tous ceux d'un événement s'exécutent, et le premier échec arrête l'opération. Les hooks déjà présents dans `.git/hooks` continuent de fonctionner.

## Sur un autre ordinateur

Les hooks d'un dépôt sont rangés dans le dossier `.aam`. Ajoutez-le à Git ; sur l'autre ordinateur, ouvrez le dépôt et activez les hooks, ou lancez `aamctl repository deploy-hooks`. Par sécurité, Git n'active jamais de hook lors d'un clonage.

Vous pouvez aussi exporter les hooks dans un fichier. Les hooks importés sont désactivés : lisez-les avant de les activer, car un hook s'exécute avec vos droits.

## Remarques

- Codex demande d'approuver les nouveaux hooks dans sa propre interface.
- La protection contre les commandes destructrices reconnaît les erreurs courantes. Ce n'est pas un bac à sable.
