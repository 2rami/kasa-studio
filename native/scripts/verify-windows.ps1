param([string]$Toolchain = $env:KASA_MINGW_BIN)
$ErrorActionPreference = "Stop"
$native = Split-Path -Parent $PSScriptRoot
if ($Toolchain) { $env:PATH = "$Toolchain;$env:PATH" }
$env:PYTHONIOENCODING = "utf-8"
$build = Join-Path $native "build-windows"
$app = Join-Path $build "KasaStudio.exe"
$run = Join-Path $native "..\artifacts\native\verify-$(Get-Date -Format yyyyMMddHHmmss)"
New-Item -ItemType Directory -Force $run | Out-Null
ctest --test-dir $build --output-on-failure
if ($LASTEXITCODE) { throw "단위·통합 테스트가 실패했어요." }
$env:KASA_STUDIO_NATIVE_DATA = Join-Path $run "data"; $env:KASA_STUDIO_AGENT_PORT = "0"
$process = Start-Process -FilePath $app -ArgumentList "--headless", "--frames", "90", "--snapshot", "`"$run\studio.png`"", "--pet-shot", "`"$run\pet.png`"", "--report", "`"$run\report.json`"" -RedirectStandardError (Join-Path $run "run.log") -RedirectStandardOutput (Join-Path $run "report.out") -PassThru -WindowStyle Hidden
$null = $process.Handle
if (-not $process.WaitForExit(60000)) { $process.Kill(); throw "숨김 실행이 끝나지 않았어요." }
if ($process.ExitCode) { throw "숨김 실행이 실패했어요: $(Get-Content (Join-Path $run 'run.log') -Raw)" }
Remove-Item Env:KASA_STUDIO_NATIVE_DATA, Env:KASA_STUDIO_AGENT_PORT
python (Join-Path $native "tests\report_verify.py") (Join-Path $run "report.json")
if ($LASTEXITCODE) { throw "렌더 보고서 검증이 실패했어요." }
python (Join-Path $native "tests\ui_verify.py") $app $run
if ($LASTEXITCODE) { throw "화면 검증이 실패했어요." }
