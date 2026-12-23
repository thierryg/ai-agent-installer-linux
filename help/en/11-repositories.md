# Repositories

The analysis finds the languages, the build and test commands, the continuous integration and the agents already configured. The readiness score adds the points of the listed criteria, nothing more.

## Setup

Choose the agents, then the items you want:

- **Instructions**: `AGENTS.md` written from the analysis, and the file of each agent linked to it.
- **Security**: protection of sensitive files, `.gitignore`.
- **Agent hooks** and **Git hooks**: see the *Hooks* topic.
- **Skills**: review, tests, release notes.
- **Integrations**: MCP file, recommended extensions.

**Preview the changes** shows the exact difference of each file. Existing files are completed, never overwritten. If one write fails, everything is restored. Afterwards, review with `git diff` and commit.
