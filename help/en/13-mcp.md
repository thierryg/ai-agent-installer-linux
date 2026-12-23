# MCP servers

The Model Context Protocol gives tools and data to the agents. A server is available for your whole computer, or for one repository.

- A **local** server is a program: `{"command": "npx", "args": ["-y", "package"]}`
- A **remote** server has an address: `{"type": "http", "url": "https://..."}`. HTTPS is required, except for this computer.

Do not write a secret in the definition of a repository: it would be committed. Use an environment variable, for example `"env": {"TOKEN": "${MY_TOKEN}"}`.

A server can read what the agent sends to it and act with your rights: only add those you trust. Restart the agent after a change.
