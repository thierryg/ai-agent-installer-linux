# Contributing

1. `make deps-dev`, then `make test`.
2. Read [Extending](docs/09-extending.md) for the usual additions.
3. Keep a change small, with its test. `make test`, `make check-leaks` and `make lint` must pass.
4. Declare in the catalog only what the vendor documents, with the source in the description of the pull request.
5. Never put a real key, session or personal path in a test.

Code, comments and documentation are in US English. The style is described by `.clang-format`.

Report a vulnerability privately: see [Security](docs/06-security.md).
