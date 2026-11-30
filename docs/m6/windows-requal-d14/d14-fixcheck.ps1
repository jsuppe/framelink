# Decision 14: check a fix revision before the requalification rerun (not a
# requalification result). Builds the revision from d14.bundle, runs the
# declared fault set on the given native cells, then the whole suite. Under the
# validation mutex.
param([string]$rev, [string[]]$cells = @('windows-native-bgra-1080p60', 'windows-native-nv12-1080p60'))
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\d14\fix-$rev"; $out = "$d-out"
if (Test-Path $out) { Write-Host "refusing: $out exists"; exit 1 }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
if (-not (Test-Path $d)) {
  git clone -q --no-checkout "$env:USERPROFILE\d14.bundle" $d; git -C $d checkout -q --detach $rev
  cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
  Write-Host "build exit $LASTEXITCODE"
}
Write-Host ("revision " + (git -C $d rev-parse HEAD))
New-Item -ItemType Directory $out | Out-Null
foreach ($cell in $cells) {
  & "$d\docs\m6\fault-coverage\remaining-cells\run_cells.ps1" "$d\build\fl_gst_av_bench.exe" "$d\build\gstframelink.dll" "$out\$cell" $cell 5 | Out-Null
  $runs = Get-Content "$out\$cell\run.log"
  Write-Host ("faults $cell pass {0}/{1}" -f (($runs | Select-String 'pass=yes').Count), $runs.Count)
  $runs | Where-Object { $_ -notmatch 'pass=yes' } | ForEach-Object { Write-Host "  $_" }
}
cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build 2>&1" | Select-String -Pattern 'tests passed|\*\*\*' | ForEach-Object { Write-Host "suite: $($_.Line.Trim())" }
Write-Host done
} finally { $m.ReleaseMutex() }
