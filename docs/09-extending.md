# Extending

## Add a product or a vendor

1. Add the product to `catalog/<vendor>.json`, or create the file.
2. Add the logo in `assets/logos/` and its origin in `NOTICE`.
3. Run `make test`: the catalog tests validate every file.

Declare only facts verified in the documentation of the vendor. If there is no official Linux installation, use `"none"` and write the reason in `note`.

## Add a session format

1. Implement `ISessionReader` in `src/sessions/SessionReader.cpp`: `files` lists the candidates, `read` returns the sessions.
2. Return it from `makeSessionReader`.
3. Declare the format and the directory in the catalog.
4. Add a test with a short sample. Leave out what the agent does not record: an unknown value must stay unknown.

## Add a page

1. Derive from `Page`. Build the widgets in the constructor, and load the data in `reload()` through `shell().tasks()`.
2. Add a `PageInfo` in `pageRegistry()`, with an icon in `assets/ui/`.
3. Write `help/en/NN-<id>.md`: a test requires it.

## Add a language

1. Add it to the list in `src/ui/I18n.cpp`.
2. Copy `translations/fr.json` and translate the values. The English text is the key.
3. Run `make i18n`.
4. Optionally translate the help in `help/<code>/`; a missing topic is shown in English.

## Add a setup item for the repositories

Add a `SetupFeature` in `RepoConfigurator::features()` and its content in `plan()`. It must complete an existing file, never replace it, and produce no change the second time.

## Conventions

- Code, comments and documentation in US English.
- One responsibility by class; interfaces only where a test or a second implementation needs them.
- No call to the network, a process or a large file in the GUI thread.
- Every correction of a bug comes with the test that fails without it.
