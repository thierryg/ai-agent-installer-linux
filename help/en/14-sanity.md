# Health check

**Run the checks** verifies, without modifying anything:

- the system: Git, Node.js, Python, Bubblewrap, keyring, disk space;
- each agent: the program starts, its settings files are valid, its license is configured, it respects the policy;
- each followed repository: state, hooks, settings files, credentials written in clear text.

The *Advice* column says what to do. **Export the report** writes a CSV file. In a terminal: `aamctl check`.
