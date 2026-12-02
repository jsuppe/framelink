# Decision 3 fix check on the Windows host. Fresh build of the revision; then:
# 300 sets of tests 1-24 in suite order (both death tests, all sets run, every
# outcome counted); the decision 13 death tests x3; the native 1080p60 fault
# cells (declared set x5); the whole suite. Under the validation mutex.
param([string]$rev, [int]$sets = 300)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\fix-$rev"; $out = "$d-out"
if (Test-Path $d) { Write-Host "refusing: $d exists"; exit 1 }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
git clone -q --no-checkout "$env:USERPROFILE\m7.bundle" $d; git -C $d checkout -q --detach $rev
Write-Host ("revision " + (git -C $d rev-parse HEAD))
New-Item -ItemType Directory "$out\sets" -Force | Out-Null
function vc([string]$c) { cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && $c" }
vc "cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
Write-Host "build exit $LASTEXITCODE"
vc "python tools\check_exports.py build 2>&1" | ForEach-Object { Write-Host "exports: $_" }
$count = @{}
for ($i = 1; $i -le $sets; $i++) {
  $log = "$out\sets\set-$i.log"
  vc "ctest --test-dir build -I 1,24 -V > `"$log`" 2>&1" | Out-Null
  $txt = Get-Content $log -Raw
  foreach ($k in @('acquire refused it','the frame''s pixels were complete','flFrameConfirmed refused it','device owner: re-create','all-pixel verification passed')) { if ($txt -match [regex]::Escape($k)) { $count[$k] = 1 + [int]$count[$k] } }
  $failed = Select-String -Path $log -Pattern '\*\*\*Failed|\*\*\*Timeout|\*\*\*Exception' | ForEach-Object { $_.Line.Trim() }
  if ($failed) {
    Write-Host "set $i : $($failed -join ' | ')"
    Select-String -Path $log -Pattern 'decision 3|device owner:|line \d+:' | ForEach-Object { Write-Host "  $($_.Line.Trim())" }
  } else { Remove-Item $log }
}
Write-Host "sets run: $sets"
$count.GetEnumerator() | ForEach-Object { Write-Host ("  outcome '{0}': {1}" -f $_.Key, $_.Value) }
for ($r = 1; $r -le 3; $r++) {
  vc "ctest --test-dir build -R `"^(read_lease_d3d11_producer_death|read_lease_d3d11_producer_death_gpu_sync|gst_relay_downstream_death_win|gst_av_bench_fault_producer_kill)$`" 2>&1" | Select-String -Pattern 'Test +#|tests passed' | ForEach-Object { Write-Host "death $r : $($_.Line.Trim())" }
}
foreach ($cell in @('windows-native-bgra-1080p60', 'windows-native-nv12-1080p60')) {
  & "$d\docs\m6\fault-coverage\remaining-cells\run_cells.ps1" "$d\build\fl_gst_av_bench.exe" "$d\build\gstframelink.dll" "$out\$cell" $cell 5 | Out-Null
  $runs = Get-Content "$out\$cell\run.log"
  Write-Host ("faults $cell pass {0}/{1}" -f (($runs | Select-String 'pass=yes').Count), $runs.Count)
  $runs | Where-Object { $_ -notmatch 'pass=yes' } | ForEach-Object { Write-Host "  $_" }
}
vc "ctest --test-dir build 2>&1" | Select-String -Pattern 'tests passed|\*\*\*' | ForEach-Object { Write-Host "suite: $($_.Line.Trim())" }
Write-Host done
} finally { $m.ReleaseMutex() }
