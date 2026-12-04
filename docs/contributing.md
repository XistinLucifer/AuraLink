# Contributing

## Requirements

ESP-IDF **v6.1 or newer**. PlatformIO installs the platform and matching toolchain pinned
in `platformio.ini`, so no manual ESP-IDF install is needed for that route. Clone with
submodules:

```bash
git clone --recursive https://github.com/rbouteiller/airplay-esp32
```

## Licensing of contributions

airplay-esp32 is GPL-3.0-or-later. Contributions are accepted on the same terms — inbound
equals outbound — so by opening a pull request you license your changes under
GPL-3.0-or-later and agree that they may be distributed with the Espressif binary
component exception in `LICENSE-EXCEPTION`. You keep the copyright on what you write.

Please sign off your commits to certify that you have the right to submit them under
[the Developer Certificate of Origin](https://developercertificate.org/):

```bash
git commit -s
```

New C and H files should start with the SPDX header used throughout the tree:

```c
// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later
```

Do not paste code in from projects under a license that is incompatible with the GPL, and
say where it came from when you bring in code that is compatible, so it can be recorded in
`THIRD-PARTY-NOTICES.md`.

## Formatting

C and header files are formatted with `clang-format` 22.1.4 in LLVM style: 2-space indent,
80-column limit. See `.clang-format`.

```bash
python3 -m pip install --user -r requirements-dev.txt
scripts/format.sh           # format everything
scripts/format.sh --check   # check without modifying
```

## Linting

`clang-tidy` runs with the bugprone, performance, portability and readability checks
configured in `.clang-tidy`. Run it from an ESP-IDF environment; it installs `esp-clang`
on first use (a stock `clang-tidy` can't parse the GCC build).

```bash
scripts/lint.sh               # check every source
scripts/lint.sh main/foo.c    # check only these files
scripts/lint.sh --fix         # attempt auto-fixes
```

The configs listed in `scripts/lint.sh` together compile every source. A source none of
them compiles fails the check, so a new board or driver needs a config there.

## Pre-commit hook

A hook auto-formats staged C and H files and runs clang-tidy. Enable it once per clone:

```bash
git config core.hooksPath .githooks
```

## CI

`.github/workflows/build.yml` runs on every push and can also be started manually from the
Actions tab. It builds the ESP32-S3 N16R8 target and uploads a factory image as the
`AuraLink-ESP32S3-N16R8` artifact.

The lint script configures several ESP32-S3 variants to cover the default build and
optional audio backends. New source files should be included by one of those configurations
or explicitly excluded when they are not built for this target.

## Testing

There is no unit test framework — this is embedded firmware and testing means flashing
real hardware. When submitting a change, say which board and build environment you tested
on.

## Editing these docs

The site is built with [Zensical](https://zensical.org/) from Markdown in `docs/`. Every
page has an edit link in its top-right corner that takes you straight to the GitHub
editor, so small corrections need no local setup at all.

To preview locally:

```bash
python3 -m pip install -r docs/requirements.txt
zensical serve
```

Then open <http://127.0.0.1:8000>.

Configuration lives in `mkdocs.yml`. Zensical reads that format natively — it is the
successor to Material for MkDocs by the same team, so the file is unchanged from a
Material setup and switching back is just a dependency change.

The build runs in **strict mode**, so a broken internal link fails CI rather than shipping
a dead link. Adding a page means adding it to the `nav` section of `mkdocs.yml`.

Docs and code live in the same repository on purpose: a pull request that changes a GPIO
default or a Kconfig option should update the corresponding page in the same diff.
