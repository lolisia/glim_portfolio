# MyPaint — 요구사항 분석 및 구현 계획서

> **작성일**: 2026-12-05  
> **프로젝트**: 나만의 그림판 만들기 (`MyPaint.exe`)  
> **참고 자료**:
> - 과제 안내서: [ClickUp — SW직군 코딩 과제 안내서](https://doc.clickup.com/25596452/p/h/rd4h4-443778/6417bf3c6de0ae6)
> - Windows 그림판 스펙: [Microsoft Windows 그림판](https://www.microsoft.com/ko-kr/windows/paint)
> - UI/UX 가이드: [funboy322/avoid-ai-design](https://github.com/funboy322/avoid-ai-design)
> - UI 컴포넌트/모션 참고: [guanmo-ai/ui-moments](https://github.com/guanmo-ai/ui-moments)
> - 영상처리 알고리즘 참고: [opencv/opencv (`grabcut.cpp`, `gcgraph.hpp`)](https://github.com/opencv/opencv)

---

## 0. 사용자 결정사항 (User Decisions Required)

구현 착수 전 아래 6가지 항목에 대해 방향을 확정해 주세요. 각 항목의 **(권장)** 옵션을 기본안으로 설계했습니다.

| 번호 | 결정 항목 | 선택지 | 권장안 및 사유 | 상태 |
| :---: | :--- | :--- | :--- | :---: |
| **D-1** | **C++ 언어 표준** | A. C++17 (`stdcpp17`) 상향<br>B. 기존 C++14 (`stdcpp14`) 유지 | **A (권장)**: 과제 안내서에서 C++14 이상 허용. `std::optional`, `std::clamp`, 구조적 바인딩 등으로 알고리즘/UI 코드 안정성 향상 | `[x] 확정 (선택: A)` |
| **D-2** | **렌더링 백엔드** *(Windows SDK 내장)* | A. **Direct2D + DirectWrite + WIC** + CPU BGRA32 버퍼<br>B. **GDI+ + WIC** + CPU BGRA32 버퍼 | **A (권장)** *(또는 안정성 최우선 시 B)*: 둘 다 외부 라이브러리 없이 Windows 10/11 기본 내장. Direct2D는 고해상도 60fps 줌/팬 및 `ui-moments` 마이크로 인터랙션 구현에 유리하며, GDI+는 MFC 통합 코드가 더 간결함 | `[x] 확정 (선택: A)` |
| **D-3** | **UI 테마 및 컬러 방향** *(`avoid-ai-design` 준수)* | A. **Light/Dark 전환 지원** — Studio Neutral + Drafting Cobalt(`#2563EB`)<br>B. **Light 전용** — Windows 11 네이티브 밝은 뉴트럴 + Cobalt<br>C. **Dark 전용** — 스튜디오 다크 그라파이트 + Vermilion(`#D94826`) | **A (권장)**: 캔버스 가독성을 최우선으로 하는 절제된 뉴트럴 톤에 라이트/다크 전환 제공. AI 디자인 클리셰(보라 그라데이션, 네온 글로우 등) 완전 배제 | `[x] 확정 (선택: A)` |
| **D-4** | **Remove Background (GrabCut) UX 범위** | A. **원클릭 자동 제거 + 전경/배경 브러시 정밀 보정 + 새 레이어 추출**<br>B. **원클릭 자동 제거 + 사각형 ROI 지정만 제공** | **A (권장)**: GrabCut의 강점인 대화형(Interactive) 전경/배경 스트로크 보정까지 제공하면 "나만의 아이디어" 완성도와 시연 임팩트가 크게 높아짐 | `[x] 확정 (선택: A)` |
| **D-5** | **아이콘 리소스 배포 방식** | A. `generate_image` 제작 PNG를 `.rc`에 **정적 임베딩** (단일 `MyPaint.exe`)<br>B. 실행 파일 옆 `assets/` 폴더에 파일로 배치 | **A (권장)**: "별도 설치 없이 실행 파일만으로 실행" 조건에 가장 깔끔하며 파일 누락 위험이 없음 | `[x] 확정 (선택: A)` |
| **D-6** | **구현 진행 전략** | A. **Phase 1 → 5 순차 구현** (기본 그림판/레이어 → UI/아이콘 → Magic Wand → GrabCut → 마감)<br>B. **핵심 차별화 기능(Magic Wand + GrabCut) 우선 프로토타이핑** 후 기본 기능 확장 | **A (권장)**: 캔버스/레이어/선택 마스크/Undo 엔진이 먼저 탄탄해야 Magic Wand와 GrabCut이 자연스럽게 결합됨 | `[x] 확정 (선택: A)` |

> **참고**: 결정 후 위 표의 상태를 `[x] 확정 (선택: ...)`으로 업데이트하고 구현 단계로 진행합니다.

---

## 1. 과제 핵심 요구사항 및 제약사항 분석

ClickUp 과제 안내서 및 시작 패키지(`MyPaint.sln`, `README.md`)에서 도출한 필수 조건입니다.

### 1.1 절대 준수 제약사항 (Hard Constraints)

| 항목 | 요구사항 | 비고 |
| :--- | :--- | :--- |
| **프로그램 형태** | MFC 대화 상자 기반 애플리케이션 (`CDialog` 파생 `CMyPaintDlg`) | 기존 `MyPaint.sln` / `MyPaint.vcxproj` 유지 |
| **빌드 출력** | `x64\Release\MyPaint.exe` | 솔루션명, 프로젝트명, 출력 경로 **변경 금지** |
| **개발 환경** | Windows 10/11, Visual Studio 2022 (`v143`), C++14 이상, MFC | `/utf-8`, `PerMonitorHighDPIAware` 설정 유지 |
| **라이브러리 제한** | **C++ 표준 라이브러리(STL), MFC, Windows SDK만 허용** | **OpenCV 등 외부 라이브러리 링크/번들 일체 금지** |
| **배포/실행 조건** | 별도 설치 없이 `MyPaint.exe`(+ 함께 둔 파일)만으로 깨끗한 PC에서 실행 | MFC 정적 링크(`UseOfMfc=Static`), CRT 정적 링크(`/MT`) 유지 |
| **나만의 아이디어** | Windows 그림판에 없는 독창적 기능 1개 이상 구현 및 `README.md`에 설명 | **Magic Wand Tool** + **자체 구현 GrabCut Remove Background** |
| **제출물** | 공개 GitHub 저장소 (`README.md` + `ai_sessions/` 원본 대화 기록 포함) | `hr@iglim.net` 제출, AI 대화 기록 **편집 금지** |

### 1.2 핵심 기술적 시사점

> [!IMPORTANT]
> **외부 라이브러리 금지 조항과 OpenCV 참고의 조화**  
> 과제 규정상 OpenCV 바이너리/헤더를 직접 프로젝트에 포함할 수 없습니다. 따라서 `opencv/opencv`의 `modules/imgproc/src/grabcut.cpp` 및 `gcgraph.hpp` 알고리즘 구조(GMM + Boykov-Kolmogorov Min-Cut/Max-Flow)와 `floodFill` 원리를 **설계 레퍼런스로만 활용**하고, 모든 영상처리 엔진을 **순수 C++17 STL 기반 자체 코드로 구현**합니다.

---

## 2. 기술 스택 및 아키텍처 설계

### 2.1 기술 스택 (Zero External Dependencies)

| 계층 | 채택 기술 | 역할 |
| :--- | :--- | :--- |
| **언어 / 컴파일러** | C++17 (MSVC v143, x64, `/W4`, `/utf-8`) | 코어 로직, 영상처리 알고리즘, 멀티스레딩(`std::thread`) |
| **앱 프레임워크** | MFC (`Static Link`, `CDialog` 기반) | 윈도우 생명주기, 메시지 루프, 메뉴/단축키, 파일 다이얼로그 |
| **렌더링 (UI & 캔버스)** | Windows SDK **Direct2D + DirectWrite** *(또는 GDI+)* | 고해상도 DPI 대응, 60fps 줌/팬, 안티앨리어싱 도형/텍스트, 커스텀 UI 컨트롤 |
| **이미지 파일 I/O** | Windows SDK **WIC (`windowscodecs.lib`)** | PNG(32-bit 알파 포함), JPEG, BMP, GIF, TIFF 디코딩/인코딩 및 리소스 PNG 로드 |
| **클립보드 / 셸** | Win32 Clipboard API (`CF_DIBV5`, `PNG` 포맷) | 투명도 유지 복사/붙여넣기 및 외부 앱 이미지 붙여넣기 |
| **픽셀 데이터 모델** | 자체 `PixelBuffer` (`std::vector<uint8_t>`, Premultiplied/Straight BGRA32) | 레이어 합성, 브러시/채우기, Magic Wand BFS, GrabCut 연산의 단일 진실 공급원(SSOT) |
| **아이콘 리소스** | `generate_image` 제작 PNG → `MyPaint.rc` (`RCDATA`) | 일관된 스타일의 고해상도 아이콘을 실행 파일에 내장 |

### 2.2 모듈 아키텍처 (Layered MVC / Command 패턴)

```text
MyPaint/
├── app/                    # MFC 진입점 (MyPaint.h/.cpp, MyPaintDlg.h/.cpp)
├── core/                   # 문서 모델 & 픽셀 엔진
│   ├── PixelBuffer.h/.cpp  # 32-bit BGRA 비트맵 버퍼, 블렌딩, 크롭, 리사이즈, 회전/반전
│   ├── Layer.h/.cpp        # 개별 레이어 (이름, 가시성, 불투명도, PixelBuffer)
│   ├── Document.h/.cpp     # 다중 레이어 관리, 캔버스 합성(Compositor), 선택 마스크(SelectionMask)
│   ├── SelectionMask.h/.cpp# 8-bit 알파 선택 마스크, 바운딩 박스, 반전/확장/페더링, 외곽선 추출
│   ├── HistoryManager.h/.cpp # Undo/Redo 스택 (레이어 스냅샷/영역 타일 기반 메모리 최적화)
│   └── ImageIO.h/.cpp      # WIC 기반 PNG/JPG/BMP/GIF/TIFF 로드·저장 & 리소스 PNG 디코더
├── tools/                  # 그리기/선택 도구 (ITool 인터페이스 기반)
│   ├── ITool.h             # OnMouseDown / Move / Up / KeyDown / RenderOverlay
│   ├── BrushTool.h/.cpp    # 연필, 브러시(캘리그라피/에어브러시/마커/수채화), 지우개
│   ├── ShapeTool.h/.cpp    # 직선, 베지어 곡선, 사각형, 둥근 사각형, 타원, 다각형, 화살표, 별
│   ├── FillTool.h/.cpp     # 페인트 통 (Scanline Flood Fill + Tolerance)
│   ├── TextTool.h/.cpp     # 인라인 텍스트 입력 (글꼴, 크기, 스타일)
│   ├── SelectTool.h/.cpp   # 사각형 선택, 자유형(Lasso) 선택, 이동/변형 핸들
│   ├── PickerZoomTool.h/.cpp # 스포이드(Color Picker), 돋보기(Magnifier)
│   └── MagicWandTool.h/.cpp  # [확장] 마술봉 선택 도구 (BFS / CIE Lab ΔE / Add·Subtract)
├── vision/                 # [확장] 순수 C++ 자체 영상처리 엔진 (Zero External Libs)
│   ├── ColorSpace.h/.cpp   # RGB ↔ HSV ↔ CIE Lab 변환, 지각 색상 거리(ΔE)
│   ├── GMM.h/.cpp          # 5-Component 3D Gaussian Mixture Model + K-Means++ 초기화
│   ├── GCGraph.h/.cpp      # Boykov-Kolmogorov Min-Cut / Max-Flow 그래프 솔버
│   ├── GrabCutEngine.h/.cpp# GrabCut 반복 EM+MinCut 파이프라인 + 다운샘플링/경계 페더링
│   └── RemoveBgWorker.h/.cpp # 백그라운드 스레드 실행, 취소(Cancel), 진행률 콜백
├── ui/                     # 커스텀 UI 프레임워크 (avoid-ai-design & ui-moments 반영)
│   ├── Theme.h/.cpp        # 디자인 토큰 (Light/Dark 팔레트, 타이포, 간격, 모션 커브)
│   ├── CanvasView.h/.cpp   # 줌/팬, 체커보드, Marching Ants, 브러시 커서, 오버레이 렌더링
│   ├── RibbonBar.h/.cpp    # 상단 도구바 (도구, 브러시, 도형, 색상, Magic Wand/배경제거 옵션)
│   ├── LayerPanel.h/.cpp   # 우측 레이어 패널 (추가/삭제/순서/불투명도/병합/가시성)
│   ├── StatusBarEx.h/.cpp  # 하단 상태바 (좌표, 선택 크기, 캔버스 크기, 줌 슬라이더)
│   └── controls/           # ui-moments 기반 커스텀 컨트롤
│       ├── NotchSlider.h/.cpp  # 눈금 스냅 슬라이더 (브러시 크기, 불투명도, Tolerance)
│       ├── DetentDial.h/.cpp   # 디텐트 원형 다이얼 (각도/미세 조절)
│       ├── HueOrbit.h/.cpp     # 원형 Hue/SV 색상 피커 + RGB/HSV/HEX 입력
│       ├── InkSwitch.h/.cpp    # 부드러운 잉크 토글 스위치
│       └── SegmentedTabs.h/.cpp# Leaf Tabs 스타일 슬라이딩 인디케이터 탭
└── res/                    # generate_image 제작 아이콘 PNG 및 앱 아이콘 (.ico)
```

---

## 3. 기능 요구사항 명세 (Functional Requirements)

### 3.1 Windows 11 그림판 기본 스펙 (`microsoft.com/ko-kr/windows/paint` 기반)

| 영역 | 기능 | 세부 구현 내용 |
| :--- | :--- | :--- |
| **파일** | 새로 만들기 / 열기 / 저장 / 다른 이름으로 저장 | WIC 기반 PNG(투명 유지), JPEG(품질 설정), BMP, GIF, TIFF 지원. Drag & Drop 파일 열기, 미저장 변경사항 경고 |
| **편집** | 실행 취소(Undo) / 다시 실행(Redo) | 최소 30~50단계 지원 (`Ctrl+Z`, `Ctrl+Y` / `Ctrl+Shift+Z`). 선택 영역·레이어 작업 포함 |
| **편집** | 복사 / 잘라내기 / 붙여넣기 | 선택 영역(또는 전체 레이어)을 알파 포함 클립보드(`PNG` + `CF_DIBV5`)로 복사·붙여넣기 |
| **그리기 도구** | 연필 / 채우기 / 텍스트 / 지우개 / 색 선택 / 돋보기 | - 연필: 1~8px 안티앨리어싱 off/on<br>- 채우기: Scanline Flood Fill + Tolerance<br>- 지우개: 알파 채널을 0(투명)으로 지우는 레이어 지우개<br>- 텍스트: 캔버스 위 직접 편집 박스, 폰트/크기/B/I/U<br>- 스포이드: 합성 픽셀 또는 현재 레이어 색상 추출<br>- 돋보기: 좌클릭 확대 / 우클릭 축소 |
| **브러시** | 다양한 브러시 스타일 + 크기/불투명도 | 기본 둥근 브러시, 캘리그라피(각도 지원), 에어브러시(확률적 스프레이), 마커(반투명 누적), 유화/크레용 텍스처 스탬프 |
| **도형** | 벡터 미리보기 → 확정 시 래스터화 | 직선, 3점/4점 베지어 곡선, 타원, 사각형, 둥근 사각형, 다각형, 직각/정삼각형, 화살표, 별. 윤곽선/채우기 색상 및 굵기 설정 |
| **선택 및 조작** | 사각형 / 자유형(Lasso) 선택 & 이미지 변형 | 선택 영역 이동, 크기 조절, 자르기(Crop), 90° 좌/우 회전, 180° 회전, 좌우/상하 대칭 이동, 캔버스/이미지 크기 조정(비율 유지 옵션) |
| **색상** | 전경색/배경색 + 팔레트 + 커스텀 색상 | Color 1 / Color 2 스왑(`X` 단축키), 기본 20색 팔레트, 최근 사용 색상, `Hue Orbit` + RGB/HSV/HEX 코드 입력 |
| **레이어** | Windows 11 Paint 계층 기능 | 레이어 추가/삭제/복제, 순서 변경(위/아래 버튼 및 드래그), 가시성 토글, 레이어 불투명도(0~100%), 아래로 병합, 전체 평탄화, 투명 체커보드 표시 |
| **뷰** | 줌/팬 및 보조 도구 | 12.5%~800% 줌(`Ctrl+휠`, 스페이스바+드래그 팬), 눈금자(Ruler), 픽셀 격자선(Gridlines, 400% 이상에서 픽셀 경계 표시) |

---

### 3.2 추가 핵심 기능 ①: Magic Wand Tool (마술봉 선택 도구)

색상 유사도를 기반으로 클릭 한 번에 객체나 배경 영역을 지능적으로 선택하는 도구입니다.

- **핵심 알고리즘 (순수 C++ 구현)**:
  - **색상 거리 측정**: 기본 **RGB 유클리드 거리** + 선택 가능한 **CIE Lab ($\Delta E_{76}$)** 지각 색상 거리 모드 (인간 시각에 더 자연스러운 선택 경계).
  - **인접 모드 (`Contiguous = ON`)**: 클릭 좌표를 시드로 하는 **비재귀 4방향/8방향 BFS Flood Fill** (`std::vector<uint32_t>` 링버퍼/큐 사용으로 스택 오버플로우 원천 차단).
  - **전역 모드 (`Contiguous = OFF`)**: 이미지 전체에서 시드 색상과 거리 $\le \text{Tolerance}$ 인 모든 픽셀을 일괄 선택.
  - **샘플링 기준**: `현재 레이어` 또는 `모든 레이어(Sample All Layers)` 선택 가능.
- **사용자 옵션 & 인터랙션**:
  - **허용치 (`Tolerance`)**: `0 ~ 255` (`NotchSlider`로 0, 16, 32, 64, 128 등 주요 눈금 스냅 제공).
  - **경계 부드럽게 (`Feather`)**: `0 ~ 10px` 박스 블러/가우시안 기반 알파 마스크 페더링.
  - **선택 조합**: 기본(새 선택), `Shift + 클릭`(영역 추가), `Alt + 클릭`(영역 빼기), `Ctrl+Shift+I`(선택 반전).
  - **시각적 피드백**: 선택 영역 외곽선 추출 후 **Marching Ants(움직이는 흑백 점선)** 애니메이션 렌더링 + 선택 영역에 바로 `Delete`(배경 투명화), `Ctrl+C/V`(새 레이어 복사), 채우기, 브러시 마스킹 적용 가능.

---

### 3.3 추가 핵심 기능 ②: Remove Background (OpenCV `cv::grabCut()` 알고리즘 순수 C++ 자체 구현)

OpenCV의 `modules/imgproc/src/grabcut.cpp` 및 `gcgraph.hpp`에 구현된 **GrabCut (Rother et al., SIGGRAPH 2004)** 알고리즘을 분석·참고하여, 외부 라이브러리 없이 순수 C++17로 자체 구현합니다.

#### 알고리즘 파이프라인

1. **초기화 모드**:
   - **원클릭 자동 모드 (`GC_INIT_WITH_RECT` 자동화)**: 이미지 외곽 여백(기본 6% 마진)을 `GC_BGD` / `GC_PR_BGD`로, 내부 중앙 영역을 `GC_PR_FGD`로 자동 설정하여 버튼 클릭 한 번으로 즉시 실행.
   - **사용자 ROI 모드**: 사용자가 피사체 주변에 사각형을 드래그한 뒤 실행.
   - **대화형 정밀 보정 모드 (`GC_INIT_WITH_MASK`)**: 1차 결과 위에 **전경 브러시(초록, `GC_FGD`)**와 **배경 브러시(빨강, `GC_BGD`)**로 몇 번 덧칠 후 "다시 계산"을 누르면 기존 GMM/마스크를 기반으로 즉시 정교하게 재분할.
2. **색상 모델링 (`GMM`)**:
   - 전경(Foreground)과 배경(Background) 각각 **K = 5개의 3D 가우시안 혼합 모델(GMM)** 학습.
   - 초기화: 자체 구현 **K-Means++ (또는 Orchard-Bouman 분할)**로 초기 클러스터링 후 각 컴포넌트의 평균($\mu_k$), $3 \times 3$ 공분산 행렬($\Sigma_k$), 역행렬($\Sigma_k^{-1}$), 행렬식($|\Sigma_k|$), 가중치($\pi_k$) 계산 (특이 행렬 방지를 위해 대각선에 작은 $\epsilon = 0.01$ 정규화 추가).
3. **에너지 함수 및 그래프 구성 (`GCGraph`)**:
   - **데이터 항 (t-links)**: 각 픽셀의 전경/배경 GMM 음의 로그 우도 $-\ln P(z_n | \text{GMM})$. 확정 마스크(`GC_FGD`/`GC_BGD`)는 큰 상수 $\lambda = 9\gamma$ 부여.
   - **평활화 항 (n-links)**: 8방향 이웃 픽셀 $(m, n)$ 간 색상 차이에 반비례하는 가중치:
     $$V(m, n) = \frac{\gamma}{\text{dist}(m, n)} \exp\left(-\beta \|z_m - z_n\|^2\right), \quad \beta = \frac{1}{2 \cdot \mathbb{E}[\|z_m - z_n\|^2]}, \quad \gamma = 50$$
   - **Min-Cut / Max-Flow 솔버**: Boykov-Kolmogorov 알고리즘(`gcgraph.hpp` 구조 참고)을 순수 C++로 구현하여 전역 최적 이진 분할 도출.
4. **반복 수렴 및 후처리**:
   - EM(픽셀별 최적 GMM 컴포넌트 재할당 → GMM 파라미터 재학습) + Min-Cut을 **3~5회 반복**.
   - **성능 최적화 (반응성 보장)**:
     - 장변이 `640px`를 초과하는 고해상도 이미지는 작업용 해상도로 다운샘플링하여 GrabCut 실행(목표 응답 시간: **1~2초 이내**).
     - 결과를 원본 해상도로 바이리니어 업샘플링한 뒤, 원본 이미지의 색상 경계에 맞춰 알파 값을 보정하는 **Edge Feathering / 간단한 Joint Bilateral(또는 Guided) 필터**로 계단 현상(Jaggies) 제거.
     - `std::thread` 워커 스레드에서 비동기 실행하여 UI 프리징 방지, 진행률 표시 및 취소(Cancel) 지원.
5. **결과 적용 옵션**:
   - 현재 레이어에 알파 채널 바로 적용 (Undo 완벽 지원)
   - **피사체만 새 레이어로 추출** (원본 레이어 보존)
   - 선택 마스크(`SelectionMask`)로 변환하여 추가 편집

---

## 4. UI/UX 디자인 설계 (`avoid-ai-design` & `ui-moments` 반영)

### 4.1 `avoid-ai-design` 원칙 적용 전략

`avoid-ai-design`의 핵심 철학인 *"기본값(클리셰)을 의도된 결정으로 대체한다"*를 데스크톱 MFC 앱에 맞게 적용합니다.

- **배제할 AI 디자인 클리셰**:
  - 보라-파랑 그라데이션, 의미 없는 글로우/네온 효과, 과도한 `rounded-2xl` 카드 남발 및 무거운 드롭 섀도우
  - 모든 버튼에 일률적인 둥근 사각형 아이콘 박스, 장식용 숫자 배지(`01/02/03`), 비대한 여백으로 작업 영역(캔버스)을 침범하는 레이아웃
  - Hover / Active / Selected / Disabled 상태가 모호한 평면 컨트롤
- **확정된 디자인 방향 — *"Studio Drafting Table (스튜디오 제도판)"***:
  - **핵심 가치**: 사용자가 그리는 **캔버스가 유일한 주인공**. 크롬(도구바·패널)은 낮은 채도의 정밀한 도구처럼 뒤로 물러나고, 활성 도구와 선택 영역만 명확하게 드러남.
  - **컬러 시스템 (명확한 역할 분리)**:
    - *Light 모드*: 캔버스 주변 워크스페이스 `#E8E9EC`, 패널 서피스 `#F6F7F9`, 상승(Elevated) 컨트롤 `#FFFFFF`, 1px 헤어라인 보더 `#D8DCE2`, 주 텍스트 `#1A1D21`, 보조 텍스트 `#5B6370`
    - *Dark 모드*: 워크스페이스 `#141619`, 패널 서피스 `#1E2126`, 상승 컨트롤 `#272B32`, 1px 보더 `#323740`, 주 텍스트 `#ECEFF4`, 보조 텍스트 `#949CA8`
    - *기능적 액센트 (단일 포인트)*: Drafting Cobalt `#2563EB` (선택 도구, 활성 슬라이더, 포커스 링), 상태 색상: 전경 마커 `#16A34A`, 배경 마커 `#DC2626`
  - **타이포그래피 & 그리드**:
    - Windows 11 네이티브 폰트(`Segoe UI Variable` / 한글 `맑은 고딕`), 수치 표시(좌표, px, %)에는 고정폭 숫자(`Consolas` 또는 Tabular Figures) 적용으로 값 변화 시 떨림 방지.
    - 4px 기본 단위, 1px 헤어라인 구분선, 도구바 높이 컴팩트 유지로 캔버스 면적 극대화.

### 4.2 `ui-moments` 마이크로 인터랙션 & 커스텀 컨트롤 적용

웹 데모 갤러리(`guanmo-ai/ui-moments`)의 촉각적(Tactile) 인터랙션 아이디어를 네이티브 Win32/Direct2D 커스텀 컨트롤로 재해석하여 구현합니다(약 120~180ms, Ease-Out 보간, 시스템 애니메이션 설정 존중).

| 참고 컴포넌트 (`ui-moments`) | MyPaint 적용 위치 | 구현 방식 |
| :--- | :--- | :--- |
| **Notch Slider** | 브러시 크기, 불투명도, Magic Wand `Tolerance` | 주요 프리셋 값(예: 1, 4, 8, 16, 32, 64px)에 미세 눈금(Notch) 표시 및 드래그 시 자석처럼 가볍게 걸리는 스냅 감각 + 실시간 수치 툴팁 |
| **Detent Dial** | 캘리그라피 브러시 각도, 회전/미세 조절 | 원형 다이얼을 드래그/휠로 돌릴 때 15° 단위 눈금(Detent) 피드백 제공 |
| **Hue Orbit** | 색상 선택 팝업/패널 | 외부 링(Hue) + 내부 영역(Saturation/Value) + 하단 RGB/HSV/HEX 즉시 편집 및 스포이드 연동 |
| **Ink Switch** | `Contiguous`, `Anti-alias`, `Gridlines`, 레이어 가시성 | 상태 전환 시 잉크가 채워지듯 부드럽게 슬라이드되는 토글 스위치 |
| **Leaf Tabs / Segmented Control** | 상단 도구 옵션 / 선택 모드(새 선택·추가·빼기) / GrabCut 모드 전환 | 선택된 탭 아래 인디케이터가 물리적으로 부드럽게 이동하는 세그먼트 컨트롤 |
| **Action Feedback (Ring / Scan)** | GrabCut 배경 제거 실행 중 | 캔버스 위 비침투적 진행률 링 + 완료 시 부드러운 경계 하이라이트 페이드 |

---

## 5. 아이콘 및 이미지 리소스 제작 계획

- **제작 도구**: `generate_image` (image-generator) 스킬 활용
- **스타일 가이드**:
  - 일관된 2px 스트로크 기반 미니멀 라인+서브틀 듀오톤 아이콘 (256×256 마스터 생성 후 24px/32px/48px 멀티 DPI 대응 리샘플링, 투명 배경 PNG).
  - 앱 아이콘(`MyPaint.ico`): 제도판/붓/마술봉 모티프를 결합한 깔끔한 스튜디오 심볼 (16/32/48/256px 포함).
- **제작 대상 아이콘 목록 (약 24종)**:
  - **그리기 도구**: 연필, 브러시, 지우개, 채우기(페인트 통), 스포이드, 돋보기, 텍스트
  - **선택 & 확장 도구**: 사각형 선택, 자유형 선택(Lasso), **마술봉(Magic Wand)**, **배경 제거(Remove Background)**, 전경 마커, 배경 마커
  - **도형**: 직선, 곡선, 사각형, 타원, 다각형
  - **편집/레이어/파일**: 새로 만들기, 열기, 저장, 실행 취소, 다시 실행, 레이어 추가/삭제/병합/눈 아이콘, 테마 전환(라이트/다크)
- **임베딩 방식**: `MyPaint/res/icons/`에 PNG 저장 후 `MyPaint.rc`에 `RCDATA`로 등록 → 실행 시 WIC으로 메모리에서 직접 로드 (외부 파일 의존성 0).

---

## 6. 단계별 구현 마일스톤 (Implementation Roadmap)

| Phase | 목표 | 주요 산출물 및 검증 기준 |
| :---: | :--- | :--- |
| **Phase 1** | **프로젝트 기반 & 캔버스/레이어 코어** | - C++17 설정(결정 시), 렌더링 백엔드 초기화, `PixelBuffer` / `Layer` / `Document` / `HistoryManager` / `ImageIO(WIC)` 구현<br>- 체커보드 배경, 줌/팬, 다중 레이어 합성, PNG/JPG/BMP 열기·저장, Undo/Redo 동작 검증 |
| **Phase 2** | **Windows 그림판 기본 도구 & 커스텀 UI** | - `generate_image`로 아이콘 리소스 제작 및 `.rc` 임베딩<br>- `Theme`, `RibbonBar`, `LayerPanel`, `StatusBarEx` 및 `ui-moments` 컨트롤(`NotchSlider`, `HueOrbit`, `InkSwitch`, `SegmentedTabs`) 구현<br>- 연필, 브러시 5종, 지우개, 채우기, 도형, 텍스트, 스포이드, 돋보기, 사각형/자유형 선택, 회전/반전/크기조정/자르기, 클립보드 구현 |
| **Phase 3** | **Magic Wand Tool 구현** | - `ColorSpace`(RGB/CIE Lab) + `SelectionMask` + 비재귀 BFS `MagicWandTool` 구현<br>- Tolerance(`NotchSlider`), Contiguous(`InkSwitch`), Feather, Shift/Alt 조합, Marching Ants 오버레이 검증 |
| **Phase 4** | **Remove Background (GrabCut) 구현** | - 순수 C++ `GMM`, `GCGraph`(Boykov-Kolmogorov), `GrabCutEngine`, `RemoveBgWorker` 구현<br>- 원클릭 자동 배경 제거 + 전경/배경 마커 브러시 정밀 보정 + 새 레이어 추출 + 경계 페더링 검증 |
| **Phase 5** | **안정화, 성능 검증 및 제출 준비** | - `x64\Release\MyPaint.exe` 빌드 검증 (경고 0, 외부 DLL 의존성 `dumpbin /dependents` 검사)<br>- 고해상도(4K) 이미지 메모리·성능 테스트, High-DPI(100%/150%/200%) 테스트<br>- `README.md` 작성 (나만의 아이디어 상세 설명 + 스크린샷/GIF) 및 `ai_sessions/` 정리 |

---

## 7. 리스크 및 대응 방안

| 리스크 | 영향도 | 대응 방안 |
| :--- | :---: | :--- |
| **GrabCut 연산 시간 지연** (고해상도 이미지에서 CPU Min-Cut 부하) | 높음 | 작업 해상도 자동 다운샘플링(장변 640px 기준) + `std::thread` 비동기 실행 + 진행률/취소 UI + 원본 해상도 경계 보정 업샘플링 |
| **외부 DLL 의존성 혼입** (깨끗한 PC 실행 실패) | 치명적 | MFC/CRT 정적 링크(`/MT`) 유지, Windows 10/11 기본 내장 시스템 DLL(`d2d1`, `dwrite`, `windowscodecs`, `gdiplus` 등)만 사용. Release 빌드 후 `dumpbin /dependents MyPaint.exe`로 최종 검증 |
| **Undo 히스토리 메모리 폭증** (다중 레이어 대형 캔버스) | 중간 | 전체 문서 복사 대신 **변경된 레이어(또는 Dirty Rect 타일) 단위 스냅샷** 저장 및 최대 히스토리 개수/메모리 상한(예: 512MB) 설정 |
| **High-DPI 환경에서 커스텀 UI 흐림/어긋남** | 중간 | `PerMonitorHighDPIAware` + `WM_DPICHANGED` 핸들링, 모든 레이아웃 수치를 DIP(Device Independent Pixel) 기준으로 계산 |
| **AI 대화 기록 누락** (과제 평가 불이익) | 높음 | 작업 완료 시점의 전체 AI 대화 로그를 편집 없이 원본 형태로 `ai_sessions/`에 보관 |
