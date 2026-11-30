# Decision 16 (A3): build a revision from a git bundle and run the credit and
# receive-queue tests, then the whole Windows suite, under the validation mutex.
param([string]$rev, [string]$filter = 'producer_credit|receive_queue', [switch]$suite)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$root = "$env:USERPROFILE\dev\apichk\d16"; $d = "$root\$rev"
New-Item -ItemType Directory -Force -Path $root | Out-Null
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$env:PATH"
if (-not (Test-Path $d)) {
  git clone -q --no-checkout "$env:USERPROFILE\d16.bundle" $d; git -C $d checkout -q --detach $rev
  cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED|warning C4' | Select-Object -First 15 | ForEach-Object { Write-Host "build: $_" }
  Write-Host "build exit $LASTEXITCODE"
}
Write-Host ("revision " + (git -C $d rev-parse HEAD))
cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && python tools\check_exports.py build 2>&1" | ForEach-Object { Write-Host "exports: $_" }
cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build -R `"$filter`" --output-on-failure 2>&1" | ForEach-Object { Write-Host "test: $_" }
if ($suite) { cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build 2>&1" | Select-String -Pattern 'tests passed|\*\*\*|Failed|Timeout' | ForEach-Object { Write-Host "suite: $_" } }
Write-Host done
} finally { $m.ReleaseMutex() }
