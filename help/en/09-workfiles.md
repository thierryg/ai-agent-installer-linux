# Working files

During a session, Claude Code stores temporary files outside your project: test builds, logs, images, outputs of the commands. They stay on the disk after the session and may take many gigabytes.

This page only shows the temporary directory of Claude Code (`/tmp/claude-<your user number>`, or the one set in `CLAUDE_CODE_TMPDIR`). The directories of your projects and the conversations are never listed nor deleted here. The other agents are not covered yet.

## Inspect

- One line per session, the largest first. Expand it to see its directories and files, with the space that they really occupy.
- Select a file to preview it: text or image.
- **Open the folder** shows it in your file manager.
- **Open in an editor** offers your default application and the code editors found on this computer.

## Delete

- Check sessions, directories or files, then choose **Delete the selection**.
- **Delete everything** deletes the files of every session that is not in use.

The deletion is permanent: there is no trash. The conversation itself is kept, and can still be resumed, but the agent no longer finds its temporary files.

## Files in use

A session marked **In use** can be inspected, but not deleted. This happens when:

- the session is still open, even if it is waiting for you;
- a program started from these files is running, or has one of them open;
- a file was written less than ten minutes ago.

Close the session or the program, then choose **Analyze again**. The state is checked again just before the deletion.

*Unknown session* means that no conversation refers to this folder, for example because it was deleted.
