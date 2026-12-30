# launchd

**The first process of GalapagOS, and the services it starts.**

[![License: Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)

**English** · [한국어](docs/locales/README_ko.md)

> launchd is part of GalapagOS, an independent implementation. It is not affiliated with, endorsed
> by or sponsored by Apple Inc. See [Trademarks](#trademarks).

## What it is

`launchd` is the first program the kernel starts. It starts every other service, and starts one again when
it ends. This repository is for it, for `libxpc`, through which programs and services talk, and for the
services every app expects to be running.

[GalapagOS](https://github.com/OpenGalapagOS/GalapagOS) is where the parts are put together and the
version of each is pinned.

## Status

Nothing is written yet. This is the first part to be written after the base ([Libsystem](https://github.com/OpenGalapagOS/Libsystem)), because the first programs run under it.

## What it holds

| Part | What it does |
|---|---|
| `launchd`, `launchctl` | starts, watches and ends services, from their `launchd.plist` |
| `libxpc` | the messages between programs and services. On macOS it is a member of `libSystem`; until it is written, Libsystem has a stand-in that says no service is there |
| `notifyd`, `logd`, `syslogd` | notifications between processes, and the log |
| `cfprefsd` | the settings of apps |
| `pboard` | copy and paste |
| The font service | the list of installed fonts. Reading a font is CoreText's work |

## What it starts from

| Part | Source |
|---|---|
| `launchd` | Apple's last published version, launchd-842.92.1, whose source files name the Apache License 2.0 except for seven that name none. Whether it is adapted or written anew is not decided |
| `notifyd`, `syslogd` | Apple's published Libnotify and syslog, at pinned versions with small patches |
| `libxpc` and the rest | written here. Darling's libxpc is under the GPL-3.0 and is not used |

## Where it ends

- **A service and the library that talks to it are both here.** Their messages are private to the two, so a change to one is a change to the other. Foundation and AppKit call the library. The exception is `notifyd`: its library is in Libsystem, and both are made from the same published source.
- **`launchd` and `libxpc` use `libSystem` alone.** Foundation stands on them, so they cannot stand on Foundation.
- **What reaches the computer outside**, such as its clipboard, goes through DSX and not through a call to its operating system.

## Contributing

Work happens on the `develop` branch, and `main` gets it through a pull request. Open a pull request
against `develop`, with one logical change per commit and a test for every behaviour change.

## License

[Apache-2.0](LICENSE) for what is written here. Each patch has the licence of the file it changes, which for most
of Apple's sources is the Apple Public Source License 2.0. The fetched sources keep their own.

## Trademarks

Apple and macOS are trademarks of Apple Inc., registered in the U.S. and other countries.
They are used here only to say what launchd is compatible with.
