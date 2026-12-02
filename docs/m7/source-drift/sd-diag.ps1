# m4_source_drift diagnostic on the Windows host (Jon, 2026-12-02: option 2).
# Fresh build of the revision with source-drift-diag.patch applied; then
#  A: the test alone, $alone runs;
#  B: tests 1-143 in suite order, then the test, until it fails (at most $sets).
# The test runs as ctest runs it, but directly, with --output so every log is
# kept, and with FL_DIAG_SOURCE_DRIFT=1 (timing lines only). Under the mutex.
param([string]$rev, [int]$alone = 60, [int]$sets = 25)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\sd-$rev"; $out = "$d-out"
if (Test-Path $d) { Write-Host "refusing: $d exists"; exit 1 }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
git clone -q --no-checkout "$env:USERPROFILE\m7.bundle" $d; git -C $d checkout -q --detach $rev
git -C $d apply "$d\docs\m7\source-drift\source-drift-diag.patch"
Write-Host ("revision " + (git -C $d rev-parse HEAD) + " + diag patch exit $LASTEXITCODE")
New-Item -ItemType Directory "$out\alone", "$out\suite" -Force | Out-Null
function vc([string]$c) { cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && $c" }
vc "cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
Write-Host "build exit $LASTEXITCODE"
function drift([string]$o) {
  $env:FL_DIAG_SOURCE_DRIFT = '1'
  vc "python test\m4_source_drift.py --build `"$d\build`" --output `"$o`" > `"$o.txt`" 2>&1" | Out-Null
  $rc = $LASTEXITCODE; Remove-Item Env:FL_DIAG_SOURCE_DRIFT; return $rc
}
$fa = 0
for ($i = 1; $i -le $alone; $i++) {
  $rc = drift "$out\alone\run-$i"
  if ($rc -ne 0) { $fa++; Write-Host "alone $i : FAILED rc=$rc"; Get-Content "$out\alone\run-$i.txt" | Select-Object -Last 3 | ForEach-Object { Write-Host "  $_" } }
}
Write-Host "alone: $fa failures in $alone"
$ran = 0
for ($i = 1; $i -le $sets; $i++) {
  $ran = $i
  vc "ctest --test-dir build -I 1,143 > `"$out\suite\set-$i-ctest.txt`" 2>&1" | Out-Null
  Select-String -Path "$out\suite\set-$i-ctest.txt" -Pattern '\*\*\*Failed|\*\*\*Timeout|\*\*\*Exception' | ForEach-Object { Write-Host "set $i ctest: $($_.Line.Trim())" }
  $rc = drift "$out\suite\set-$i"
  if ($rc -ne 0) { Write-Host "set $i : m4_source_drift FAILED rc=$rc"; Get-Content "$out\suite\set-$i.txt" | Select-Object -Last 3 | ForEach-Object { Write-Host "  $_" }; break }
}
Write-Host "suite-order sets run: $ran"
Write-Host 'done'
} finally { $m.ReleaseMutex() }
