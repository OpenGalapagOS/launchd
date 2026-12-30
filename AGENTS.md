# AGENTS.md

Guidance for working in this repository.

## Rules

The rules are those of DSX: read
[`AGENTS.md` on the `develop` branch of `thisisthepy/desktop-subsystem-for-everything`](https://github.com/thisisthepy/desktop-subsystem-for-everything/blob/develop/AGENTS.md)
first, all of it. This file has only what is different here.

Every part of GalapagOS keeps these as well:

- **Nothing of Apple's is in it:** no SDK, no file of macOS or iOS, no font, no SF Symbols. What Apple
  publishes as source is fetched at a pinned version and patched, and is not in the repository.
- **A licence is checked file by file before code is taken over.** It has to fit beside Apache-2.0. Code
  that names no licence is not taken, and neither is Darling's code under the GPL-3.0.
- **It runs inside the guest.** What reaches the computer outside is DSX's work.
- **An app built for macOS or iOS runs unchanged**, so names, symbols and class layouts are the same as
  Apple's, and not only the calls.
- **Nothing is made up.** A function that is not written yet says so, and gives no false answer.

The plan, the requirements and the decisions for all parts are in
[GalapagOS](https://github.com/OpenGalapagOS/GalapagOS/tree/develop), on its `develop` branch. When a change needs
a new decision there, say so in the pull request.

## Branches

`main` and `develop`, and no others that stay. Work happens on `develop`, and `main` gets it through a
pull request.

## What to know before a change

- **Done means:** `launchd` starts a service described by a `launchd.plist`, and an app exchanges messages
  with it through XPC.
- **A service and its client library change together, here.** No other repository writes or reads their
  messages. `notifyd` is the exception: `libsystem_notify` is built in Libsystem from the same Libnotify.
- **`launchd` and `libxpc` link nothing but `libSystem`.** `libxpc` also uses libobjc, which libSystem starts.
- **`libxpc` is built and tested by Libsystem's `build.py`**, with `LIBSYSTEM_LAUNCHD` set to this folder. A file
  added to `tests/programs/` is run there. When a change is merged here, take its commit into Libsystem's `revision`.
- **Darling's `libxpc` is GPL-3.0.** Do not copy from it.
- **launchd-842.92.1**: before a file is taken over, check its licence. These name none:
  `liblaunch/launchd.ops` and, in `src/`, `config.h`, `helper.defs`, `ktrace.c`, `ktrace.h`, `log.c`, `log.h`.
- **Versions are pinned in one place for all parts**, `systems/versions.toml` of GalapagOS. To take another
  version of a source, change it there first.
- **Fetched sources and build outputs stay out of git**, in `.scratch/` and `build/`.
- **What belongs here and what does not** is in the README, under "Where it ends". Ask
  before a change that moves that line, because another repository changes with it.
