# 카사스튜디오 (Kasa Studio)

카사스튜디오는 Live2D 아바타와 OBS를 연결해 방송하는 macOS·Windows용 작업실이다.
Live2D 모델 가져오기, 표정과 동작, 얼굴 추적, RVC 음성 변환을 지원한다.

## 설치

1. **카사런처로 설치·업데이트.** [카사런처 안내](https://kasa.page/#launcher)에서 운영체제를 확인하고 [카사런처 다운로드](https://github.com/2rami/kasalauncher/releases/latest)에서 런처를 받는다. 런처에서 **카사스튜디오**을 선택한다.
2. **GitHub에서 직접 받기.** [카사스튜디오 최신 릴리스](https://github.com/2rami/kasa-studio/releases/latest)의 Assets에서 macOS(Apple Silicon)는 `.dmg`, Windows(x64)는 `.msi`를 받는다.

## 사용하기

1. **모델** 화면에서 `.model3.json` 또는 모델 ZIP을 가져온다.
2. **얼굴 추적** 화면에서 입력을 고른다. macOS에서는 웹캠이나 아이폰을, Windows에서는 Kasa Face가 실행 중인 아이폰을 쓴다.
3. OBS에서 WebSocket 서버를 켜고 카사스튜디오의 연결 설정에 주소를 입력한다. 방송에 아바타를 띄우려면 OBS의 창 캡처에서 `Kasa Studio Pet` 창을 고른다.

기능별 설정은 [실행·연결·검증 안내](native/README.md)에 있다.

## 소스에서 빌드

C++20과 공식 Live2D Cubism SDK for Native를 쓰며 GLFW와 Dear ImGui로 화면을 그린다.

```sh
./native/scripts/setup.sh
cmake -S native -B native/build -DCMAKE_BUILD_TYPE=Release
cmake --build native/build --parallel 3
```

실행 파일은 `native/build/Kasa Studio Native.app`이다. Windows는 `native\scripts\build-windows.ps1`로 빌드한다. [실행·연결·검증 안내](native/README.md)에서 설정과 검증 방법을 확인할 수 있다.

기존 React/Electron 코드는 `prototype/web/`에 디자인 실험으로 보관한다. 현재 앱의 빌드나 실행에는 포함되지 않는다. [이전 웹판 기록](docs/web-prototype.md).

---

[kasa.page](https://kasa.page/) · [이용약관](https://kasa.page/terms/) · [개인정보처리방침](https://kasa.page/privacy/) · 문의 [support@kasa.page](mailto:support@kasa.page)
