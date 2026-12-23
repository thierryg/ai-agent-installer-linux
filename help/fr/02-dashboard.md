# Tableau de bord

Le tableau de bord réunit tous les agents trouvés sur cet ordinateur, avec leur version, leur date d'installation, leur origine, leur mode de licence et leur usage.

- Choisissez une **période** et une **mesure** : tokens totaux, d'entrée ou de sortie, ou nombre de sessions.
- Survolez une barre pour lire les chiffres détaillés.
- Double-cliquez sur un agent pour ouvrir sa fiche.
- L'export des statistiques écrit l'usage par modèle dans un fichier CSV.

## Calcul des chiffres

Ils proviennent des fichiers de session que les agents conservent sur cet ordinateur.

- L'*entrée* ne comprend pas les tokens lus dans le cache, comptés à part.
- La *sortie* comprend les tokens de raisonnement.
- Le *temps actif* additionne le temps entre deux événements, sans les pauses de plus de cinq minutes.
- Les sous-agents sont comptés dans les tokens, pas dans le nombre de sessions.

Tous les agents n'enregistrent pas leurs tokens. Ces chiffres ne sont pas une facture : seule la console de l'éditeur fait foi.

## Modèles

La liste des modèles installés donne le nom, la version, la date d'installation et la taille des modèles d'Ollama, de Hugging Face et de LM Studio, et des fichiers GGUF de `~/models`.
