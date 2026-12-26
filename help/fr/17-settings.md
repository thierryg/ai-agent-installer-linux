# Paramètres

- **Apparence** : douze langues, thème clair ou sombre, profil individuel ou entreprise.
- **Démarrage** : lancement avec la session du bureau, ouverture dans la zone de notification.
- **Mises à jour des agents** : vérification automatique, intervalle, notifications, versions stables ou préversions.
- **Agents** : mode d'installation par défaut.
- **Applications par défaut** : navigateur web qui ouvre les liens de l'application, et terminal qui ouvre les agents. Seuls les programmes installés et connus de l'application sont proposés.
- **Réseau** : proxy, exceptions, autorités de certification au format PEM.

## Fichiers

| Contenu | Emplacement |
|---|---|
| Préférences | `~/.config/ai-agent-manager/` |
| Agents gérés, index, historique, journal | `~/.local/share/ai-agent-manager/` |
| Téléchargements | `~/.cache/ai-agent-manager/` |
| Clés API | trousseau du système |

## Dépannage

- **L'icône n'apparaît pas sous GNOME** : installez l'extension *AppIndicator and KStatusNotifierItem Support*, puis fermez et rouvrez la session.
- **Une opération a échoué** : ouvrez les détails du message. Le journal est `~/.local/share/ai-agent-manager/aam.log` ; les secrets y sont masqués.
- **Pour en savoir plus** : lancez `aam --debug` dans un terminal.
- **Une session manque** : mettez l'index à jour depuis la page *Sessions*.
