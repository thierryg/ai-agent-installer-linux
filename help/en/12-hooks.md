# Hooks

A hook is a command that runs automatically: when an agent is about to use a tool, finishes its turn or starts a session, or when Git commits or pushes.

- Uncheck a hook to disable it without losing it.
- **Test** runs it once with a sample event.
- For an agent hook, the event arrives as JSON on the standard input. Exit code 2 blocks the action, for the agents that support it.
- Git hooks are chained: every hook of an event runs, and the first failure stops the operation. The hooks that already existed in `.git/hooks` still run.

## On another computer

Repository hooks are stored in the `.aam` directory. Commit it; on the other computer, open the repository and click **Activate**, or run `aamctl repository deploy-hooks`. Git never activates hooks by itself when cloning, for security.

You can also export the hooks to a file. Imported hooks are disabled: read them before you enable them, because a hook runs with your rights.

## Notes

- Codex asks you to approve new hooks in its own interface.
- The guard against destructive commands recognizes common mistakes. It is not a sandbox.
