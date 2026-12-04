# VEILPOINT 개발 도구와 Windows 빌드 PC 연결

이 구성은 개발용 도구를 설치하고 실제 파일 생성·변환을 검사한다. 사용자 PC의 설치나 연결 여부는 별도로 확인해야 한다. `agent-desktop`의 설치는 이 채팅에 대한 원격 접속을 자동으로 만들지 않는다. 현재 프로젝트의 Unreal 대상 버전은 **5.8**이다.

## Windows에서 처음 한 번

연결이 끝난 PC에서는 [아덴 섬 개발 기준](ADEN_ISLAND_OPEN_WORLD.md)과 아래 오픈월드 빌드 절차를 따른다.

1. Git이 없다면 PowerShell에서 `winget install --id Git.Git --exact --source winget`을 실행하고 새 터미널을 연다.
2. 기존 체크아웃이 없으면 아래 명령으로 받는다. 기존 작업 폴더가 있다면 변경 사항을 보존하면서 최신 main을 받는다.

```powershell
git clone https://github.com/bjw05099-design/veilpoint-battle-royale.git C:\VEILPOINT
cd C:\VEILPOINT
.\SETUP_GAME_DEV.cmd
```

3. 설치 창의 필요한 Windows 권한 요청을 처리한다. Epic Games Launcher에서 본인의 계정으로 로그인하고 **Unreal Engine 5.8**을 설치한다. 엔진 계정·라이선스·다운로드는 이 설치 코드가 대신 처리하지 않는다. Visual Studio 2022 **17.14 이상**, C++ 도구, Windows SDK 26100, **.NET Framework 4.8 SDK 및 대상 지정 팩** 구성은 `tools/game-dev/windows.vsconfig`를 사용한다. 기존에 적합한 도구가 있으면 `scripts/setup-game-dev.ps1 -Install -SkipBuildTools`로 중복 설치를 피할 수 있다.
4. 같은 PC에서 GitHub 본인 계정을 연결한다. 토큰이나 비밀번호를 채팅에 붙여 넣을 필요가 없다.

```powershell
gh auth login --scopes repo,workflow
.\CONNECT_BUILD_PC.cmd
```

기본 엔진 경로는 `C:\Program Files\Epic Games\UE_5.8`이다. 먼저 `Test-Path 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\Build.version'`으로 확인할 수 있다. 다른 위치에 설치했다면 Epic Games Launcher에서 확인한 **실제 UE_5.8 폴더**를 아래 입력창에 붙여 넣는다. 존재하지 않는 예제 드라이브 경로를 그대로 입력하지 않는다.

```powershell
$ueRoot = Read-Host 'Enter your actual UE_5.8 installation folder'
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\connect-build-pc.ps1 -EngineRoot $ueRoot
```

5. 연결 코드가 만든 **비공개** `bjw05099-design/veilpoint-build-pc` 저장소를 ChatGPT의 GitHub 연결이 읽고 쓸 수 있도록 허용한다. 그다음 `START_BUILD_PC.cmd`를 실행하고 창을 열어 둔다. `Ctrl+C`로 작업 수신을 중지한다. 시작 프로그램이나 백그라운드 서비스는 자동으로 등록하지 않는다.

첫 작업은 `preflight`다. 성공한 후 프로젝트의 Editor 빌드에는 `compile`을, 섬 맵이 준비된 후 출시 후보 패키징에는 `open-world-package`를 사용한다. PC와 실행기가 켜져 있어야 한다.

### 연결 단계에서 오류가 났을 때

- `Could not find NetFxSDK install dir` 또는 `SwarmInterface`: **Visual Studio Installer → Visual Studio Build Tools 2022 → 수정 → 개별 구성 요소**에서 **.NET Framework 4.8 SDK**와 **.NET Framework 4.8 대상 지정 팩**을 선택하고 설치를 완료한다. .NET 런타임이나 Unreal에 포함된 dotnet SDK만으로는 충족되지 않는다. 현재 사전 검사는 등록된 SDK 4.6 이상과 실제 x64 라이브러리·헤더를 확인한 후 통과한다.
- `DriveNotFoundException` 또는 엔진 폴더 없음: 실제 설치 경로를 사용한다. 드라이브를 새로 만들거나 엔진을 다시 설치할 필요가 있다는 뜻은 아니다.
- 최초 연결에서 `GraphQL: Could not resolve ... repository`와 `NativeCommandError`가 나온 구버전은 `git pull --ff-only`로 수정본을 받은 다음 연결을 다시 실행한다. Windows PowerShell 5.1에서 아직 없는 저장소/파일의 응답을 처리하던 문제를 수정했다.
- 현재 코드는 HTTP 404일 때만 새 저장소/파일 준비로 진행한다. 인증·권한·속도 제한·통신 오류는 생성 단계로 넘기지 않는다. 이미 있는 비공개 저장소와 동일한 설정 파일은 재사용하며, 다른 설정을 덮어쓰지 않는다.
- `d C:\VEILPOINT`는 오타다. 폴더 이동은 `cd C:\VEILPOINT`이며, 프롬프트가 이미 `PS C:\VEILPOINT>`이면 이동 명령을 다시 실행할 필요가 없다.

## 설치하는 도구

| 도구 | 용도 | 설치 방식 |
|---|---|---|
| agent-desktop 1.3.1 + 원본 소스 | 로컬 앱 관찰·조작, 로컬 MCP | 공식 릴리스 SHA-256와 소스 커밋 고정 |
| Blender 5.2.4 LTS | 모델 제작, GLB/FBX, 편집 원본 | 공식 휴대용 배포본 SHA-256 고정 |
| glTF Transform 4.5.1 | 메시 정리·LOD 생성 | 별도 npm 환경과 lockfile |
| meshoptimizer 1.3.0 | 메시 단순화 | 별도 npm 환경과 lockfile |
| Khronos glTF Validator 2.0.0-dev.3.10 | 모델 형식·버퍼 검사 | 별도 npm 환경과 lockfile |
| trimesh 5.2.1 / Open3D 0.20.0 | 크기·메시·광선 충돌·포인트클라우드 처리 | 별도 Python 가상환경 |
| xatlas 0.0.11 | UV 아틀라스 | 별도 Python 가상환경 |
| pyproj 3.8.0 / Rasterio 1.5.2 | 좌표계·지형 래스터 처리 | 별도 Python 가상환경 |
| Ruff 0.17.5 | Python 코드 검사 | 별도 Python 가상환경 |
| CMake 4.4.4 / Ninja 1.13.2 | 네이티브 개발 도구 빌드 | 별도 Python 가상환경의 실행 파일 |
| Tracy 0.15.0 | 프레임 분석·추적 데이터 변환 | 공식 릴리스 SHA-256 고정 |
| Git LFS / FFmpeg | 대용량 자산 관리·음원 변환 | 기존 설치 확인, Windows 설치에 포함 |
| RenderDoc | 실제 GPU 프레임 분석 | Windows 설치에 포함; GPU 캡처는 별도 검증 |

GitHub CLI·Git·Node·Python 및 Epic Games Launcher·Visual Studio는 Windows 준비 과정에 포함된다. Unreal과 Visual Studio는 오픈 소스로 분류하지 않는다. 실행 파일과 의존성은 `.tools/` 및 개발용 `node_modules/`에 저장하며 게임 실행 패키지에는 포함하지 않는다. Python의 직접 의존성은 버전을 고정하고, 실제 해결된 의존성과 다운로드 해시는 `.tools/python-install-report.json`에 기록한다.

## 실제로 수행하는 자산 제작

`src/simulation.js`의 항구 벽·화물 치수를 추출 → Blender에서 생성 → `.blend`, GLB, FBX 및 UCX 충돌 상자 생성 → Khronos 검사 → glTF Transform/meshoptimizer로 LOD 생성 → Open3D로 양쪽 출입구와 천장 검사 순서다.

```powershell
py -3.13 tools/game-dev/run-checks.py --install-python
```

Linux에서는 `python scripts/install-game-tools.py --tools agent-desktop blender tracy --with-agent-source`, `npm ci --prefix tools/game-dev --ignore-scripts`, `python tools/game-dev/run-checks.py --install-python`을 순서대로 실행한다. Ubuntu CI의 Open3D 실행에는 `libegl1 libgl1 libgomp1`, 음원 검사에는 `ffmpeg` 패키지가 필요하며 워크플로가 이를 설치한다. 이미 설치한 Python 환경을 재사용할 때는 마지막 명령의 `--install-python`을 생략한다.

출력은 `dist/game-assets/harbor/`와 `dist/game-dev/`에 있다. 최초 Linux 검증에서는 삼각형 **984 → 388**, GLB **45,640 → 18,932 bytes**, glTF 오류·경고 **0**을 확인했다. 원본 구조물은 **16 × 20 × 9.18m**, 양쪽 출입구는 **4m**다. 이는 원본 프로토타입 자산이며 아덴 실측 건물이나 완성된 실사 아트라는 의미가 아니다. 지형 입출력과 좌표계 검사는 합성 데이터이며 실제 도시 지형 수집을 완료했다는 뜻도 아니다.

`VEILPOINT game development tools` CI가 Linux와 Windows에서 실제 Blender 내보내기, GLB 검사, 지형·UV 도구, Tracy 형식 변환을 실행하고 결과 자산을 보관한다. 생성 FBX의 Unreal 임포트와 인게임 렌더는 엔진이 있는 PC에서 별도로 확인해야 한다.

## 로컬 데스크톱 제어와 네이티브 빌드

`.tools/mcp.agent-desktop.json`은 **PC에서 실행되는 MCP 지원 에이전트**를 위한 stdio 설정이다. 원격 HTTP 서버나 공개 포트를 열지 않는다. 먼저 `agent-desktop skills get desktop`, `agent-desktop skills get platform`, `agent-desktop status`로 실제 플랫폼과 권한을 확인한다. 현재 개발용 Linux 환경에서는 실행 파일이 동작하지만 데스크톱 접근 버스가 차단돼 있으며, 이를 다른 PC에 연결됐다는 뜻으로 해석하면 안 된다.

빌드 연결은 [GitHub의 비공개 실행기 안내](https://docs.github.com/en/actions/how-tos/manage-runners/self-hosted-runners/add-runners)에 따라 별도 비공개 저장소를 사용한다. 공개 게임 저장소에는 개인 PC 실행기를 등록하지 않는다. 비공개 저장소의 `build-request.json` 형식은 다음과 같다.

```json
{"schema":"veilpoint-pc-build-v1","source_sha":"<main에 이미 병합된 40자리 커밋 SHA>","operation":"compile"}
```

실제 파일에는 SHA를 대입해야 한다. 명령 문자열·외부 저장소·임의 브랜치는 입력받지 않는다. 요청은 소유자와 main으로 제한하며, 게임의 main 이력에 포함된 정확한 커밋을 확인한 뒤 별도 작업 디렉터리에서 실행한다. `compile`은 병렬 작업을 2개로 제한해 Editor 모듈을 빌드한다. 종료 코드가 0이어도 실제 DLL이 없으면 실패 처리한다. ### 오픈월드 패키지

`open-world-package`는 UE5.8 Win64 Shipping 후보를 생성한다. 섬의 시작
맵은 `/Game/Maps/AdenIsland`이며 Unreal에서 저장한 맵과
`GameDefaultMap` 설정을 모두 확인한다. 저장한 섬 맵이 준비되면 이
빌드 요청을 사용한다. 비공개 컨트롤러의 워크플로에는
[최신 템플릿](../tools/game-dev/private-controller/native.yml)이 필요하다.

로컬에서 엔진과 맵을 확인하려면 다음 사전 점검을 실행한다. 패키징 때는
`-PreflightOnly`를 뺀다. 재시도에는 새 빈 출력 폴더를
`-ArchiveDirectory`로 지정할 수 있다.

```powershell
.\scripts\build-native-win64.ps1 -EngineRoot $ueRoot -Configuration Shipping -OpenWorld -PreflightOnly
```

기본 출력은 `dist/open-world-win64/Windows`다. 배포용 폴더의 전체
파일 합계를 매니페스트의 `installedBytes`에 기록한다.
100,000,000,000바이트 이상이면 패키지 검사를 실패 처리한다.
실제 실행·탐색·미션·GPU 검증 결과는 패키지 기록과 별도로 남긴다.

### 이전 CH01 패키지 회귀 검증

`author-package`는 기존 CH01 호환 작업이다. 해당 버전의 회귀 검증이
필요할 때 [CH01 검증 기록](VEILPOINT_PC_VALIDATION_QUEUE_KO.md)에 있는
커밋과 별도 작업 디렉터리를 사용한다. 아래 실행·보존 절차는 그
회귀 패키지에 적용된다.

생성된 `Windows` 폴더 전체를 복사한 다음 `PLAY_VEILPOINT.cmd`로 실행한다. 이 실행기는 로그 경로를 같은 패키지의 `Veilpoint/Saved/Logs/Veilpoint.log`로 지정한다. `OPEN_LOGS.cmd`로 실제 폴더를 열 수 있으며, `BUILD_INFO.json`에서 소스 커밋을 확인한다. AppData 폴더가 없는 설치에서 빈 폴더를 만들 필요가 없다.

ESC 메뉴에서 마우스 클릭 또는 방향키·Enter로 재개, 그래픽 프리셋, 렌더 비율, 프레임 제한, V-Sync와 종료를 선택한다. 온라인에서는 메뉴를 열어도 서버가 멈추지 않는다. 메뉴 클릭은 발사로 전달되지 않으며, 메뉴를 열면 F9 측정은 취소해 설정 변경 전후의 프레임을 섞지 않는다. F 상호작용·L 조명·가운데 마우스 버튼 위치 표시를 사용한다. 네이티브 위치 표시는 실제로 맞힌 표면에 8초간 표시하는 개인용 표식이며, 분대 공유나 적 추적 기능은 아니다.

`author-package`는 저장된 맵을 다시 열어 조명·재질을 확인하고, 패키징 후 별도 게임 프로세스를 `-RenderOffscreen -VPVisualSmoke`로 최대 90초 실행한다. 창 버퍼 대신 실제 카메라의 SceneCapture와 게임의 동일한 HUD 코드를 GPU 렌더 타깃에 그려 월드·메뉴·표식 PNG를 저장한다. 중심부 밝기, 메뉴 클릭 영역과 열기/재개, 렌더 비율 변경/복원, 표면 표시와 만료를 비공개 빌드 증거에 보관한다. SM6, 세 조명 액터, 최소 밝기와 이미지 파일을 확인한다. 실패하면 `PACKAGED_VISUAL_SMOKE_FAILED`로 남긴다. 이 오프스크린 검사는 실제 창 출력, 키보드·마우스 입력, 전체 스토리 진행과 GPU 성능 검증을 대신하지 않는다.

CH01 기본 재질은 프로젝트가 직접 생성한 단색 PBR 블록아웃이다. 포장·벽·금속의 색과 거칠기를 구분하지만 실사 텍스처나 실측 아덴 아트라는 의미는 아니다.

오프스크린 검사까지 통과한 패키지는 설정된 도구 폴더의 `native-packages/<소스 SHA 앞 12자리>-<UTC 시각>/Windows`에 별도로 보존한다. 기본 PC 경로는 `C:\VEILPOINT\.tools\native-packages`이며 `latest-verified.json`이 최신 보존 폴더를 가리킨다. 다음 빌드의 작업 폴더 정리로 이 복사본이 사라지지 않으며 기존 바탕 화면 패키지도 덮어쓰지 않는다.

## GitHub 인기 프로젝트 조사

2026-11-14 GitHub Trending, 게임 개발·메시 처리 주제의 인기순 목록을 살펴보고 관련 후보의 실제 stars·최근 수정·라이선스를 기록했다. `tools/game-dev/github-tool-selection.json`은 **조사 대상 안에서의 비교**이며 GitHub 전체 순위가 아니다.

FFmpeg, Ruff, Tracy, Open3D, meshoptimizer, trimesh, xatlas, Rasterio, glTF Transform, pyproj, glTF Validator를 개발 도구로 채택했다. RenderDoc은 Windows 설치 대상으로 포함했다. Assimp는 현재 Blender 변환 경로로 충족돼 추가하지 않았다. mapshaper는 설치 시 오래된 의존성 경고를 확인해 제거했으며 지도 처리에는 pyproj·Rasterio를 사용한다. 다른 게임 엔진이나 대규모 런타임 라이브러리는 현재 UE5 프로젝트에 필요할 때 따로 검토한다.

공식 프로젝트와 라이선스는 lockfile·조사 기록의 링크를 기준으로 확인한다. stars 수가 유지보수 상태, 라이선스 적합성 또는 VEILPOINT에서의 검증을 대신하지 않는다.

### 2026-11-16 Lumen cache and actual game viewport

The daylight camera reaches EV14. `r.EyeAdaptation.CachedLightingPreExposure=8` keeps this inside the shared Lumen/realtime-sky cache range; it does not disable warnings or Lumen. Each author-package now also runs a bounded windowed diagnostic and reads only its own viewport, including the main-view warning band and a sky-facing camera. Offscreen and window readback are separate evidence; neither certifies physical keyboard input or GPU performance. The scene brightness sample excludes both HUD plates.

### Native mission equipment and original Blender harbor

The native CH01 relay cabinet, signal cabinet, record tables, route signs and exit bollards are grounded physical props. They remain after use; their F prompts still depend on authoritative distance, facing, line of sight and current mission state. The lever follows the actual relay/signal state. A six-second action notice shows inspected notes, route changes and the verified offline save result.

ESC → Save mission progress uses the same verified primary/backup checkpoint as automatic mission saves. It stores the existing mission/civilian fields, not the player's position, ammunition or health. On resume the player restarts at the mission spawn. Online/BR/dead-player contexts cannot use this local save action.

`ContentSource/OriginalHarbor` preserves the verified editable Blender original and FBX. The map author imports ten visual meshes and nine named convex colliders at (110m, -75m), reloads the saved map and checks 16×20×9.18m bounds. A bounded native diagnostic checks three lines through both four-metre doorways plus the side wall and roof. This is original prototype art.

The packaged diagnostic now also uses the real F interaction entrypoint to reject remote/behind interactions, repair the relay, reuse the signal, read optional records, finish the south route, wait for the east door and finish the east route. These sessions use separate diagnostic save slots, preserving the player's campaign. Test placement is automated; this is not human keyboard/mouse or full campaign validation.

A successful native job writes `C:\VEILPOINT\.tools\native-packages\PLAY_LATEST_VEILPOINT.cmd`. This stable launcher resolves the most recent package that passed both render modes and validates its packaged source SHA. A desktop shortcut to this launcher will continue opening subsequent verified packages; moving individual executable files is unnecessary. The folder still includes older verified builds.

FBX import uses one exported visual mesh and its matching UCX per file, following Epic's documented multi-mesh collision limitation. The source recipe, per-part hashes, ten imported actors and nine imported convex colliders are checked separately from runtime passage traces.
