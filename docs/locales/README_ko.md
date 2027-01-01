# launchd

**GalapagOS의 첫 프로세스와 그것이 켜는 서비스입니다.**

[English](../../README.md) · **한국어**

> launchd는 독립 구현인 GalapagOS의 한 부분입니다. Apple Inc.와 제휴하거나 Apple의 승인이나 후원을
> 받지 않았습니다. [상표](#상표)를 보십시오.

## 무엇인가

`launchd` 는 커널이 처음 켜는 프로그램입니다. 다른 서비스를 모두 켜고, 끝나면 다시 켭니다. 이 레포는
`launchd` 와, 프로그램과 서비스가 말하는 길인 `libxpc`, 그리고 모든 앱이 켜져 있다고 여기는 서비스를
맡습니다.

[GalapagOS](https://github.com/OpenGalapagOS/GalapagOS)는 부분들을 합치고 저마다의 판을 고정하는
레포입니다.

## 상태

첫 프로그램들이 이 위에서 돌기 때문에, 바탕([Libsystem](https://github.com/OpenGalapagOS/Libsystem)) 다음으로 가장
먼저 씁니다.

- **`libxpc`:** 메시지를 이루는 자료형을 x86_64와 arm64용으로 썼습니다. 값을 만들고, 읽고, 바꾸고, 복사하고,
  비교하고, 설명하고, 바이트로 바꿨다가 되돌립니다(`include/xpc/xpc.h`). 연결도 썼습니다
  (`include/xpc/connection.h`). 메시지를 순서대로 보내고, 답을 받고, 파일과 포트를 함께 넘기고, 상대가 끝나면
  압니다. 지금까지는 Libsystem의 시험대에서 한 프로그램 안의 두 끝으로 시험했습니다. 서비스는 launchd에 물어서
  찾습니다.
- **`launchd`** 는 서비스의 설명(`launchd.plist`)을 읽고, 불러왔을 때나 `MachServices` 의 이름으로 메시지가 왔을 때나
  정한 때에 서비스를 켜고, `KeepAlive` 에 적힌 대로 다시 켭니다. **`launchctl`** 로 불러오고, 내리고, 켜고, 끄고,
  목록을 봅니다. 언제 켜고 끌지는 시험대에서 시험이 프로세스를 대신해 확인했습니다. 진짜 프로세스를 켜는 것은 DSX가
  있어야 해서 아직 돌려 보지 못했습니다. `Sockets`, `WatchPaths`, `QueueDirectories`, `RootDirectory`,
  `LaunchEvents` 는 아직 없습니다.
- **나머지**는 아직 쓰지 않았습니다.

## 짓고 시험하는 법

`libxpc` 는 `libSystem` 의 구성원이라 Libsystem이 짓고, `tests/programs/` 도 거기서 지은 파일로 돌립니다.
Libsystem을 받은 폴더에서 이렇게 합니다.

```sh
LIBSYSTEM_LAUNCHD=<이 폴더> uv run --no-project python build.py check
```

파일마다 하는 일은 영어 README의 표에 있습니다.

## 담는 것

| 부분 | 하는 일 |
|---|---|
| `launchd`, `launchctl` | `launchd.plist` 를 읽어 서비스를 켜고, 지켜보고, 끕니다 |
| `libxpc` | 프로그램과 서비스 사이의 메시지입니다. macOS에서처럼 `libSystem` 의 구성원입니다 |
| `notifyd`, `logd`, `syslogd` | 프로세스 사이의 알림과 기록입니다 |
| `cfprefsd` | 앱의 설정입니다 |
| `pboard` | 복사와 붙여넣기입니다 |
| 글꼴 서비스 | 설치된 글꼴의 목록입니다. 글꼴을 읽는 일은 CoreText가 합니다 |

## 시작하는 곳

| 부분 | 소스 |
|---|---|
| `launchd` | Apple이 마지막으로 공개한 launchd-842.92.1입니다. 소스 파일에 Apache License 2.0이 적혀 있고, 파일 일곱 개에는 라이선스가 적혀 있지 않습니다. 고쳐 쓸지 새로 쓸지는 정하지 않았습니다 |
| `notifyd`, `syslogd` | Apple이 공개한 Libnotify와 syslog를 고정한 판으로 받아 작은 패치를 댑니다 |
| `libxpc` 와 나머지 | 여기서 새로 씁니다. Darling의 libxpc는 GPL-3.0이라 쓰지 않습니다 |

## 경계

- **서비스와, 그 서비스에 말하는 라이브러리가 함께 있습니다.** 둘 사이의 메시지는 둘만 알므로 하나를 고치면 다른 하나도 고쳐야 합니다. Foundation과 AppKit은 그 라이브러리를 부릅니다. `notifyd` 만은 예외로, 라이브러리가 Libsystem에 있고 둘 다 같은 공개 소스로 짓습니다.
- **`launchd` 와 `libxpc` 는 `libSystem` 만 씁니다.** Foundation이 이 위에 서므로, 거꾸로 Foundation을 쓸 수 없습니다.
- **바깥 컴퓨터에 닿는 일**(클립보드 등)은 DSX를 거치고, 그 운영체제를 직접 부르지 않습니다.

## 기여

일은 `develop` 브랜치에서 하고, `main` 은 PR로 받습니다. PR은 `develop` 에 열어 주십시오. commit 하나에
변경 하나를 담고, 동작이 바뀌면 시험을 함께 넣습니다.

## 라이선스

여기서 쓴 것은 [Apache-2.0](../../LICENSE)입니다. 패치는 고치는 파일의 라이선스를 따르고, Apple 소스의 대부분은
Apple Public Source License 2.0입니다. 받아 오는 소스는 저마다의 라이선스를 지킵니다.

## 상표

Apple과 macOS는 미국과 그 밖의 나라에 등록된 Apple Inc.의 상표입니다.
여기서는 launchd가 무엇과 호환되는지 말하는 데만 씁니다.
