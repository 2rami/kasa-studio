param(
    [string]$Wix = $env:KASA_WIX_BIN
)
$ErrorActionPreference = "Stop"
$native = Split-Path -Parent $PSScriptRoot
$build = Join-Path $native "build-windows"
foreach ($tool in "heat.exe", "candle.exe", "light.exe") {
    if (-not $Wix -or -not (Test-Path (Join-Path $Wix $tool))) { throw "WiX Toolset 3.14 바이너리 폴더를 -Wix로 지정해 주세요." }
}
if (-not (Test-Path (Join-Path $build "KasaStudio.exe"))) { throw "먼저 build-windows.ps1로 빌드해 주세요." }
if ((Get-Content (Join-Path $native "CMakeLists.txt") -Raw) -notmatch "project\(KasaStudioNative VERSION (\d+\.\d+\.\d+)") { throw "CMakeLists.txt에서 버전을 찾지 못했어요." }
$version = $Matches[1]

$release = Join-Path $native "..\release"
$work = Join-Path $native "..\artifacts\native\msi-$(Get-Date -Format yyyyMMddHHmmss)"
$stage = Join-Path $work "stage"
New-Item -ItemType Directory -Force $release, $stage | Out-Null
Copy-Item (Join-Path $build "KasaStudio.exe"), (Join-Path $build "Live2DCubismCore.dll") $stage
Copy-Item (Join-Path $build "Resources") $stage -Recurse
# 개발 빌드에 함께 복사되는 예제 모델은 저장소와 같은 이유로 배포물에 넣지 않는다.
$models = Join-Path $stage "Resources\models"
if (Test-Path $models) { Remove-Item $models -Recurse -Force }

$msi = Join-Path $release "KasaStudio-$version-windows-x86_64.msi"
$assets = Join-Path $native "assets\windows"
& (Join-Path $Wix "heat.exe") dir $stage -nologo -cg AppFiles -dr INSTALLFOLDER -gg -srd -sfrag -sreg -var var.Stage -out (Join-Path $work "files.wxs")
if ($LASTEXITCODE) { throw "설치 파일 목록을 만들지 못했어요." }
& (Join-Path $Wix "candle.exe") -nologo -arch x64 "-dVersion=$version" "-dStage=$stage" "-dIcon=$(Join-Path $assets 'AppIcon.ico')" -out "$work\" (Join-Path $assets "KasaStudio.wxs") (Join-Path $work "files.wxs")
if ($LASTEXITCODE) { throw "WiX 컴파일에 실패했어요." }
# 사용자별 설치는 파일을 사용자 폴더에 두므로 기기 전체 설치를 전제한 ICE38·64·91 검사에 걸린다.
& (Join-Path $Wix "light.exe") -nologo -spdb -sice:ICE38 -sice:ICE64 -sice:ICE91 -out $msi (Join-Path $work "KasaStudio.wixobj") (Join-Path $work "files.wixobj")
if ($LASTEXITCODE) { throw "MSI를 만들지 못했어요." }
Write-Output $msi
Write-Output (Get-FileHash $msi -Algorithm SHA256).Hash.ToLower()
