# M7.2 check on the Windows host: clean build of the revision; the guide's
# Windows commands as written (primary profile, NV12 1080p60, verify); the
# example tests gst_av_example_primary and m5b_gst_av_example; the full suite.
# Under the validation mutex.
param([string]$rev)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(3)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\m72-$rev"; $out = "$d-out"
if (Test-Path $d) { Write-Host "refusing: $d exists"; exit 1 }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
git clone -q --no-checkout "$env:USERPROFILE\m7.bundle" $d; git -C $d checkout -q --detach $rev
Write-Host ("revision " + (git -C $d rev-parse HEAD))
New-Item -ItemType Directory $out -Force | Out-Null
function vc([string]$c) { cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && $c" }
vc "cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
Write-Host "build exit $LASTEXITCODE"
# The guide's commands, from the source directory, as written.
Push-Location $d
$env:PATH = "$PWD\build;C:\Program Files\gstreamer\1.0\msvc_x86_64\bin;" + $env:PATH
$env:GST_PLUGIN_PATH = "$PWD\build"
$s = "$env:TEMP\fl-demo-$rev"
$c = Start-Process -PassThru -NoNewWindow -FilePath "build\framelink_gst_av.exe" -ArgumentList "consumer --session $s --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 --verify" -RedirectStandardOutput "$out\guide-consumer.out" -RedirectStandardError "$out\guide-consumer.err"
Start-Sleep -Milliseconds 500
& build\framelink_gst_av.exe producer --session $s --profile primary --format NV12 --size 1920x1080 --fps 60 --seconds 10 2> "$out\guide-producer.err"
Write-Host "guide producer exit $LASTEXITCODE"
$c.WaitForExit(); Write-Host "guide consumer exit $($c.ExitCode)"
Get-Content "$out\guide-consumer.out" | ForEach-Object { Write-Host "guide verify: $_" }
Pop-Location
vc "ctest --test-dir build -R `"^(gst_av_example_primary|m5b_gst_av_example)$`" -V > `"$out\example-tests.txt`" 2>&1" | Out-Null
Select-String -Path "$out\example-tests.txt" -Pattern ': (PASS|FAIL) |tests passed|Test +#' | ForEach-Object { Write-Host "examples: $($_.Line.Trim())" }
vc "ctest --test-dir build 2>&1" | Select-String -Pattern 'tests passed|\*\*\*' | ForEach-Object { Write-Host "suite: $($_.Line.Trim())" }
} finally { $m.ReleaseMutex() }
