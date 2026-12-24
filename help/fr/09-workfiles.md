# Fichiers de travail

Pendant une session, Claude Code range des fichiers temporaires hors de votre projet : compilations de test, journaux, images, sorties des commandes. Ils restent sur le disque après la session et peuvent occuper de nombreux gigaoctets.

Cette page ne montre que le répertoire temporaire de Claude Code (`/tmp/claude-<votre numéro d'utilisateur>`, ou celui indiqué par `CLAUDE_CODE_TMPDIR`). Les répertoires de vos projets et les conversations n'y sont jamais listés ni supprimés. Les autres agents ne sont pas encore pris en charge.

## Inspecter

- Une ligne par session, la plus volumineuse en premier. Dépliez-la pour voir ses dossiers et ses fichiers, avec la place réellement occupée.
- Sélectionnez un fichier pour en voir l'aperçu : texte ou image.
- **Ouvrir le dossier** l'affiche dans votre gestionnaire de fichiers.
- **Ouvrir dans un éditeur** propose votre application par défaut et les éditeurs de code trouvés sur cet ordinateur.

## Supprimer

- Cochez des sessions, des dossiers ou des fichiers, puis choisissez **Supprimer la sélection**.
- **Tout supprimer** supprime les fichiers de toutes les sessions qui ne sont pas en cours d'utilisation.

La suppression est définitive : il n'y a pas de corbeille. La conversation est conservée et peut toujours être reprise, mais l'agent ne retrouve plus ses fichiers temporaires.

## Fichiers en cours d'utilisation

Une session marquée **En cours d'utilisation** peut être inspectée, mais pas supprimée. C'est le cas quand :

- la session est encore ouverte, même si elle attend votre réponse ;
- un programme lancé depuis ces fichiers fonctionne, ou garde l'un d'eux ouvert ;
- un fichier a été écrit il y a moins de dix minutes.

Fermez la session ou le programme, puis choisissez **Relancer l'analyse**. L'état est vérifié de nouveau juste avant la suppression.

« Session inconnue » signifie qu'aucune conversation ne fait référence à ce dossier, par exemple parce qu'elle a été supprimée.
