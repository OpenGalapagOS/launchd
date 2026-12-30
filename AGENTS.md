# AGENTS.md

Guidance for working in this repository.

## Rules

The rules are those of GalapagOS and of DSX. Read both first, all of them:

- [`AGENTS.md` on the `develop` branch of `OpenGalapagOS/GalapagOS`](https://github.com/OpenGalapagOS/GalapagOS/blob/develop/AGENTS.md)
- [`AGENTS.md` on the `develop` branch of `thisisthepy/desktop-subsystem-for-everything`](https://github.com/thisisthepy/desktop-subsystem-for-everything/blob/develop/AGENTS.md)

The requirements (`O-FR-*`, `O-NFR-*`), the decisions, the plan and its stages (`G*`) are in GalapagOS's
documents. This file has only what is different here.

## Branches

`main` and `develop`, and no others that stay. Work happens on `develop`, and `main` gets it through a
pull request.

## What to know before a change

- Stage G4: the first programs on the kernel. O-FR-8 is the requirement.
- **A service and its client library change together, here.** No other repository writes or reads their
  messages. `notifyd` is the exception: `libsystem_notify` is built in Libsystem from the same Libnotify.
- **`launchd` and `libxpc` link nothing but `libSystem`.**
- **Darling's `libxpc` is GPL-3.0.** Do not copy from it.
- **launchd-842.92.1**: before a file is taken over, check its licence. These name none:
  `liblaunch/launchd.ops` and, in `src/`, `config.h`, `helper.defs`, `ktrace.c`, `ktrace.h`, `log.c`, `log.h`.
- **Versions are pinned in GalapagOS** (`systems/versions.toml`), those of the sources and that of this
  repository. Nothing is pinned here.
- **Fetched sources and build outputs stay out of git**, in `.scratch/` and `build/`.
- **What belongs here and what does not** is in the README, under "Where it ends". A change that moves
  that line is made in GalapagOS's documents first.
