# M7.3 Windows clean-checkout run, second: with the PATH step INSTALL.md now documents.
# M7.3 Windows clean-checkout run on the qualification host (Jon, 2026-12-02:
# <win-host> + hosted CI). Fresh clone; then docs/INSTALL.md and docs/GUIDE.md as
# written, from a Visual Studio developer environment. Under the mutex.
param([string]$rev)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(3)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\clean3-$rev"; $out = "$d-out"; $prefix = "$out\prefix"
if (Test-Path $d) { Write-Host "refusing: $d exists"; exit 1 }
New-Item -ItemType Directory $out -Force | Out-Null
Write-Host "GSTREAMER_1_0_ROOT_MSVC_X86_64 (set by the installer): $env:GSTREAMER_1_0_ROOT_MSVC_X86_64"
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
git clone -q --no-checkout "$env:USERPROFILE\m7.bundle" $d; git -C $d checkout -q --detach $rev
Write-Host ("revision " + (git -C $d rev-parse HEAD))
# INSTALL.md (after the first M7.3 run): GStreamer's bin on PATH before running
# anything. Set once here; vcvars then adds its own paths. (Run 2 set it inside
# the cmd line, where %PATH% expands before vcvars runs, and lost ninja.)
$env:PATH = "${env:GSTREAMER_1_0_ROOT_MSVC_X86_64}bin;" + $env:PATH
function vc([string]$c) { cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && $c" }
Write-Host "=== tools"; vc "cmake --version & ninja --version & python --version" | ForEach-Object { Write-Host "  $_" }
Write-Host "=== build (INSTALL.md)"
vc "cmake --preset ci > `"$out\configure.log`" 2>&1"; Write-Host "configure exit $LASTEXITCODE"
vc "cmake --build --preset ci > `"$out\build.log`" 2>&1"; Write-Host "build exit $LASTEXITCODE"
Select-String -Path "$out\build.log" -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "  $($_.Line)" }
Write-Host "=== ctest --preset ci"
vc "ctest --preset ci 2>&1" | Select-String -Pattern 'tests passed|\*\*\*' | ForEach-Object { Write-Host "  $($_.Line.Trim())" }
Write-Host "=== ctest --test-dir build"
vc "ctest --test-dir build > `"$out\ctest-full.log`" 2>&1"; Write-Host "full suite exit $LASTEXITCODE"
Select-String -Path "$out\ctest-full.log" -Pattern 'tests passed|\*\*\*' | ForEach-Object { Write-Host "  $($_.Line.Trim())" }
Write-Host "=== install (INSTALL.md)"
vc "cmake --install build --prefix `"$prefix`" > `"$out\install.log`" 2>&1"; Write-Host "install exit $LASTEXITCODE"
Write-Host "=== use the GStreamer elements (INSTALL.md, Windows)"
vc "set GST_PLUGIN_PATH=$prefix\lib\gstreamer-1.0&& set PATH=$prefix\bin;%GSTREAMER_1_0_ROOT_MSVC_X86_64%bin;%PATH%&& gst-inspect-1.0 framelink" | Select-String -Pattern 'Version|framelink[a-z]*:' | ForEach-Object { Write-Host "  $($_.Line.Trim())" }
Write-Host "=== guide: the example in the primary profile (GUIDE.md, Windows)"
Push-Location $d
$env:PATH = "$PWD\build;${env:GSTREAMER_1_0_ROOT_MSVC_X86_64}bin;" + $env:PATH
$env:GST_PLUGIN_PATH = "$PWD\build"
$s = "$env:TEMP\fl-demo-clean3-$rev"
$c = Start-Process -PassThru -NoNewWindow -FilePath "build\framelink_gst_av.exe" -ArgumentList "consumer --session $s --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 --verify" -RedirectStandardOutput "$out\guide-consumer.out" -RedirectStandardError "$out\guide-consumer.err"
$null = $c.Handle
Start-Sleep -Milliseconds 500
& build\framelink_gst_av.exe producer --session $s --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 2> "$out\guide-producer.err"
Write-Host "guide producer exit $LASTEXITCODE"
$c.WaitForExit(); Write-Host "guide consumer exit $($c.ExitCode)"
Get-Content "$out\guide-consumer.out" | ForEach-Object { Write-Host "  $_" }
Pop-Location
Write-Host "=== done"
} finally { $m.ReleaseMutex() }
