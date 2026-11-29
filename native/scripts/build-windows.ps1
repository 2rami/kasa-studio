param(
    [string]$SdkRoot = $env:CUBISM_SDK_ROOT,
    [string]$Toolchain = $env:KASA_MINGW_BIN,
    [string]$BuildType = "Release"
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
$native = Split-Path -Parent $PSScriptRoot
if ($Toolchain) { $env:PATH = "$Toolchain;$env:PATH" }
foreach ($tool in "g++", "cmake", "ninja", "dlltool") {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool 을 찾을 수 없어요. MinGW-w64(WinLibs)의 bin 폴더를 -Toolchain으로 지정해 주세요." }
}
if (-not $SdkRoot -or -not (Test-Path (Join-Path $SdkRoot "Core\include\Live2DCubismCore.h"))) { throw "공식 Cubism SDK for Native 경로를 -SdkRoot로 지정해 주세요." }
$imgui = Join-Path $native "vendor\imgui"
if (-not (Test-Path (Join-Path $imgui "imgui.h"))) {
    $run = Join-Path $native "..\artifacts\native\setup-$(Get-Date -Format yyyyMMddHHmmss)"
    New-Item -ItemType Directory -Force $run, $imgui | Out-Null
    $archive = Join-Path $run "imgui.tar.gz"
    curl.exe -fsSL "https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.93.0" -o $archive
    if ($LASTEXITCODE) { throw "Dear ImGui를 내려받지 못했어요." }
    if ((Get-FileHash $archive -Algorithm SHA256).Hash.ToLower() -ne "f7bf6bc76e5d79d40d751096663e6c5d18daf08129dd52e7f7b09e4251c8eeee") { throw "Dear ImGui 파일 검증에 실패했어요." }
    tar.exe -xzf $archive --strip-components=1 -C $imgui
    if ($LASTEXITCODE) { throw "Dear ImGui 압축을 풀지 못했어요." }
}
$build = Join-Path $native "build-windows"
cmake -S $native -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$BuildType" "-DCUBISM_SDK_ROOT=$SdkRoot"
if ($LASTEXITCODE) { throw "CMake 설정에 실패했어요." }
cmake --build $build --parallel
if ($LASTEXITCODE) { throw "빌드에 실패했어요." }
Write-Output "실행 파일: $(Join-Path $build 'KasaStudio.exe')"
