# Decision 4 check on the Windows host: clean build of the revision, exports,
# gst_native_producer_win x5 with its progress lines kept, then the full suite.
# Under the validation mutex.
param([string]$rev, [int]$runs = 5)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\d4-$rev"; $out = "$d-out"
if (Test-Path $d) { Write-Host "refusing: $d exists"; exit 1 }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
git clone -q --no-checkout "$env:USERPROFILE\m7.bundle" $d; git -C $d checkout -q --detach $rev
Write-Host ("revision " + (git -C $d rev-parse HEAD))
New-Item -ItemType Directory $out -Force | Out-Null
function vc([string]$c) { cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && $c" }
vc "cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
Write-Host "build exit $LASTEXITCODE"
vc "python tools\check_exports.py build 2>&1" | ForEach-Object { Write-Host "exports: $_" }
for ($i = 1; $i -le $runs; $i++) {
  $log = "$out\native-producer-$i.log"
  vc "ctest --test-dir build -R `"^gst_native_producer_win$`" -V > `"$log`" 2>&1" | Out-Null
  Select-String -Path $log -Pattern 'Test +#|progress 2[0-9] |Total Test' | ForEach-Object { Write-Host "run $i : $($_.Line.Trim())" }
}
vc "ctest --test-dir build 2>&1" | Select-String -Pattern 'tests passed|\*\*\*' | ForEach-Object { Write-Host "suite: $($_.Line.Trim())" }
} finally { $m.ReleaseMutex() }
