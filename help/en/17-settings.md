# Settings

- **Appearance**: twelve languages, light or dark theme, individual or enterprise profile.
- **Start-up**: start with the desktop session, open in the notification area.
- **Updates of the agents**: automatic check, interval, notifications, stable or preview versions.
- **Agents**: default installation mode.
- **Default applications**: web browser that opens the links of the application, and terminal that opens the agents. Only the installed programs that the application knows are listed.
- **Network**: proxy, exceptions, certificate authorities in PEM format.

## Files

| Content | Place |
|---|---|
| Preferences | `~/.config/ai-agent-manager/` |
| Managed agents, index, history, journal | `~/.local/share/ai-agent-manager/` |
| Downloads | `~/.cache/ai-agent-manager/` |
| API keys | system keyring |

## Troubleshooting

- **The icon is not visible on GNOME**: install the *AppIndicator and KStatusNotifierItem Support* extension, then log out and in.
- **An operation failed**: open *Show details* in the message. The log is `~/.local/share/ai-agent-manager/aam.log`; credentials are masked in it.
- **More information**: start `aam --debug` in a terminal.
- **A session is missing**: click *Update the index* on the *Sessions* page.
