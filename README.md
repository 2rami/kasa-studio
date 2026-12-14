<p align="center">
  <img src="docs/readme/icon.webp" width="112" alt="">
</p>

<h1 align="center">KasaStudio</h1>

<p align="center">A Live2D streaming studio that drives OBS.</p>

<p align="center">
  <a href="https://github.com/2rami/kasa-studio/releases/latest"><img src="https://img.shields.io/github/v/release/2rami/kasa-studio?style=flat-square&label=release&color=19B7F2&labelColor=141414" alt="release"></a>
  <img src="https://img.shields.io/badge/macOS%20%C2%B7%20Windows-DCF26A?style=flat-square&labelColor=141414" alt="macOS · Windows">
</p>

<p align="center">
  <a href="https://kasa.page">Website</a> ·
  <a href="https://kasa.page/#launcher">Download</a> ·
  <a href="README.ko.md">한국어</a>
</p>

KasaStudio is a desktop app for streaming as a Live2D avatar. It loads a Cubism model, moves it with your face from a webcam or an iPhone, and controls OBS over WebSocket. It is native C++ on the official Cubism SDK and needs no browser, Node or Electron.

The interface is in Korean.

## Install

The easiest way is [KasaLauncher](https://kasa.page/#launcher). It installs KasaStudio and keeps it updated.

To install by hand, download from [Releases](https://github.com/2rami/kasa-studio/releases/latest):

| Platform | File |
|---|---|
| macOS (Apple Silicon) | `KasaStudio-<version>-macos-arm64.dmg` |
| Windows 10 1809 or later (x64) | `KasaStudio-<version>-windows-x86_64.msi`, installs per user without admin rights |

The macOS build is ad-hoc signed and not notarized. If macOS blocks the first launch, allow it in System Settings under Privacy & Security. The Windows installer is unsigned.

No Live2D model comes with the app. Import your own on the Models screen.

## Models

Pick a `.model3.json` or a model ZIP on the **모델** (Models) screen. A `.model3.json` is used in place. A ZIP is copied into the app's model library after KasaStudio checks the model, textures, physics, expressions and motions it references. Paths that leave the model folder and symlinks are rejected, and a ZIP may unpack to 256 MB at most.

The model's expressions and motions appear as buttons under the preview. The Models screen also lists models from the model shop. Paste the download code from a purchase to import it.

## OBS

In OBS, open Tools > WebSocket Server Settings, turn the server on, and enter its address and password in KasaStudio. The default address is `ws://127.0.0.1:4455`. KasaStudio shows the real scene list and preview, switches scenes, sets input volume and mute, records, and starts or stops the stream after asking you to confirm.

The avatar goes on stream as a transparent, always-on-top window named `Kasa Studio Pet`. Add it in OBS with Window Capture. You can drag the window, make it click-through, and hide it from the menu bar icon on macOS or the tray icon on Windows.

## Face tracking

On macOS, track with a webcam or a Continuity Camera through Apple's Vision framework, or with the Kasa Face iPhone app over ARKit. On Windows, use the iPhone app. The camera turns on only when you start tracking. Head turn, blinks, gaze, mouth and brows drive the standard Live2D parameters, and parameters the model lacks are skipped.

Kasa Face finds the computer on the same Wi-Fi by itself. On another network, register once with a QR code, and later connections fall back to a relay in Seoul when a direct link fails. The phone sends head rotation and expression values, never video. Build it from [iphone/](iphone/README.md).

## Voice

KasaStudio controls two kinds of voice conversion. One is a [w-okada Voice Changer](https://github.com/w-okada/voice-changer) server for RVC, where it uploads `.pth`, `.onnx` and `.index` files to free slots and sets pitch, devices and other options. The other is a converter running on the same computer that speaks a small HTTP API at `http://127.0.0.1:18765`, described in [native/README.md](native/README.md). Neither the converter nor voice models ship with the app.

Send the converted voice to OBS through a virtual audio device, such as BlackHole on macOS or VB-CABLE on Windows. The microphone button on the tracking screen moves the avatar's mouth with your input level.

## Agent

On the **파트너** (Partner) screen, connect a language model through any OpenAI-compatible `/v1` API, such as Ollama, LM Studio or vLLM. Replies with `text`, `emotion` and `motion` fields set the avatar's line, expression and motion, and plain text replies are shown as they are. The app can read replies aloud with the system voice.

Other programs can send the same signals to `http://127.0.0.1:4781/api/agent/signal` with an `X-Studio-Token` header. Copy a ready-made `curl` command from the app. This endpoint cannot start a stream or run shell commands.

<details>
<summary><b>Files, environment and test flags</b></summary>

Settings and imported models are stored in `~/Library/Application Support/Kasa Studio Native/` on macOS and `%APPDATA%\Kasa Studio Native` on Windows. The OBS password and the agent API key are not written to the settings file. Pass the key for one run or through `KASA_STUDIO_AGENT_KEY`. The agent token is stored with mode `0600`.

| Variable or flag | Effect |
|---|---|
| `KASA_STUDIO_NATIVE_DATA` | Use another data folder |
| `KASA_STUDIO_AGENT_PORT` | Use another port for the agent endpoint |
| `--pet` | Start with only the avatar window |
| `--headless --frames 90 --snapshot <path> --pet-shot <path> --report <path>` | Render without a window and write a check report |
| `--page studio\|models\|tracking\|voice\|agent\|connections` | Pick the screen to check |

</details>

## Build from source

KasaStudio is C++20 on the official [Cubism SDK for Native](https://docs.live2d.com/en/cubism-sdk-manual/cubism-sdk-for-native/), with GLFW and Dear ImGui. Download the SDK from Live2D and point CMake at it with `-DCUBISM_SDK_ROOT`. `setup.sh` fetches Dear ImGui.

```sh
./native/scripts/setup.sh
cmake -S native -B native/build -DCMAKE_BUILD_TYPE=Release -DCUBISM_SDK_ROOT=/path/to/CubismSdkForNative
cmake --build native/build --parallel 3
ctest --test-dir native/build --output-on-failure
```

The app is `native/build/Kasa Studio Native.app`. On Windows, build with `native\scripts\build-windows.ps1` using MinGW-w64, CMake and Ninja. Packaging and test notes are in [native/README.md](native/README.md).

`prototype/web/` keeps an earlier React and Electron design experiment. It is not part of the app.

<p align="center"><sub>
  <a href="https://kasa.page">kasa.page</a> ·
  <a href="https://kasa.page/terms/">Terms</a> ·
  <a href="https://kasa.page/privacy/">Privacy</a> ·
  <a href="mailto:support@kasa.page">support@kasa.page</a>
</sub></p>
