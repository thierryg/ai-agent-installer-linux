# Licenses

Choose how each agent is paid for:

- **API key**: pay per use. The key is stored in the system keyring (GNOME Keyring, KWallet, KeePassXC).
- **Personal subscription**, **Team**, **Enterprise**: sign in with the tool of the vendor. The **Sign in** button opens it in a terminal.
- **Cloud provider**: Amazon Bedrock, Google Cloud or Microsoft Azure credentials, managed by their own tools.

Only the modes documented by the vendor are offered.

## Good to know

- A key is given to an agent only when it is started by this application, or by the command it created, and only in *API key* mode. Several agents would otherwise bill the API although you have a subscription.
- **Test the key** sends one read-only request to the vendor.
- **Forget** deletes the key and the mode from this computer. It does not revoke the key: do that in the console of the vendor.
- *Keyring unavailable* means that no keyring service is running or that it is locked.
