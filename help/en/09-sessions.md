# Sessions

Find every past conversation of Claude Code, Codex CLI, Gemini CLI, Qwen Code, GitHub Copilot CLI, Mistral Vibe and OpenCode.

## Search

Type words of the conversation, or paste a session ID. Every word must match; accents and case are ignored. Combine with the agent, the directory, the model, the reasoning effort and the dates.

## Search inside a session

Open the **Conversation** tab, or press Ctrl+F, and type a word or a phrase. The whole session is searched, including the messages that a long conversation hides: the view moves to the passage.

- Enter or F3: next match. Shift+Enter or Shift+F3: previous match.
- The list next to the text restricts the search to your messages, to the agent or to the tools.
- Accents and case are ignored. Unlike the search above the list, the words must follow each other.

After a search above the list, its words are already looked up in the session that you select.

## Details

- **Overview**: ID, start and end, duration, active time, directory, Git branch, models, effort and tokens.
- **Conversation**: messages, with the known credentials masked when you export them.
- **Responses**: one line per response of the model, with its tokens.
- **Tools**, **Modified files**, **Subagents**.

*Not recorded* means that the agent does not keep this information.

## Resume

- **Resume in a terminal** opens the conversation in its directory.
- **Continue in a copy** keeps the original intact, when the agent supports it.
- **Resume in the browser** is offered when the vendor documents it. For Claude Code, the agent starts in a terminal with remote control, then the page `claude.ai/chat/<session ID>` opens in the web browser chosen in the settings. It needs a claude.ai account, and the terminal must stay open. On a Team or Enterprise plan, an administrator must allow Remote Control: otherwise a notice is shown under the buttons, and the button only opens the page, without starting the agent. If the page does not find the session, look for it in the list of claude.ai/code.
- **Command**, under the buttons, shows the exact command that resumes the session. **Copy the command** copies it, to paste in any terminal.

Move the pointer over a disabled button to read why it is not available.
