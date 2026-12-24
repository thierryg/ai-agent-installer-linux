# Architecture

## Layers

```mermaid
flowchart TB
  subgraph programs[Programs]
    aam["aam<br/>tray and window"]
    ctl["aamctl<br/>command line"]
    helper["aam-helper<br/>root, through pkexec"]
  end
  subgraph ui[aamui]
    pages[19 pages] --> shell[Shell interface]
    main[MainWindow] -.implements.-> shell
    runner[TaskRunner]
  end
  subgraph core[aamcore - no widget]
    app[AppContext]
    services["Domain services<br/>agents, auth, updates, editor, repo,<br/>ide, sessions, models, discovery,<br/>backup, enterprise"]
    base["core<br/>errors, files, JSON, paths, log"]
    platform["platform<br/>processes, HTTP, terminal, system"]
  end
  data[("catalog, translations,<br/>help, logos")]
  aam --> main
  main --> app
  ctl --> app
  helper --> services
  app --> services
  services --> platform
  services --> base
  platform --> base
  services --> data
  pages --> data
```

Dependencies only go downwards. `aamcore` does not link with Qt Widgets, which guarantees that no business rule needs a window.

| Directory | Responsibility |
|---|---|
| `src/core` | `Result`, `Error`, atomic file writes, comment-preserving JSON, versions, redaction, settings, log |
| `src/platform` | Boundary with the system: processes, HTTP, terminals, distribution, autostart |
| `src/catalog` | Vendors and products, loaded from JSON and validated |
| `src/agents` | Installation, runtimes, records, sandbox, health checks |
| `src/auth` | License profiles, keyring |
| `src/updates` | Registries, versions, release notes |
| `src/editor` | Documents of the agents, validation, history |
| `src/repo` | Repository analysis, setup, hooks, MCP |
| `src/ide` | Editors, extensions and their settings |
| `src/sessions` | Readers, SQLite index, statistics, resume, temporary working files |
| `src/announce` | End-of-task announcements: sound, notification, voice engines |
| `src/models` | Local models |
| `src/discovery` | Inventory and comparison with the previous one, detection of the changes made meanwhile |
| `src/backup` | Export and import |
| `src/enterprise` | Policy, audit |
| `src/app` | Composition of the services |
| `src/ui` | Pages, widgets, theme, languages |
| `src/cli`, `src/helper` | Command line, privileged helper |

## Design patterns

| Pattern | Where | Why |
|---|---|---|
| Dependency injection | `IProcessRunner`, `IHttpClient`, `ISecretStore` | The tests simulate failures of the system, the network and the keyring |
| Composition root | `AppContext::create` | One place builds the services, in the right order |
| Immutable context | `std::shared_ptr<AppContext>` | A change of settings builds a new context; running tasks keep the previous one alive |
| Strategy + factory | `ISessionReader`, `makeSessionReader` | One reader by session format |
| Transaction (undo stack) | `Transaction` | A failure at any step restores the previous state |
| Command | `Command`, `ProcessOutput` | An argument vector, never a shell string |
| Plan, then apply | `SetupPlan`, `ImportPreview` | The user sees the exact effect before it happens |
| Registry | `pageRegistry()` | Adding a page does not touch the window |
| Snapshot and comparison | `Inventory`, `Discovery::compare` | Finds the manual changes |
| Hash chain | `AuditLog` | A modified entry is detected |

## Errors

Every function that can fail returns `std::expected<T, Error>` (`Result<T>`, or `Status` without a value) and is marked `[[nodiscard]]`. An `Error` has a code, one displayable sentence, a technical detail and a hint. Exceptions are not used across the modules.

The interface shows the sentence and the hint, with the detail behind a button. `aamctl` prints the three parts and returns 1.

## Threads

- The GUI thread builds widgets and displays results. It never waits.
- `TaskRunner` runs the work in a thread pool and delivers the result in the GUI thread. The result is dropped when the page no longer exists.
- `TaskContext` carries the cancellation flag, the text messages and the progress. `scaled(from, to)` maps the progress of a sub-operation into a part of the whole.
- Each worker opens its own `SessionIndex`: SQLite is in WAL mode, so that reading continues during indexing.
- `InstallStore` and `AuditLog` protect their read-modify-write cycles with a mutex.

## Constraints on the language

The code is C++23 restricted to what GCC 12 provides: `std::expected` and `std::optional` yes, `std::print` no. Qt 6.2 is the oldest supported version. In a range-based `for`, a member of a temporary must be named first (the lifetime extension came with GCC 15).
