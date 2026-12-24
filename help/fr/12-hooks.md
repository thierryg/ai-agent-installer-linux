# Hooks

Un hook est une commande exécutée automatiquement : quand un agent va utiliser un outil, termine son tour ou démarre une session, ou quand Git enregistre ou envoie des modifications.

- Décochez un hook pour le désactiver sans le perdre.
- Le test l'exécute une fois avec un événement d'exemple.
- Pour un hook d'agent, l'événement arrive en JSON sur l'entrée standard. Le code de sortie 2 bloque l'action, pour les agents qui le permettent.
- Les hooks Git s'enchaînent : tous ceux d'un événement s'exécutent, et le premier échec arrête l'opération. Les hooks déjà présents dans `.git/hooks` continuent de fonctionner.

## Annonces de fin de tâche

**Annonces de fin de tâche…** propose des hooks prêts à l'emploi. Choisissez d'abord la portée au-dessus de la liste : cet ordinateur, ou un dépôt. Cochez ensuite, agent par agent :

- **Bip doux** : un son court et discret ;
- **Notification** : une notification du bureau avec l'agent, le projet et un court résumé ;
- **Voix** : dit « Tâche terminée », puis ce que vous cochez : nom de l'agent, nom du projet, titre de la session, résumé. L'exemple montre la phrase obtenue, et **Essayer** la fait entendre.

La voix utilise un moteur qui fonctionne sur votre ordinateur, sans Internet :

| Moteur | Voix | Langues |
|---|---|---|
| Piper | naturelle, rapide | les douze langues de l'application |
| Kokoro | très naturelle, plus lourd | anglais, français, italien, japonais, chinois |
| eSpeak NG | robotique, très léger | toutes |

**Installer** télécharge Piper ou Kokoro pour vous seul. Si le moteur choisi manque, un autre le remplace.

Le résumé reprend les premières phrases de la réponse, sans code, et masque les identifiants secrets connus. Il n'est ni traduit ni réécrit. L'agent n'attend jamais la fin de l'annonce. Si l'ordinateur et le dépôt demandent la même annonce, elle n'est faite qu'une fois. Dans un dépôt partagé, un ordinateur sans cette application ignore simplement ces hooks.

## Sur un autre ordinateur

Les hooks d'un dépôt sont rangés dans le dossier `.aam`. Ajoutez-le à Git ; sur l'autre ordinateur, ouvrez le dépôt et activez les hooks, ou lancez `aamctl repository deploy-hooks`. Par sécurité, Git n'active jamais de hook lors d'un clonage.

Vous pouvez aussi exporter les hooks dans un fichier. Les hooks importés sont désactivés : lisez-les avant de les activer, car un hook s'exécute avec vos droits.

## Remarques

- Codex demande d'approuver les nouveaux hooks dans sa propre interface.
- La protection contre les commandes destructrices reconnaît les erreurs courantes. Ce n'est pas un bac à sable.
