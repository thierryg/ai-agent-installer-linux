# Environnement

Cette page décrit ce qui existe sur l'ordinateur, y compris ce que vous avez fait à la main : agents, environnements d'exécution, fichiers de configuration, connexions, variables de clés API, skills, hooks, serveurs MCP, éditeurs, extensions, modèles et dépôts.

## Changements

À chaque démarrage, l'application affiche le dernier état connu et propose de **Resynchroniser**. La nouvelle analyse est aussi possible à tout moment. Le résultat est comparé au précédent : le tableau montre ce qui a été ajouté, supprimé ou modifié entre-temps.

## Changements pendant l'utilisation

Vos agents continuent d'écrire des fichiers. Tant que la fenêtre est visible, l'application recherche toutes les 20 secondes les sessions, skills, instructions, réglages, hooks, serveurs MCP, agents, extensions et modèles ajoutés, modifiés ou supprimés.

- Un bandeau au-dessus de la page compte les changements. Survolez-le pour voir les noms.
- Une pastille marque les pages concernées dans la barre latérale.
- **Resynchroniser** lit les changements. **Plus tard** masque le bandeau jusqu'au prochain changement.

Une nouvelle session est annoncée aussitôt. Une session en cours d'écriture est de nouveau annoncée après une minute sans activité. Ce que vous modifiez dans cette application n'est pas annoncé.

## Agents reconnus

Tous les produits du catalogue qui fournissent une commande sont reconnus, ainsi que d'autres outils connus (Aider, Goose, Amp, Kiro, Continue, Cursor, Windsurf…). La colonne *Source* indique comment chacun a été installé : npm, pipx, uv, paquet de la distribution, installateur de l'éditeur, cette application.

## Confidentialité

L'analyse ne modifie rien et n'envoie rien. Pour les fichiers d'identifiants, seule l'existence est vérifiée. Pour les variables, seuls le nom et le fichier sont conservés, jamais la valeur.
