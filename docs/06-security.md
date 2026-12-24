# Security

## Threats and answers

| Threat | Answer |
|---|---|
| Key read from a file, a log or an export | Keyring only; redaction in `Logger`, `BackupManager` and session exports |
| Key visible in the process list | Passed in the environment, never as an argument |
| Command injection | `Command` is an argument vector; no shell for the internal commands; versions and identifiers follow a strict syntax |
| Compromised download | HTTPS only; Node.js and uv archives are verified with the published SHA-256; packages come from the official registries, whose client verifies the integrity |
| Remote script run as root | Never. `curl ... \| sh` installers are not used |
| Privilege escalation | `aam-helper` accepts two verbs, a catalog identifier and a version; it reads the catalog owned by root and cleans its environment |
| Hostile backup | Integrity, size limits, allowed targets only, no absolute path nor `..`, no link; hooks are disabled |
| Hostile repository | Its hooks run only after **Activate**; the files are read with a size limit |
| Agent that goes too far | Optional Bubblewrap sandbox; guard hook; protection of sensitive files |
| Answer of an agent exposed by an announcement | Private temporary file, deleted after use; known credentials masked; speech engines run locally; models of Kokoro verified with a pinned SHA-256 |
| Deletion of working files that leads elsewhere | Only below the private temporary directory of the agent, owned by the user; links are deleted, never followed; other file systems are not entered; running sessions are refused |
| Damaged installation record | Uninstalling deletes only the known directories and the launchers that carry the signature of the application |

## Sandbox

Bubblewrap mounts the system read-only and hides the home directory, except the current directory and the configuration of the agent. The network stays open, because an agent needs it. The sandbox therefore does not prevent an agent from sending the content of the current project.

## Limits

- Redaction recognizes the known forms of credentials. It cannot recognize every secret.
- The guard hook stops common mistakes, not a determined adversary.
- An environment variable can be read by the processes of the same user.
- The checksum of Node.js comes from the same HTTPS server as the archive: it protects against a damaged file, not against a compromised nodejs.org.

## Report a vulnerability

Use the private reporting of GitHub (*Security*, *Report a vulnerability*). Do not open a public issue.
