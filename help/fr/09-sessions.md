# Sessions

Retrouvez toutes les conversations passées de Claude Code, Codex CLI, Gemini CLI, Qwen Code, GitHub Copilot CLI, Mistral Vibe et OpenCode.

## Recherche

Tapez des mots de la conversation, ou collez un identifiant de session. Tous les mots doivent correspondre ; les accents et les majuscules sont ignorés. Combinez avec l'agent, le dossier, le modèle, l'effort de raisonnement et les dates.

## Recherche dans une session

Ouvrez l'onglet **Conversation**, ou appuyez sur Ctrl+F, puis tapez un mot ou une expression. La recherche porte sur toute la session, y compris les messages masqués d'une longue conversation : l'affichage se place sur le passage trouvé.

- Entrée ou F3 : résultat suivant. Maj+Entrée ou Maj+F3 : résultat précédent.
- La liste à côté du texte limite la recherche à vos messages, à l'agent ou aux outils.
- Les accents et les majuscules sont ignorés. Contrairement à la recherche au-dessus de la liste, les mots doivent se suivre.

Après une recherche au-dessus de la liste, ses mots sont déjà recherchés dans la session que vous sélectionnez.

## Détails

- **Vue d'ensemble** : identifiant, début et fin, durée, temps actif, dossier, branche Git, modèles, effort et tokens.
- **Conversation** : les messages ; les identifiants secrets connus sont masqués à l'export.
- **Réponses** : une ligne par réponse du modèle, avec ses tokens.
- Outils, fichiers modifiés et sous-agents.

« Non enregistré » signifie que l'agent ne conserve pas cette information.

## Reprise

- **Dans un terminal** : ouvre la conversation dans son dossier.
- **Dans une copie** : l'original reste intact, si l'agent le permet.
- **Dans le navigateur** : proposé quand l'éditeur le documente. Pour Claude Code, l'agent démarre dans un terminal avec le contrôle à distance, puis la page `claude.ai/chat/<identifiant>` s'ouvre dans le navigateur choisi dans les paramètres. Il faut un compte claude.ai, et le terminal doit rester ouvert. Avec une offre Team ou Enterprise, un administrateur doit autoriser le contrôle à distance (Remote Control) : sinon un avis s'affiche sous les boutons, et le bouton ouvre seulement la page, sans démarrer l'agent. Si la page ne trouve pas la session, cherchez-la dans la liste de claude.ai/code.
- **Commande**, sous les boutons, affiche la commande exacte qui reprend la session. **Copier la commande** la copie, pour la coller dans n'importe quel terminal.

Survolez un bouton désactivé pour savoir pourquoi il est indisponible.
