# 넥서스 업로드 안내 (Skee HeadPart Lookup Fix 2.2.0)

## 1. 기본 정보 (Mod details)

| 항목 | 넣을 값 |
|---|---|
| Mod name | `Skee HeadPart Lookup Fix` |
| Version | `2.2.0` |
| Category | **Bug Fixes** (OverlayFix, cosave Load Crash Fix, Hitch Hunter 와 같은 분류) |
| Language | English |
| Author | 본인 닉네임 |
| Brief overview (요약, 350자 제한) | 아래 문구 |

요약 문구:
```
Removes a slow head part lookup in RaceMenu (skee64.dll) that causes stutter when a sculpted face is rebuilt in load orders with many head parts. Same result as the original, answered from a table. RaceMenu 0.5.0.0-beta (1.7.104), 0.4.20.0 Steam/GOG, 0.4.19.16 (AE) and 0.4.16 (SE).
```

## 2. 설명 (Description)

`description.bbcode` 내용을 통째로 붙여 넣는다. 에디터는 BBCode 모드로 둔다.

## 3. 태그 (Tags)

- Performance Optimization
- Bug Fixes
- Skyrim Script Extender (SKSE)
- Utilities for Players
- **AI-Generated Content**
  - 이 플러그인은 AI 도움으로 분석·작성했다.
  - 넥서스에 이 태그가 있고, Hitch Hunter 도 달았다.
  - 넥서스의 현재 AI 콘텐츠 규정을 확인한 뒤, 표시가 필요하면 단다.

## 4. 요구 사항 (Requirements)

| Nexus 모드 | ID | 메모 |
|---|---|---|
| Skyrim Script Extender (SKSE64) | 30379 | |
| Address Library for SKSE Plugins | 32444 | |
| RaceMenu | 19080 | `0.5.0.0-beta, 0.4.20.0 (Steam/GOG), 0.4.19.16 or 0.4.16 (SE)` |

- DLC: 필요 없음.
- VR 은 지원하지 않는다. VR 용 Address Library 는 넣지 않는다.

## 5. 파일 (Files)

| 항목 | 값 |
|---|---|
| File | `G:\skyrim-build\SkeeHeadPartLookupFix\SkeeHeadPartLookupFix-2.2.0.zip` (DLL 하나) |
| File name | `Skee HeadPart Lookup Fix` |
| Version | `2.2.0` |
| Category | Main Files |
| Description | `SE 1.5.97, AE 1.6.1170 / GOG and 1.7.104. One DLL, all supported RaceMenu builds.` |

- zip 은 `SKSE\Plugins\SkeeHeadPartLookupFix.dll` 구조라 MO2/Vortex 에서 바로 설치된다.
- 소스 코드: 아래 7번 참고.

## 5-1. 이미지 (Media)

`nexus/images/` (1920x1080 PNG). 첫 번째를 대표 이미지(Primary)로 지정한다.

| 파일 | 내용 |
|---|---|
| `01_main.png` | 타이틀 카드 (대표 이미지·썸네일용) |
| `02_how_it_works.png` | 원리 비교: 얼굴 한 번에 생성/해제 ~44만 쌍 → 표 조회 15회 |
| `03_log.png` | 실제 로그 화면 (패치 2곳, 75회 적중, 되돌아감 0회) |

만든 스크립트: 세션 임시 폴더의 `make_nexus_images.py` (필요하면 저장소로 옮길 것).

## 6. 권한 (Permissions) — 본인이 정할 것

흔한 선택은 다음과 같다.
- Upload permission: "You must get permission"
- Modification / Conversion: 허용 + 크레딧 표기 조건
- Asset use: 해당 없음(에셋 없음)
- Assets from others: **RaceMenu by Expired** 를 크레딧에 적는다.
  - 이 모드는 RaceMenu 파일을 포함하지도 수정하지도 않고, 실행 중 메모리만 바꾼다.

## 7. 소스 코드

- GitHub 공개 저장소: https://github.com/servaltullius/SkeeHeadPartLookupFix (MIT)
- 설명(`description.bbcode`) 맨 끝 "Source code" 항목에 링크가 들어 있다.
- 넥서스 Permissions 의 "Source" 칸에도 같은 주소를 적어 둔다.

## 8. 변경 기록 (Changelog)

```
2.2.0
- Supports RaceMenu 0.5.0.0-beta (game 1.7.104). Not yet tested in game: reports with the log file are welcome.
- Only that exact beta build is supported. If RaceMenu is rebuilt, this plugin needs an update.
- No change for the other RaceMenu builds.

2.1.1
- The log is now written next to skse64.log. On game 1.6.1130 and newer, 2.1.0 wrote it to Documents\My Games\Skyrim.INI\SKSE. You can delete that old log; it is no longer updated.
- The log is also created when the Documents path has characters outside the system code page (for example a Korean or Vietnamese account name).
- On game versions it does not support (1.7.x), the plugin now stays idle. 2.1.0 closed the game at startup with an error box.
- No change to the patches themselves.

2.1.0 - First public release.
- Supports RaceMenu 0.4.20.0 (Steam, GOG), 0.4.19.16 (AE) and 0.4.16 (SE).
- Sculpt head part lookup and GetHeadPartByName answered from a name table (same first-match result).
- Refuses to patch unless the exact skee64.dll build and every patched instruction match.
```

## 9. 올리기 전 체크

- [x] zip 의 DLL 이 게임에서 확인한 빌드인가 (2.2.0: 게임 1.6.1170 에서 patched 2줄, 15회 적중, 되돌아감 0. 2026-12-04 03:20 실행 확인)
- [ ] 게임 1.7.104 + RaceMenu 0.5.0.0-beta 에서 확인했는가 (patched 1줄, 세이브 로드 뒤 스컬프트한 얼굴이 정상)
- [ ] 설명 미리보기에서 BBCode 가 깨지지 않는가
- [ ] 요구 사항 3개를 연결했는가
- [ ] Permissions / Credits 에 Expired(RaceMenu) 가 들어갔는가
