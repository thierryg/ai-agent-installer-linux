# Hooks

A hook is a command that runs automatically: when an agent is about to use a tool, finishes its turn or starts a session, or when Git commits or pushes.

- Uncheck a hook to disable it without losing it.
- **Test** runs it once with a sample event.
- For an agent hook, the event arrives as JSON on the standard input. Exit code 2 blocks the action, for the agents that support it.
- Git hooks are chained: every hook of an event runs, and the first failure stops the operation. The hooks that already existed in `.git/hooks` still run.

## End-of-task announcements

**End-of-task announcements…** offers ready-made hooks. First choose the scope above the list: this computer, or a repository. Then check, agent by agent:

- **Soft sound**: a short, quiet sound;
- **Notification**: a desktop notification with the agent, the project and a short summary;
- **Voice**: says "Task completed", then what you check: name of the agent, name of the project, title of the session, summary. The example shows the resulting text, and **Try** lets you hear it.

The voice uses an engine that runs on your computer, without Internet:

| Engine | Voice | Languages |
|---|---|---|
| Piper | natural, fast | the twelve languages of the application |
| Kokoro | very natural, larger | English, French, Italian, Japanese, Chinese |
| eSpeak NG | robotic, very small | all |

**Install** downloads Piper or Kokoro for you only. When the chosen engine is missing, another one replaces it.

The summary is made of the first sentences of the answer, without code, and the known credentials are masked. It is neither translated nor rewritten. The agent never waits for the end of the announcement. When the computer and the repository ask for the same announcement, it is made once. In a shared repository, a computer without this application simply ignores these hooks.

## On another computer

Repository hooks are stored in the `.aam` directory. Commit it; on the other computer, open the repository and click **Activate**, or run `aamctl repository deploy-hooks`. Git never activates hooks by itself when cloning, for security.

You can also export the hooks to a file. Imported hooks are disabled: read them before you enable them, because a hook runs with your rights.

## Notes

- Codex asks you to approve new hooks in its own interface.
- The guard against destructive commands recognizes common mistakes. It is not a sandbox.
