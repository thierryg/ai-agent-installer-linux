# Agents et produits

Le catalogue présente tous les produits de chaque éditeur. Ceux qui ne peuvent pas être installés sous Linux expliquent pourquoi et renvoient vers la page officielle.

## Modes d'installation

| Mode | Emplacement | Quand l'utiliser |
|---|---|---|
| Isolé | dossier privé avec son propre environnement | par défaut : aucun effet sur le système |
| Pour moi | idem, avec une commande dans `~/.local/bin` | vous tapez la commande dans un terminal |
| Pour tous | `/opt` et `/usr/local/bin` | ordinateur partagé ; demande le mot de passe administrateur, et nécessite Node.js ou Python de la distribution |

Les paquets proviennent uniquement des registres officiels npm et PyPI. Si Node.js ou Python manque ou est trop ancien, une copie privée est téléchargée depuis le site officiel et sa somme de contrôle est vérifiée.

## Bac à sable

Dans le bac à sable, l'agent est lancé par Bubblewrap : le système est en lecture seule et, dans votre dossier personnel, l'agent ne voit que le projet en cours et ses propres fichiers. À partir d'Ubuntu 24.04, AppArmor peut interdire Bubblewrap ; le contrôle de santé vous l'indique.

## Mise à jour, retour, désinstallation

Une mise à jour est installée à côté de la version actuelle, testée, puis activée. En cas d'échec, la version actuelle reste en place. Vous pouvez revenir à la version précédente. La désinstallation supprime le programme et conserve vos réglages et vos sessions.

Les agents installés par un autre outil sont affichés mais jamais modifiés : leur fiche donne la commande de mise à jour.
