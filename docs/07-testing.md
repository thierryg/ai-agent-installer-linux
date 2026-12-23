# Testing

## Suites

| Suite | Content | Command |
|---|---|---|
| `aam_tests` | Core, with simulated system, network and keyring, and the real catalog | `make test` |
| `aam_ui_tests` | Real pages, off screen: navigation, languages, widths, keyboard, wizard | `make test` |
| `scripts` | Installation, reinstallation and removal in a temporary home directory | `make test` |
| `cli` | `aamctl` from end to end: agents, sessions, repositories, export, import, policy | `make test` |
| `translations` | Every language complete, same placeholders | `make i18n` |
| `test_distros.sh` | Clean containers of the supported distributions | `tests/scripts/test_distros.sh` |

The unit tests never use the network, the keyring or the home directory of the user.

## Debug build and memory

```text
make debug         build with AddressSanitizer (libasan), LeakSanitizer and UBSan
make run-debug     start the application with detailed logs; the leaks are printed on exit
make check-leaks   every test under the sanitizers; one leak makes it fail
```

`tools/lsan.supp` lists the libraries that keep memory until the end of the process on purpose (fontconfig, GLib, D-Bus). No symbol of this project may be added to it.

LeakSanitizer does not see objects that are still referenced. `RebuildingTheInterfaceDoesNotAccumulateWidgets` covers this case by counting the widgets.

## Coverage

`make coverage` writes `build-coverage/coverage.html`. The objective is 85 % of the lines of the core. The code that needs a real keyring, a real desktop or root is outside the automatic tests.

## What is not automatic

- RHEL itself, which needs a subscription: Rocky Linux 9, its rebuild, is tested instead;
- the icon in the notification area of each desktop;
- the polkit dialog and the system-wide installation of an agent;
- the sign-in of each vendor, which needs an account;
- the compilation of Qt on Gentoo: only the resolution of the packages is verified.
