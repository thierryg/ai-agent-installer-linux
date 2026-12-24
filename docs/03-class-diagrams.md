# Class diagrams

The diagrams show the members that matter for the design. The headers in `src/` are the complete reference.

## Composition

```mermaid
classDiagram
  class AppContext {
    +create(Paths) Result~shared_ptr~
    +Settings settings
    +Policy policy
    +Catalog catalog
    +SystemInfo system
  }
  class AgentManager {
    +status(Product) Result~AgentStatus~
    +install(Product, InstallRequest, TaskContext) Status
    +uninstall(Product, TaskContext) Status
    +rollback(Product) Status
    +launchCommand(...) Result~Command~
  }
  class InstallStore {
    +all() Result
    +find(id) Result
    +put(InstallRecord) Status
    +remove(id) Status
  }
  class RuntimeProvider {
    +node(minimum, allowSystem) Result~QString~
    +createVenv(spec, directory) Status
  }
  class UpdateManager {
    +check(Product) Result~UpdateInfo~
    +changelog(Product, since) Result~QString~
  }
  class SanityChecker {
    +checkSystem() CheckResults
    +checkAgent(Product) CheckResults
    +checkRepository(path) CheckResults
  }
  class Transaction {
    +onRollback(undo)
    +commit()
  }
  AppContext *-- AgentManager
  AppContext *-- InstallStore
  AppContext *-- UpdateManager
  AppContext *-- SanityChecker
  AgentManager --> InstallStore
  AgentManager *-- RuntimeProvider
  AgentManager ..> Transaction : uses
  UpdateManager --> AgentManager
  SanityChecker --> AgentManager
```

## System boundary and authentication

```mermaid
classDiagram
  direction LR
  class IProcessRunner {
    <<interface>>
    +run(Command, TaskContext) Result~ProcessOutput~
    +findExecutable(program) QString
    +runChecked(Command) Result~ProcessOutput~
  }
  class IHttpClient {
    <<interface>>
    +get(url) Result~QByteArray~
    +download(url, path, sha256) Status
  }
  class ISecretStore {
    <<interface>>
    +store(product, name, secret) Status
    +lookup(product, name) Result
    +remove(product, name) Status
  }
  class AuthManager {
    +profile(Product) Result~LicenseProfile~
    +setProfile(Product, LicenseProfile) Status
    +storeApiKey(Product, key) Status
    +verifyApiKey(Product) Status
    +environment(Product) Result
    +disconnect(Product) Status
  }
  class Policy {
    +merge(organization, user) Policy
    +checkInstall(...) Status
    +checkAuthMethod(method) Status
    +checkMcpServer(name) Status
    +checkSessionExport() Status
  }
  IProcessRunner <|.. ProcessRunner
  IHttpClient <|.. HttpClient
  ISecretStore <|.. LibsecretStore
  ISecretStore <|.. MemorySecretStore : tests
  AuthManager --> ISecretStore
  AuthManager --> IHttpClient
  AuthManager --> Policy
```

## Catalog

```mermaid
classDiagram
  class Catalog {
    +load(directory) Result~Catalog~
    +provider(id) Provider
    +product(id) Product
    +agents() Products
    +installable() Products
    +detectable() Products
  }
  class Provider {
    +id, name, website, logo
  }
  class Product {
    +id, name, type
    +isInstallable() bool
    +isAgent() bool
  }
  Catalog *-- "1..*" Provider
  Provider *-- "1..*" Product
  Product *-- InstallSpec
  Product *-- AuthSpec
  Product *-- FileSpec
  Product *-- HookSpec
  Product *-- SessionSpec
```

## Sessions

```mermaid
classDiagram
  class ISessionReader {
    <<interface>>
    +files(root) QStringList
    +read(file, TaskContext) Result~Sessions~
  }
  class SessionIndex {
    +open(file) Result
    +refresh(Catalog, home, TaskContext) Result~RefreshReport~
    +search(SessionFilter) Result~SessionSummaries~
    +details(rowId) Result~SessionDetails~
    +totals(SessionFilter) Result~UsageTotals~
    +usage(UsageGrouping, SessionFilter) Result~UsageRows~
  }
  class Session {
    +id, productId, parentId, title
    +directory, branch, agentVersion
    +startedAt, endedAt, activeMs
    +usage() TokenUsage
  }
  class SessionTurn {
    +model, effort
  }
  class TokenUsage {
    +input, output, cacheRead, cacheWrite, reasoning
    +total() qint64
  }
  class ResumeService {
    +arguments(SessionSummary, fork) Result
    +webArguments(SessionSummary) Result
    +shellCommand(SessionSummary, fork) Result
    +openTerminal(...) Status
  }
  class SessionSearch {
    <<functions>>
    +findInMessages(messages, query, role) TextMatches
  }
  SessionSearch ..> SessionMessage : positions
  SessionIndex ..> ISessionReader : makeSessionReader
  ISessionReader ..> Session
  Session *-- "*" SessionTurn
  Session *-- "*" SessionMessage
  SessionTurn *-- TokenUsage
  ResumeService ..> SessionIndex : summaries
```

## Repositories, editor and backup

```mermaid
classDiagram
  direction LR
  class RepoScanner {
    +scan(path) Result~RepoReport~
  }
  class RepoConfigurator {
    +features() SetupFeatures
    +plan(RepoReport, features, agents) Result~SetupPlan~
    +apply(path, SetupPlan) Status
  }
  class HookManager {
    +list(repository) Result~Hooks~
    +add(repository, Hook) Status
    +setEnabled(repository, Hook, bool) Status
    +remove(repository, Hook) Status
    +deployGitHooks(repository) Status
    +exportHooks(repository) Result
    +importHooks(repository, document) Result
  }
  class McpManager {
    +list(Product, repository) Result~McpServers~
    +put(Product, repository, McpServer) Status
    +remove(Product, repository, name) Status
  }
  class DocumentStore {
    +list(repositories) Documents
    +validate(kind, path, text) Diagnostics
    +save(Document, text) Status
    +history(path) QStringList
    +copySkill(Document, Product, repository) Result
  }
  class BackupManager {
    +exportTo(file, BackupOptions) Result~BackupManifest~
    +preview(file, passphrase, pathMap) Result~ImportPreview~
    +import(ImportPreview, ConflictPolicy) Result~ImportReport~
  }
  RepoConfigurator ..> RepoScanner : RepoReport
  RepoConfigurator --> HookManager
  BackupManager --> HookManager
```

## Interface

```mermaid
classDiagram
  class Shell {
    <<interface>>
    +context() shared_ptr~AppContext~
    +tasks() TaskRunner
    +navigate(page, argument)
    +applySettings(Settings) bool
    +synchronize(popup, done)
    +toast(text, state)
  }
  class Page {
    <<abstract>>
    +reload()
    +open(argument)
    +canLeave() bool
  }
  class PageInfo {
    +id, title, group, icon
    +create(Shell) Page
  }
  class TaskRunner
  class ProgressDialog
  class FirstRunWizard
  Shell <|.. MainWindow
  MainWindow o-- "19" Page
  MainWindow ..> PageInfo : pageRegistry
  MainWindow *-- TaskRunner
  Page --> Shell
  MainWindow ..> ProgressDialog
  MainWindow ..> FirstRunWizard
```
