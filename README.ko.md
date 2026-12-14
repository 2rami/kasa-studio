<p align="center">
  <img src="docs/readme/icon.webp" width="112" alt="">
</p>

<h1 align="center">KasaStudio</h1>

<p align="center">OBS와 함께 쓰는 Live2D 방송 작업실.</p>

<p align="center">
  <a href="https://github.com/2rami/kasa-studio/releases/latest"><img src="https://img.shields.io/github/v/release/2rami/kasa-studio?style=flat-square&label=release&color=19B7F2&labelColor=141414" alt="릴리스"></a>
  <img src="https://img.shields.io/badge/macOS%20%C2%B7%20Windows-DCF26A?style=flat-square&labelColor=141414" alt="macOS · Windows">
</p>

<p align="center">
  <a href="https://kasa.page">웹사이트</a> ·
  <a href="https://kasa.page/#launcher">다운로드</a> ·
  <a href="README.md">English</a>
</p>

카사스튜디오(KasaStudio)는 Live2D 아바타로 방송하는 데스크톱 앱이다. Cubism 모델을 불러와 웹캠이나 아이폰으로 잡은 얼굴 움직임을 입히고, WebSocket으로 OBS를 다룬다. 공식 Cubism SDK 위의 네이티브 C++ 앱이라 브라우저, Node, Electron이 필요 없다.

## 설치

[카사런처](https://kasa.page/#launcher)로 설치하는 게 가장 쉽다. 설치와 업데이트를 맡는다.

직접 받으려면 [Releases](https://github.com/2rami/kasa-studio/releases/latest)에서 고른다.

| 플랫폼 | 파일 |
|---|---|
| macOS (Apple Silicon) | `KasaStudio-<버전>-macos-arm64.dmg` |
| Windows 10 1809 이상 (x64) | `KasaStudio-<버전>-windows-x86_64.msi`, 관리자 승인 없이 사용자별로 설치 |

macOS 판은 ad-hoc 서명만 했고 공증을 받지 않았다. 처음 실행이 막히면 시스템 설정의 개인정보 보호 및 보안에서 허용한다. Windows 설치 파일은 서명하지 않았다.

Live2D 모델은 들어 있지 않다. 모델 화면에서 가진 모델을 가져온다.

## 모델

**모델** 화면에서 `.model3.json`이나 모델 ZIP을 고른다. `.model3.json`은 원래 폴더에서 그대로 읽는다. ZIP은 모델 본체, 텍스처, 물리, 표정, 모션 참조를 확인한 뒤 앱의 모델 보관함으로 복사한다. 모델 폴더 밖을 가리키는 경로와 심볼릭 링크는 거부하고, 풀었을 때 256MB를 넘는 ZIP은 받지 않는다.

모델에 든 표정과 모션은 미리보기 아래에 단추로 뜬다. 모델 화면에는 모델 상점의 목록도 뜬다. 구매 내역의 받기 코드를 붙여 넣으면 그 모델을 가져온다.

## OBS

OBS에서 도구 > WebSocket 서버 설정을 열어 서버를 켜고, 주소와 비밀번호를 카사스튜디오에 넣는다. 기본 주소는 `ws://127.0.0.1:4455`다. 실제 장면 목록과 미리보기, 장면 전환, 입력 볼륨과 음소거, 녹화, 방송 시작과 종료를 다루고, 방송 시작과 종료는 한 번 더 확인한다.

방송에 나가는 아바타는 `Kasa Studio Pet`이라는 투명한 항상 위 창이다. OBS의 창 캡처로 이 창을 고른다. 창은 끌어서 옮기고, 클릭 통과로 둘 수 있고, macOS 메뉴 막대 아이콘이나 Windows 알림 영역 아이콘에서 숨길 수 있다.

## 얼굴 추적

macOS에서는 웹캠이나 연속성 카메라를 Apple Vision으로 추적하거나, 아이폰 앱 Kasa Face의 ARKit 값을 받는다. Windows에서는 아이폰 앱을 쓴다. 카메라는 추적을 시작할 때만 켜진다. 고개, 눈깜빡임, 시선, 입, 눈썹이 Live2D 표준 파라미터를 움직이고, 모델에 없는 파라미터는 건너뛴다.

Kasa Face는 같은 Wi-Fi에 있는 컴퓨터를 알아서 찾는다. 다른 네트워크에서는 QR로 한 번 등록해 두면, 직접 연결이 안 될 때 서울 중계소를 거쳐 잇는다. 폰은 영상이 아니라 고개 회전과 표정값만 보낸다. 빌드는 [iphone/](iphone/README.md)에 있다.

## 목소리

목소리 변환은 두 가지를 다룬다. 하나는 RVC용 [w-okada Voice Changer](https://github.com/w-okada/voice-changer) 서버로, `.pth`, `.onnx`, `.index` 파일을 빈 슬롯에 올리고 음높이, 장치 같은 값을 바꾼다. 다른 하나는 같은 컴퓨터에서 도는 변환 프로그램으로, `http://127.0.0.1:18765`의 작은 HTTP API로 잇는다. 규약은 [native/README.md](native/README.md)에 있다. 변환 프로그램과 음성 모델은 앱에 들어 있지 않다.

변환된 목소리는 macOS의 BlackHole이나 Windows의 VB-CABLE 같은 가상 오디오 장치로 OBS에 넘긴다. 얼굴 추적 화면의 마이크 단추를 켜면 입력 크기에 맞춰 아바타 입이 움직인다.

## 에이전트

**파트너** 화면에서 Ollama, LM Studio, vLLM처럼 OpenAI 호환 `/v1` API를 쓰는 언어 모델을 잇는다. 답의 `text`, `emotion`, `motion` 필드가 아바타의 대사, 표정, 동작이 되고, 일반 글 답은 그대로 보여 준다. 시스템 음성으로 답을 읽게 할 수도 있다.

다른 프로그램도 `X-Studio-Token` 헤더를 붙여 `http://127.0.0.1:4781/api/agent/signal`로 같은 신호를 보낼 수 있다. 앱에서 바로 쓸 `curl` 명령을 복사한다. 이 주소로는 방송을 시작하거나 셸 명령을 돌릴 수 없다.

<details>
<summary><b>파일, 환경 변수, 검증 옵션</b></summary>

설정과 가져온 모델은 macOS에서 `~/Library/Application Support/Kasa Studio Native/`, Windows에서 `%APPDATA%\Kasa Studio Native`에 둔다. OBS 비밀번호와 에이전트 API 키는 설정 파일에 쓰지 않는다. 키는 그 실행에만 넣거나 `KASA_STUDIO_AGENT_KEY`로 준다. 에이전트 수신 토큰은 권한 `0600`으로 보관한다.

| 변수나 옵션 | 하는 일 |
|---|---|
| `KASA_STUDIO_NATIVE_DATA` | 다른 데이터 폴더를 쓴다 |
| `KASA_STUDIO_AGENT_PORT` | 에이전트 수신 포트를 바꾼다 |
| `--pet` | 아바타 창만 띄운다 |
| `--headless --frames 90 --snapshot <경로> --pet-shot <경로> --report <경로>` | 창 없이 그려 보고 검증 보고서를 쓴다 |
| `--page studio\|models\|tracking\|voice\|agent\|connections` | 검증할 화면을 고른다 |

</details>

## 소스에서 빌드

C++20으로 짰고 공식 [Cubism SDK for Native](https://docs.live2d.com/en/cubism-sdk-manual/cubism-sdk-for-native/), GLFW, Dear ImGui를 쓴다. SDK는 Live2D에서 받아 `-DCUBISM_SDK_ROOT`로 CMake에 알려 준다. Dear ImGui는 `setup.sh`가 받는다.

```sh
./native/scripts/setup.sh
cmake -S native -B native/build -DCMAKE_BUILD_TYPE=Release -DCUBISM_SDK_ROOT=/path/to/CubismSdkForNative
cmake --build native/build --parallel 3
ctest --test-dir native/build --output-on-failure
```

앱은 `native/build/Kasa Studio Native.app`이다. Windows에서는 MinGW-w64, CMake, Ninja를 갖추고 `native\scripts\build-windows.ps1`로 빌드한다. 패키징과 검증은 [native/README.md](native/README.md)에 있다.

`prototype/web/`에는 예전 React·Electron 디자인 실험이 남아 있다. 지금 앱에는 들어가지 않는다.

<p align="center"><sub>
  <a href="https://kasa.page">kasa.page</a> ·
  <a href="https://kasa.page/terms/">이용약관</a> ·
  <a href="https://kasa.page/privacy/">개인정보처리방침</a> ·
  <a href="mailto:support@kasa.page">support@kasa.page</a>
</sub></p>
