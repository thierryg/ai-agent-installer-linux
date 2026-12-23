# Enterprise

## Policy

An administrator installs `/etc/ai-agent-manager/policy.json`, writable by root only. It applies to every user. A user file can only add restrictions. If a policy file cannot be read, the application refuses to start rather than ignoring it.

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

An empty list means *no restriction*. An unknown key is an error, so that a typing mistake cannot silently disable a rule.

The policy applies to what is done with this application. It does not prevent a user from installing a program by other means.

## Network

The proxy and the certificate authorities of the settings are used by the application and given to the agents it starts. Do not write a password in the proxy address.

## Audit

Each operation is added to the journal with its date and result. Each entry contains the fingerprint of the previous one, which reveals a modification. The journal belongs to the user: collect it regularly if you need a proof.

## Deployment

`./install.sh --system --yes --no-start` installs without questions. `aamctl` gives every function to scripts.
