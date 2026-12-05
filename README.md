# MyPaint — Studio Drafting Table Paint & Clean-Room Vision Studio

Windows 11 그림판(MS Paint)의 직관적인 드로잉 경험에 다중 레이어 스튜디오 워크플로우와 **순수 C++17 자체 구현 영상처리 엔진(Magic Wand · GrabCut Remove Background)**을 결합한 독립 실행형 Windows 데스크톱 애플리케이션입니다.

> **핵심 설계 원칙**: 외부 서드파티 라이브러리(OpenCV, GDI+ 래퍼, GoogleTest 등)와 외부 런타임 DLL 의존성 **0** — 오직 **C++17 STL**, **Static MFC (`CDialog` `CMyPaintDlg`)**, **Windows 10/11 SDK (Direct2D + DirectWrite + WIC)**만으로 구현하여 단일 실행 파일(`x64\Release\MyPaint.exe`)로 동작합니다.

---

## 1. 프로젝트 개요 (Project Overview)

| 항목 | 사양 |
| :--- | :--- |
| **애플리케이션** | `MyPaint.exe` (`x64\Release\MyPaint.exe`) |
| **프레임워크** | MFC Dialog-based (`CMyPaintApp` / `CMyPaintDlg` in `MyPaint.h/.cpp`, `MyPaintDlg.h/.cpp`) |
| **언어 / 컴파일러** | C++17 (`stdcpp17`), MSVC `v143` (Visual Studio 2022), `/W4`, `/utf-8`, `/MT` |
| **그래픽 & I/O 백엔드** | Direct2D (`d2d1.lib`), DirectWrite (`dwrite.lib`), WIC (`windowscodecs.lib`), DWM/UxTheme |
| **픽셀 데이터 불변식** | CPU `PixelBuffer` — Straight (Non-Premultiplied) BGRA32 단일 진실 공급원(SSOT), Direct2D 업로드 시에만 Premultiplied 변환 |
| **외부 의존성** | **없음** (`UseOfMfc=Static`, `/MT` 정적 링크, Windows 기본 시스템 DLL만 참조) |
| **DPI 대응** | `PerMonitorHighDPIAware` (`WM_DPICHANGED` 동적 스케일링, 100% / 150% / 200% 지원) |

---

## 2. 핵심 구현 기능 & "나만의 아이디어" (Features & Clean-Room Vision)

### 2.1 Windows 11 그림판 기본 기능 & 다중 레이어 엔진

- **캔버스 & 뷰포트 (`ui/CanvasView.*`)**
  - Direct2D 하드웨어 가속 렌더링 + Dirty-Rect 부분 업로드(`ID2D1Bitmap::CopyFromMemory`)로 고해상도 4K 캔버스에서도 쾌적한 편집 성능 유지
  - `12.5%` ~ `800%` 줌(`Ctrl+Wheel` 커서 중심 확대/축소, `Ctrl+0` 화면 맞춤, `Ctrl+1` 100%), `Space+Drag` / 휠 클릭 팬, 투명 체커보드, 눈금자(`Ctrl+R`), 픽셀 격자선(`Ctrl+G`)
- **다중 레이어 & 히스토리 (`core/Document.*`, `core/Layer.*`, `core/HistoryManager.*`)**
  - 레이어 추가 / 복제 / 삭제 / 순서 이동 / 가시성 토글 / 불투명도(`0~100%`) / 아래로 병합(`MergeDown`) / 전체 평탄화(`FlattenAll`)
  - `Normal`, `Multiply`, `Screen`, `Overlay` 블렌드 모드 및 Straight Porter-Duff Source-Over 합성
  - 커맨드 패턴 기반 **50단계 Undo/Redo** (`PixelTileDeltaCommand`, `LayerSnapshotCommand`, `SelectionChangeCommand`, `DocumentSnapshotCommand`), **512MB 메모리 상한** 자동 축출(Eviction)
- **드로잉·선택·변형 도구 (`tools/*`)**
  - **연필(`Pencil`)**: 1~8px 크기, Anti-Alias on/off
  - **5종 브러시(`BrushTool`)**: `Round`, `Calligraphy`(각도 `DetentDial` 연동), `Airbrush`(결정론적 PRNG 스프레이), `Marker`(스트로크 내 알파 상한 누적), `OilCrayon`(텍스처 대브)
  - **지우개(`Eraser`)**: 선택 마스크(`SelectionMask`)를 존중하며 활성 레이어 알파를 `0`으로 제거
  - **채우기(`FillTool`)**: 비재귀 Scanline Flood Fill + Tolerance(`0~255`), 좌클릭 전경색 / 우클릭 배경색
  - **10종 도형(`ShapeTool`)**: `Line`, `BezierCurve`(4점 2-컨트롤), `Rectangle`, `RoundedRect`, `Ellipse`, `Polygon`(다중 클릭), `RightTriangle`, `IsoTriangle`, `Arrow`, `Star` (`Shift` 45°/1:1 비율 고정, 벡터 미리보기 후 확정 시 래스터화)
  - **인라인 텍스트(`TextTool` + `TextRasterizerDWrite`)**: 캔버스 위 보더리스 `CEdit` 인라인 입력으로 한글 IME 조합(`WM_IME_COMPOSITION`) 완벽 지원, 글꼴/크기/B/I/U 스타일 적용 후 DirectWrite 래스터화
  - **선택 & 변형(`SelectTool`, `Document`)**: 사각형(`SelectRect`)·자유형(`SelectLasso`) 선택, 플로팅 픽셀 이동 및 8-핸들 크기 조절(`Nearest`/`Bilinear`), 자르기(`Crop`), 90° 좌/우 회전, 180° 회전, 좌우/상하 반전, 이미지/캔버스 크기 조정(비율 잠금 포함)
  - **스포이드 & 돋보기(`PickerZoomTool`)**: 현재 레이어/합성 픽셀 샘플링 전환, 이산 줌 단계(`12.5%`~`800%`)
- **파일 입출력 & 클립보드 (`core/ImageIO.*`)**
  - WIC 기반 `PNG`(32bpp 알파 유지), `JPEG`(품질 `1~100` 다이얼로그, 투명 영역 흰색 평탄화), `BMP`, `GIF`, `TIFF` 열기/저장 및 Drag & Drop(`WM_DROPFILES`)
  - 클립보드 복사/붙여넣기 시 알파 보존을 위해 등록 포맷 `"PNG"`와 `CF_DIBV5`(`BITMAPV5HEADER`)를 동시 기록·우선 복원

---

### 2.2 나만의 아이디어 ① — Magic Wand Tool (`tools/MagicWandTool.*`, `vision/ColorSpace.*`)

클릭 한 번으로 색상 유사도 기반 영역을 선택하는 마술봉 도구(`W`)를 외부 라이브러리 없이 순수 C++17로 구현했습니다.

- **비재귀 Flat BFS Flood Fill**:
  - `std::vector<uint32_t>` 평면 큐와 `std::vector<uint8_t>` 방문 배열을 사용한 4방향 BFS로, 2048×2048 이상의 나선형/복잡 패턴에서도 재귀 호출 스택 오버플로우가 발생하지 않습니다.
- **이중 색상 거리 모델 (`ColorDistanceMetric`)**:
  - `RgbEuclidean`: $\sqrt{(\Delta R^2 + \Delta G^2 + \Delta B^2)/3}$ 기반 빠른 RGB 유클리드 거리
  - `CieLabDeltaE76`: `vision/ColorSpace`에서 sRGB $\to$ Linear RGB $\to$ D65 XYZ $\to$ CIE $L^*a^*b^*$ 변환 후 인간 시각 인지에 부합하는 $\Delta E_{76}$ 지각 거리 계산
- **정밀 제어 옵션**:
  - `Contiguous`(인접 영역) vs `Global`(캔버스 전체 스캔) 전환
  - `Sample All Layers`(합성 버퍼 기준) vs 현재 레이어 기준 샘플링
  - `Tolerance` (`0~255`, `NotchSlider`), `Feather` (`0~10px` 3-pass 분리형 박스 블러 기반 경계 페더링)
  - 선택 조합: 기본(새 선택), `Shift+Click`(영역 추가), `Alt+Click`(영역 빼기), `Ctrl+Shift+I`(선택 반전)
- **60fps Marching Ants 애니메이션**:
  - `SelectionMask::ExtractBoundarySegments()`가 `alpha >= 128` 경계의 공선(colinear) 수평/수직 세그먼트를 병합 추출하여 부드러운 점선 외곽선을 렌더링합니다.

---

### 2.3 나만의 아이디어 ② — Remove Background (`vision/GMM.*`, `GCGraph.*`, `GrabCutEngine.*`, `RemoveBgWorker.*`)

OpenCV 바이너리나 소스를 일체 링크·복사하지 않고, **GrabCut (Rother et al., SIGGRAPH 2004)** 알고리즘 파이프라인을 순수 C++17 STL만으로 클린룸(Clean-Room) 설계·구현했습니다.

1. **초기화 모드 (`GrabCutInitMode`)**:
   - `AutoMarginRect`: 이미지 사방 **6% 자동 여백**을 배경(`GC_BGD`), 중앙부를 추정 전경(`GC_PR_FGD`)으로 자동 설정해 **원클릭 배경 제거** 실행
   - `UserRect`: 사용자가 지정한 선택 영역(`SelectionMask::Bounds()`)을 ROI로 사용
   - `MaskRefinement`: **전경 마커(`GC_FGD`, 초록 `#16A34A`)** 및 **배경 마커(`GC_BGD`, 빨강 `#DC2626`)** 브러시로 덧칠한 뒤 기존 세션 상태(`GrabCutSessionState`)를 재사용하여 즉시 대화형 재분할
2. **색상 모델링 (`vision/GMM.*`)**:
   - 전경/배경 각각 **$K = 5$개의 3D 가우시안 혼합 모델(GMM)**을 학습
   - 자체 구현 **K-Means++** 초기화 및 공분산 대각선 정규화($\epsilon = 0.01$)를 적용하여 단색·저분산 이미지에서도 행렬식 특이점(`det <= 0`, `NaN`)을 원천 차단
3. **에너지 최적화 (`vision/GCGraph.*`)**:
   - **Boykov-Kolmogorov (2004) Min-Cut / Max-Flow** 그래프 솔버를 자체 구현
   - 데이터 항(t-links: 전경/배경 GMM 음의 로그 우도 $-\ln P$, 확정 마커 $\lambda = 9\gamma$)과 8방향 평활화 항(n-links: $V(m,n) = \frac{\gamma}{\text{dist}(m,n)} \exp(-\beta \|z_m - z_n\|^2)$, $\gamma = 50$)을 결합해 EM + Min-Cut을 반복(기본 4회)
4. **고해상도 최적화 & 경계 후처리 (`vision/GrabCutEngine.*`)**:
   - 장변이 `640px`를 초과하는 이미지는 작업 해상도로 영역 평균 다운샘플링하여 4K 이미지도 빠르게 분할
   - `MaskRefinement` 시 풀해상도 마커 브러시 트라이맵을 작업 해상도로 **박스 프로젝션(Box-Projection)**하여 얇은 브러시 스트로크가 다운샘플링으로 누락되지 않도록 보장
   - 원본 해상도로 바이리니어 업샘플링 후 경계 대역에 **Joint Bilateral Filter**(원본 RGB 에지 가이드)를 적용해 계단 현상(Jaggies) 제거
5. **비동기 실행 & 결과 적용 (`vision/RemoveBgWorker.*`)**:
   - `PixelBuffer`와 `GrabCutSessionState`를 **값 복사(Value-Copy)**로 `std::thread` 워커에 전달하여 UI/문서 메모리와 완전히 격리하며, 진행률 콜백 및 취소(`Cancel`) 지원
   - 완료 후 **현재 레이어 알파 적용(`ApplyAlphaToActiveLayer`)**, **새 레이어로 피사체 추출(`ExtractSubjectToNewLayer`)**, **선택 마스크 변환(`ConvertToSelectionMask`)**을 Undo 히스토리와 함께 제공

---

### 2.4 UI/UX 설계 — "Studio Drafting Table" & `ui-moments` 커스텀 컨트롤

- **`avoid-ai-design` 원칙 반영 (`ui/Theme.*`, `ui/LayoutMetrics.*`)**:
  - 장식적 그라데이션·네온 글로우·과도한 카드 여백을 배제하고, 캔버스를 돋보이게 하는 절제된 뉴트럴 톤과 단일 기능 액센트(`Drafting Cobalt #2563EB`), 4px 그리드, 1px 헤어라인 보더, `Consolas` 고정폭 수치 표기를 채택했습니다.
- **즉시 Light / Dark 모드 전환 (`Ctrl+T` / `F8`)**:
  - Light(`#E8E9EC` 워크스페이스 / `#F6F7F9` 패널) ↔ Dark(`#141619` 워크스페이스 / `#1E2126` 패널) 즉시 전환, Windows DWM 타이틀바 다크 모드(`DWMWA_USE_IMMERSIVE_DARK_MODE`) 동기화, 런타임 아이콘 틴팅(`Theme::textPrimary`) 자동 갱신.
- **네이티브 `ui-moments` 스타일 Direct2D 컨트롤 (`ui/controls/*`)**:
  - `NotchSlider`: 주요 프리셋 값에 자석 스냅과 툴팁을 제공하는 눈금 슬라이더 (브러시 크기, 불투명도, Tolerance, Feather, 줌)
  - `DetentDial`: 15° 디텐트 눈금 스냅이 있는 원형 다이얼 (캘리그라피 각도 조절)
  - `HueOrbit`: 외곽 Hue 링 + 내부 SV 사각 피커 + 실시간 RGB/HSV/HEX 동기화 팝업
  - `InkSwitch`: 시스템 애니메이션 설정(`SPI_GETCLIENTAREAANIMATION`)을 존중하는 140ms Ease-Out 토글 스위치
  - `SegmentedTabs`: 150ms Ease-Out 슬라이딩 인디케이터를 갖춘 세그먼트 탭
- **정적 임베딩 리소스 (`MyPaint/res/`, `MyPaint/MyPaint.rc`)**:
  - 28종의 64×64 모노크롬 알파 마스크 PNG 아이콘(`IDB_ICON_*` `RCDATA`)과 4개 해상도(16/32/48/256px)를 포함한 `MyPaint.ico`(`IDI_MYPAINT`)를 `.rc`에 정적 임베딩하여 실행 시 WIC으로 메모리에서 직접 로드합니다.

---

## 3. 프로젝트 아키텍처 (Directory & Module Structure)

```text
glim_portfolio/
├── MyPaint.sln                     # Visual Studio 2022 솔루션 (Debug|x64, Release|x64)
├── README.md                       # 프로젝트 포트폴리오 & 기술 문서
├── Documents/
│   └── 01_requirement.md           # 요구사항 분석, D-1~D-6 확정 결정사항 및 설계 명세
├── MyPaint/
│   ├── MyPaint.vcxproj             # v143, x64, stdcpp17, UseOfMfc=Static, /MT, /W4, /utf-8
│   ├── MyPaint.h / .cpp            # CMyPaintApp (STA COM 생명주기 관리)
│   ├── MyPaintDlg.h / .cpp         # CMyPaintDlg (메인 프레임, 단축키 가드, Drag&Drop, 워커 조율)
│   ├── MyPaint.rc / Resource.h     # IDI_MYPAINT, 28종 RCDATA 아이콘, IDR_MAIN_ACCEL
│   ├── core/                       # [순수 C++17] 문서 & 픽셀 엔진 (ImageIO만 WIC/Clipboard 사용)
│   │   ├── Types.h                 # PointI/F, RectI, ColorBGRA, BlendMode, CombineMode
│   │   ├── PixelBuffer.h / .cpp    # Straight BGRA32 버퍼, Premul 변환, Porter-Duff 블렌드, 기하 변형
│   │   ├── SelectionMask.h / .cpp  # 8-bit 알파 선택 마스크, 스캔라인 다각형, Feather, 경계 세그먼트
│   │   ├── Layer.h / .cpp          # 레이어 모델 (id, name, visible, locked, opacity, blendMode)
│   │   ├── Document.h / .cpp       # 다중 레이어 관리, Compositor, 스냅샷, 문서 변환
│   │   ├── HistoryManager.h / .cpp # 50단계 / 512MB 상한 Undo/Redo 커맨드 관리자
│   │   └── ImageIO.h / .cpp        # WIC PNG/JPG/BMP/GIF/TIFF 입출력, 리소스 로드, PNG/DIBV5 클립보드
│   ├── tools/                      # [순수 C++17] MFC/D2D 비의존 도구 모듈 (ITool 인터페이스)
│   │   ├── ITool.h                 # ITool, ToolId, BrushStyle, ShapeKind, OverlayDrawList, ITextRasterizer
│   │   ├── BrushTool.h / .cpp      # 연필, 5종 브러시, 지우개 (타일 기반 델타 캡처)
│   │   ├── FillTool.h / .cpp       # 비재귀 Scanline Flood Fill
│   │   ├── ShapeTool.h / .cpp      # 10종 도형 벡터 미리보기 & 래스터화
│   │   ├── TextTool.h / .cpp       # 인라인 텍스트 편집 상태 & ITextRasterizer 커밋
│   │   ├── SelectTool.h / .cpp     # 사각형/자유형 선택, 플로팅 이동 & 8-핸들 리사이즈
│   │   ├── PickerZoomTool.h / .cpp # 스포이드(단일/전체 레이어) & 이산 단계 돋보기
│   │   └── MagicWandTool.h / .cpp  # 비재귀 BFS 마술봉 (RGB/CIE Lab, Contiguous/Global, Feather)
│   ├── vision/                     # [순수 C++17 STL] 클린룸 영상처리 엔진
│   │   ├── ColorSpace.h / .cpp     # sRGB ↔ CIE Lab (ΔE76) / HSV 변환
│   │   ├── GMM.h / .cpp            # K=5 3D Gaussian Mixture Model + K-Means++ + ε=0.01 정규화
│   │   ├── GCGraph.h / .cpp        # Boykov-Kolmogorov Min-Cut / Max-Flow 그래프 솔버
│   │   ├── GrabCutEngine.h / .cpp  # 다운샘플링, 박스 프로젝션, EM+MinCut, Joint Bilateral 보정
│   │   └── RemoveBgWorker.h / .cpp # std::thread 값-복사 비동기 실행 & Apply/Extract/Mask 적용
│   ├── ui/                         # Direct2D + DirectWrite + MFC UI 계층
│   │   ├── Theme.h / .cpp          # Light/Dark 디자인 토큰 & 대비비 계산 (순수 C++17)
│   │   ├── LayoutMetrics.h / .cpp  # Per-Monitor DPI 레이아웃 계산기 (순수 C++17)
│   │   ├── CanvasView.h / .cpp     # D2D 캔버스, 부분 업로드, Marching Ants, IME CEdit 호스트
│   │   ├── RibbonBar.h / .cpp      # 상단 도구/옵션 스트립, 색상 팔레트, RCDATA 아이콘 틴팅
│   │   ├── LayerPanel.h / .cpp     # 우측 레이어 패널 (썸네일, 불투명도 코얼레싱 Undo, 병합/평탄화)
│   │   ├── StatusBarEx.h / .cpp    # 하단 상태바 (좌표, 선택 크기, 캔버스 크기, 줌 슬라이더)
│   │   ├── TextRasterizerDWrite.h/.cpp # ITextRasterizer DirectWrite 구현체
│   │   └── controls/               # ui-moments 커스텀 컨트롤
│   │       ├── ControlMath.h/.cpp  # 스냅/디텐트/색상 변환 수학 유틸 (순수 C++17)
│   │       ├── NotchSlider.h/.cpp  # 눈금 스냅 슬라이더
│   │       ├── DetentDial.h/.cpp   # 15° 디텐트 다이얼
│   │       ├── HueOrbit.h/.cpp     # 원형 Hue/SV + RGB/HSV/HEX 피커
│   │       ├── InkSwitch.h/.cpp    # 잉크 토글 스위치
│   │       └── SegmentedTabs.h/.cpp# 슬라이딩 세그먼트 탭
│   └── res/                        # 정적 임베딩 리소스
│       ├── MyPaint.ico             # 다중 해상도 앱 아이콘 (16, 32, 48, 256px)
│       └── icons/                  # 28종 64×64 모노크롬 알파 PNG 아이콘
└── tests/                          # [순수 C++17] 외부 라이브러리 없는 독립 콘솔 테스트 스위트
    ├── TestHarness.h               # 경량 TEST_CASE / ASSERT_* 매크로 하네스
    ├── test_core.cpp               # PixelBuffer, Layer, Document, SelectionMask, History, ImageIO
    ├── test_tools.cpp              # Pencil, 5 Brushes, Eraser, Fill, 10 Shapes, Text, Select, Picker/Zoom
    ├── test_magic_wand.cpp         # Magic Wand BFS(2048×2048), CIE Lab ΔE76, Feather, Marching Ants
    ├── test_vision.cpp             # ColorSpace, GMM, GCGraph, GrabCut(4K 성능 포함), RemoveBgWorker
    ├── test_ui_metrics.cpp         # Theme 대비, 100%/150%/200% DPI LayoutMetrics, ControlMath
    └── test_integration.cpp        # Wave 5A 통합 회귀 시나리오 테스트 (E2E 헤드리스 검증)
```

---

## 4. 빌드 및 실행 방법 (Build & Run)

### 4.1 요구 환경

- **OS**: Windows 10 / Windows 11 (x64)
- **IDE / Toolset**: Visual Studio 2022 (`v143` C++ 데스크톱 개발 워크로드 + **C++ MFC(x64/x86)** 컴포넌트)
- **SDK**: Windows 10/11 SDK (`10.0`), C++17 (`stdcpp17`), `UseOfMfc=Static`

### 4.2 Release 빌드 (`MSBuild`)

PowerShell에서 아래와 같이 빌드하면 `x64\Release\MyPaint.exe`가 생성됩니다.

```powershell
$msbuild = "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\amd64\MSBuild.exe"
& $msbuild ".\MyPaint.sln" /t:Build /p:Configuration=Release /p:Platform=x64 /m /v:minimal
```

생성된 바이너리를 실행합니다:

```powershell
.\x64\Release\MyPaint.exe
```

### 4.3 외부 DLL 의존성 검증 (`dumpbin`)

`x64 Native Tools Command Prompt for VS 2022` (또는 `vcvars64.bat` 환경)에서 실행 파일의 종속 DLL을 검사합니다:

```cmd
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
dumpbin /dependents x64\Release\MyPaint.exe
```

- **검증 기준**: `VCRUNTIME*.dll`, `MSVCP*.dll`, `MFC*.dll` 및 서드파티 DLL 없이 오직 Windows 10/11 기본 시스템 DLL(`KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `d2d1.dll`, `dwrite.dll`, `windowscodecs.dll`, `dwmapi.dll`, `UxTheme.dll`, `SHLWAPI.dll`, `SHELL32.dll`, `ole32.dll`, `COMDLG32.dll` 등)만 표시됩니다.

### 4.4 주요 단축키 요약

| 단축키 | 기능 | 비고 |
| :--- | :--- | :--- |
| `Ctrl + N` | 새 문서 | 미저장 변경 시 저장 확인 |
| `Ctrl + O` | 이미지 열기 | Drag & Drop 파일 열기 지원 |
| `Ctrl + S` / `Ctrl + Shift + S` | 저장 / 다른 이름으로 저장 | JPEG 저장 시 품질 다이얼로그 표시 |
| `Ctrl + Z` | 실행 취소 (Undo) | 최대 50단계 / 512MB 상한 |
| `Ctrl + Y` / `Ctrl + Shift + Z` | 다시 실행 (Redo) | — |
| `Ctrl + A` | 전체 선택 | — |
| `Ctrl + Shift + I` | 선택 영역 반전 | — |
| `Ctrl + X` / `Ctrl + C` / `Ctrl + V` | 잘라내기 / 복사 / 붙여넣기 | 알파 포함(`PNG` + `CF_DIBV5`), 붙여넣기 시 새 레이어 생성 |
| `Delete` | 선택 영역 지우기 | 활성 레이어의 선택 영역 픽셀 제거 |
| `W` | Magic Wand 도구 선택 | `Shift+클릭` 추가, `Alt+클릭` 빼기 |
| `X` | 전경색(Color 1) / 배경색(Color 2) 스왑 | — |
| `Space + 드래그` | 캔버스 패닝(이동) | 휠 버튼 드래그도 동일 지원 |
| `Ctrl + 마우스 휠` | 커서 중심 줌 인/아웃 | `12.5%` ~ `800%` |
| `Ctrl + 0` / `Ctrl + 1` | 화면에 맞춤 / 100% 보기 | — |
| `Ctrl + T` / `F8` | Light / Dark 테마 즉시 전환 | DWM 타이틀바 및 아이콘 틴트 동기화 |
| `Ctrl + G` / `Ctrl + R` | 픽셀 격자선 / 눈금자 토글 | — |
| `Enter` / `Esc` | 활성 도구 확정(Commit) / 취소(Cancel) | 다이얼로그가 실수로 닫히지 않도록 `OnOK`/`OnCancel` 가드 적용 |

---

## 5. 순수 C++17 단위·통합 테스트 실행 방법 (Standalone Console Test Suites)

`MyPaint/core/`, `tools/`, `vision/`, `ui/Theme.cpp`, `ui/LayoutMetrics.cpp`, `ui/controls/ControlMath.cpp`는 `pch.h` 및 MFC GUI 의존성 없이 분리되어 있어, `cl.exe`만으로 6개의 독립 콘솔 테스트 실행 파일(`x64\Tests\*.exe`)을 즉시 빌드하고 실행할 수 있습니다.

> 참고: 통합 회귀 테스트(`tests/test_integration.cpp` → `x64\Tests\tests_integration.exe`)는 Wave 5A 통합 검증 단계에서 함께 구성됩니다.

### 5.1 테스트 빌드 및 일괄 실행 (`vcvars64.bat`)

```cmd
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist x64\Tests mkdir x64\Tests
if not exist obj\tests mkdir obj\tests

:: 1. Core Engine Tests (PixelBuffer, Layer, Document, SelectionMask, HistoryManager, ImageIO)
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /MT /I MyPaint /Fo:obj\tests\ /Fe:x64\Tests\tests_core.exe ^
  tests\test_core.cpp MyPaint\core\PixelBuffer.cpp MyPaint\core\SelectionMask.cpp MyPaint\core\Layer.cpp ^
  MyPaint\core\Document.cpp MyPaint\core\HistoryManager.cpp MyPaint\core\ImageIO.cpp ^
  ole32.lib user32.lib gdi32.lib windowscodecs.lib

:: 2. Paint Tools Tests (Pencil, 5 Brushes, Eraser, Fill, 10 Shapes, Text, Select, PickerZoom)
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /MT /I MyPaint /Fo:obj\tests\ /Fe:x64\Tests\tests_tools.exe ^
  tests\test_tools.cpp MyPaint\core\PixelBuffer.cpp MyPaint\core\SelectionMask.cpp MyPaint\core\Layer.cpp ^
  MyPaint\core\Document.cpp MyPaint\core\HistoryManager.cpp ^
  MyPaint\tools\BrushTool.cpp MyPaint\tools\ShapeTool.cpp MyPaint\tools\FillTool.cpp ^
  MyPaint\tools\TextTool.cpp MyPaint\tools\SelectTool.cpp MyPaint\tools\PickerZoomTool.cpp

:: 3. UI Theme, High-DPI LayoutMetrics & ControlMath Tests
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /MT /I MyPaint /Fo:obj\tests\ /Fe:x64\Tests\tests_ui_metrics.exe ^
  tests\test_ui_metrics.cpp MyPaint\ui\Theme.cpp MyPaint\ui\LayoutMetrics.cpp MyPaint\ui\controls\ControlMath.cpp

:: 4. Magic Wand Tests (2048x2048 BFS, RGB/CIE Lab ΔE76, Global/Contiguous, Feather, Marching Ants)
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /MT /I MyPaint /Fo:obj\tests\ /Fe:x64\Tests\tests_magic_wand.exe ^
  tests\test_magic_wand.cpp MyPaint\core\PixelBuffer.cpp MyPaint\core\SelectionMask.cpp MyPaint\core\Layer.cpp ^
  MyPaint\core\Document.cpp MyPaint\core\HistoryManager.cpp MyPaint\vision\ColorSpace.cpp MyPaint\tools\MagicWandTool.cpp

:: 5. Vision / GrabCut Tests (ColorSpace, GMM K=5, GCGraph Max-Flow, GrabCutEngine 4K, RemoveBgWorker)
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /MT /O2 /I MyPaint /Fo:obj\tests\ /Fe:x64\Tests\tests_vision.exe ^
  tests\test_vision.cpp MyPaint\core\PixelBuffer.cpp MyPaint\core\SelectionMask.cpp MyPaint\core\Layer.cpp ^
  MyPaint\core\Document.cpp MyPaint\core\HistoryManager.cpp MyPaint\vision\ColorSpace.cpp ^
  MyPaint\vision\GMM.cpp MyPaint\vision\GCGraph.cpp MyPaint\vision\GrabCutEngine.cpp MyPaint\vision\RemoveBgWorker.cpp

:: 6. End-to-End Integration Regression Tests (Wave 5A)
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /MT /O2 /I MyPaint /Fo:obj\tests\ /Fe:x64\Tests\tests_integration.exe ^
  tests\test_integration.cpp MyPaint\core\*.cpp MyPaint\tools\*.cpp MyPaint\vision\*.cpp ^
  MyPaint\ui\Theme.cpp MyPaint\ui\LayoutMetrics.cpp MyPaint\ui\controls\ControlMath.cpp ^
  ole32.lib user32.lib gdi32.lib windowscodecs.lib

:: Run all test runners
x64\Tests\tests_core.exe && x64\Tests\tests_tools.exe && x64\Tests\tests_ui_metrics.exe && x64\Tests\tests_magic_wand.exe && x64\Tests\tests_vision.exe && x64\Tests\tests_integration.exe
```

### 5.2 테스트 스위트별 검증 범위

| 실행 파일 | 주요 검증 항목 |
| :--- | :--- |
| `tests_core.exe` | Straight $\leftrightarrow$ Premul 라운드트립, Porter-Duff 블렌드, 기하 변형, 다중 레이어 합성/병합/평탄화, `SelectionMask` 페더링·외곽선, `HistoryManager` 50단계·512MB 상한, WIC PNG/JPG(흰색 평탄화)/BMP/GIF/TIFF I/O |
| `tests_tools.exe` | 연필/5종 브러시/지우개, 비재귀 Scanline Fill, 10종 도형, `TextTool` + `ITextRasterizer` 스텁, Rect/Lasso 선택·플로팅 이동/크기조절/삭제, 스포이드·돋보기, Undo/Redo 델타 정확성 |
| `tests_ui_metrics.exe` | Light/Dark 팔레트 명암비 및 토큰 무결성, 96/144/192 DPI(100%/150%/200%) `LayoutMetrics` 비중첩 경계, `ControlMath`(`NotchSlider` 스냅, `DetentDial` 15° 디텐트, `HueOrbit` HSV/RGB/HEX 변환) |
| `tests_magic_wand.exe` | RGB 유클리드 vs CIE Lab $\Delta E_{76}$, 2048×2048 나선형 패턴 비재귀 BFS 스택 안전성, Global/Sample All Layers, Tolerance 0/32/255, Feather 0~10px, Add/Subtract/Invert, Marching Ants 세그먼트 유효성 |
| `tests_vision.exe` | `ColorSpace` 변환, `GMM` $K=5$ K-Means++ 및 단색 $\epsilon=0.01$ 비특이성, `GCGraph` 해석적 Min-Cut/Max-Flow 검증, `GrabCutEngine` 전경/배경 분리(IoU) 및 `beta=0` 안정성, >640px `MaskRefinement` 박스 프로젝션, 4K(3840×2160) 처리 성능, `RemoveBgWorker` 비동기 취소·적용/추출/선택 변환 |
| `tests_integration.exe` | 문서 생성 $\to$ 다중 레이어 드로잉·도형 $\to$ Magic Wand + 삭제 $\to$ GrabCut 배경 제거 + 새 레이어 추출 $\to$ 다단계 Undo/Redo(4K 512MB 축출 포함) $\to$ WIC PNG/JPG 저장·재로드 $\to$ High-DPI 레이아웃 검증 |
