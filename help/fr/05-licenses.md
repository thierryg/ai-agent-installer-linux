# Licences

Choisissez comment chaque agent est payé :

- **Clé API** : paiement à l'usage. La clé est rangée dans le trousseau du système (GNOME Keyring, KWallet, KeePassXC).
- **Abonnement personnel**, **Équipe**, **Entreprise** : connexion avec l'outil de l'éditeur, ouvert dans un terminal.
- **Fournisseur cloud** : identifiants Amazon Bedrock, Google Cloud ou Microsoft Azure, gérés par leurs propres outils.

Seuls les modes documentés par l'éditeur sont proposés.

## Bon à savoir

- Une clé n'est transmise à un agent que s'il est lancé par cette application, ou par la commande qu'elle a créée, et seulement en mode *Clé API*. Sinon, plusieurs agents factureraient l'API alors que vous avez un abonnement.
- Le test de la clé envoie une seule requête de lecture à l'éditeur.
- L'oubli supprime la clé et le mode de cet ordinateur. Il ne révoque pas la clé : faites-le dans la console de l'éditeur.
- Si le trousseau est indisponible, aucun service de trousseau ne fonctionne, ou il est verrouillé.
