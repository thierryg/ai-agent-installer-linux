# Entreprise

## Règles

Un administrateur installe `/etc/ai-agent-manager/policy.json`, modifiable par root uniquement. Il s'applique à tous les utilisateurs. Un fichier utilisateur ne peut qu'ajouter des restrictions. Si un fichier de règles est illisible, l'application refuse de démarrer plutôt que de l'ignorer.

```json
{
  "allowedProviders": ["anthropic", "mistral"],
  "blockedProducts": ["codex"],
  "allowedInstallModes": ["isolated", "user"],
  "allowedAuthMethods": ["enterprise", "cloud"],
  "allowedMcpServers": ["jira"],
  "blockedMcpServers": [],
  "minimumVersions": {"claude-code": "2.1.0"},
  "requireSandbox": false,
  "allowSessionExport": false
}
```

Une liste vide signifie *aucune restriction*. Une clé inconnue est une erreur, pour qu'une faute de frappe ne désactive pas une règle en silence.

Les règles s'appliquent à ce qui est fait avec cette application. Elles n'empêchent pas un utilisateur d'installer un programme par d'autres moyens.

## Réseau

Le proxy et les autorités de certification des paramètres sont utilisés par l'application et transmis aux agents qu'elle lance. N'écrivez pas de mot de passe dans l'adresse du proxy.

## Audit

Chaque opération est ajoutée au journal avec sa date et son résultat. Chaque entrée contient l'empreinte de la précédente, ce qui révèle une modification. Le journal appartient à l'utilisateur : collectez-le régulièrement s'il doit servir de preuve.

## Déploiement

`./install.sh --system --yes --no-start` installe sans poser de question. `aamctl` donne accès à toutes les fonctions depuis un script.
