# Sequence diagrams

## First launch

```mermaid
sequenceDiagram
  actor U as User
  participant W as FirstRunWizard
  participant M as MainWindow
  participant T as TaskRunner
  participant D as Discovery
  participant I as SessionIndex
  U->>W: language and profile
  W->>M: synchronize(popup)
  M->>T: run in a worker thread
  T->>D: synchronize(repositories)
  D-->>M: progress (progress bar in the pop-up)
  D->>D: scan, save the inventory
  T->>I: refresh
  I-->>M: progress
  T-->>M: SyncReport, in the GUI thread
  M-->>W: summary and suggested repositories
  U->>W: choose the repositories
```

At the next starts, the saved inventory is shown and a banner offers a resync, which runs the same analysis: `Discovery::compare` then gives the difference with the saved inventory.

While the window is visible, `ChangeWatcher::capture` takes a snapshot every 20 seconds (dates, sizes and digests, never the contents) and `ChangeWatcher::compare` compares it with the one of the last analysis. The differences feed the banner and the dots of the sidebar. A page that writes a file of an agent calls `Shell::acknowledge()`, so that the change is not announced as an external one.

## Install an agent

```mermaid
sequenceDiagram
  actor U as User
  participant P as AgentsPage
  participant A as AgentManager
  participant Y as Policy
  participant R as RuntimeProvider
  participant X as Transaction
  participant S as InstallStore
  participant L as AuditLog
  U->>P: Install
  P->>A: install (worker thread)
  A->>Y: checkInstall
  alt refused
    Y-->>A: PolicyViolation
  else allowed
    A->>R: node or Python runtime
    R->>R: download, verify the SHA-256
    A->>X: onRollback(delete the new directory)
    A->>A: npm or pip, exact version, new directory
    A->>A: start the program to read its version
    A->>Y: checkVersion
    A->>S: put(record with the previous version)
    A->>X: commit
  end
  A->>L: record(install, outcome)
  A-->>P: Status
```

An update is the same operation: the new version is installed beside the current one, and the record is replaced only at the end. On failure, `Transaction` removes the new directory and the current version stays active.

## System-wide installation

```mermaid
sequenceDiagram
  participant A as AgentManager
  participant K as pkexec / polkit
  participant H as aam-helper (root)
  participant C as Catalog (owned by root)
  A->>K: install, product id, version
  K->>K: ask the administrator password
  K->>H: start with a clean environment
  H->>C: look up the product id
  alt unknown product or bad version syntax
    H-->>A: refused
  else
    H->>H: install in /opt/ai-agent-manager, link in /usr/local/bin
    H-->>A: version
  end
```

## Start an agent with an API key

```mermaid
sequenceDiagram
  actor U as User
  participant L as Command in ~/.local/bin
  participant C as aamctl run
  participant M as AgentManager
  participant H as AuthManager
  participant K as Keyring
  participant G as Agent
  U->>L: codex ...
  L->>C: exec aamctl run codex -- ...
  C->>M: launchCommand
  M->>H: environment(product)
  opt API key mode
    H->>K: lookup
    K-->>H: key
  end
  M-->>C: program, arguments, environment (proxy, CA, key)
  C->>G: execve
```

The key exists only in the environment of the agent. The launcher file does not contain it.

## Index and search the sessions

```mermaid
sequenceDiagram
  participant X as SessionIndex
  participant R as ISessionReader
  participant D as SQLite (WAL, FTS5)
  loop each agent of the catalog
    X->>R: files(root)
    loop each file
      alt same size and date
        X->>X: skip
      else
        X->>R: read
        R-->>X: sessions, messages, turns
        X->>D: one transaction by file
      end
    end
  end
  X->>D: remove the sessions whose file disappeared
  Note over X,D: search(filter) reads during the indexing
```

## Resume a session

```mermaid
sequenceDiagram
  actor U as User
  participant P as SessionsPage
  participant R as ResumeService
  participant T as TerminalLauncher
  participant G as Agent
  U->>P: Resume in a terminal
  P->>R: openTerminal(session)
  R->>R: does the directory still exist?
  R->>T: wrap(command, preferred terminal, desktop)
  T->>G: resume arguments with the session id
  opt Resume in the browser (Claude Code)
    G->>G: starts with remote control
    P->>U: opens the page of the session
  end
```

## Prepare a repository

```mermaid
sequenceDiagram
  actor U as User
  participant P as RepositoriesPage
  participant S as RepoScanner
  participant C as RepoConfigurator
  participant H as HookManager
  P->>S: scan
  S-->>P: report and readiness score
  U->>P: choose the items
  P->>C: plan
  C-->>P: exact differences, nothing written
  U->>P: Apply
  P->>C: apply
  C->>C: write each file, keep the previous content
  C->>H: add the hooks
  alt a write fails
    C->>C: restore everything
  end
```

## Import a backup

```mermaid
sequenceDiagram
  actor U as User
  participant B as BackupManager
  participant A as Archive (ZIP or tar.gz)
  U->>B: preview(file, password, moved paths)
  B->>A: read the manifest and the entries
  B->>B: verify the SHA-256 and the allowed targets
  B->>B: rewrite the home directory in the paths
  B-->>U: new, identical, different
  U->>B: import(keep or replace)
  B->>B: copy each replaced file aside
  B->>B: write, hooks are added disabled
  B-->>U: written, kept, hooks
```
