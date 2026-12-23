# Serveurs MCP

Le Model Context Protocol fournit des outils et des données aux agents. Un serveur est disponible pour tout l'ordinateur ou pour un seul dépôt.

- Un serveur **local** est un programme : `{"command": "npx", "args": ["-y", "paquet"]}`
- Un serveur **distant** a une adresse : `{"type": "http", "url": "https://..."}`. HTTPS est obligatoire, sauf pour cet ordinateur.

N'écrivez pas de secret dans la définition d'un dépôt : il serait enregistré dans Git. Utilisez une variable d'environnement, par exemple `"env": {"TOKEN": "${MY_TOKEN}"}`.

Un serveur peut lire ce que l'agent lui envoie et agir avec vos droits : n'ajoutez que ceux en qui vous avez confiance. Redémarrez l'agent après un changement.
