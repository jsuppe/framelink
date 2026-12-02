# Decision 3 (A): diagnostic build of the D3D11 lease test (ready-fence patch,
# FL_DIAG_READY_FENCE), then ctest repeats until it fails. Under the mutex.
param([string]$rev, [int]$repeats = 1000, [int]$series = 3)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\d3-$rev"; $out = "$d-out"
if (Test-Path $d) { Write-Host "refusing: $d exists"; exit 1 }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$env:PATH"
git clone -q --no-checkout "$env:USERPROFILE\m7.bundle" $d; git -C $d checkout -q --detach $rev
git -C $d apply docs/m7/decision3/ready-fence-diag.patch
Write-Host ("revision " + (git -C $d rev-parse HEAD) + "; patched: " + ((git -C $d diff --stat) -join ' '))
New-Item -ItemType Directory $out | Out-Null
$env:CXXFLAGS = '/DFL_DIAG_READY_FENCE'
cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && cmake --preset ci >nul && cmake --build --preset ci --target fl_read_lease_d3d11 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
Write-Host "build exit $LASTEXITCODE"
for ($i = 1; $i -le $series; $i++) {
  $log = "$out\series-$i.log"
  cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build -R ^read_lease_d3d11_producer_death$ --repeat until-fail:$repeats --output-on-failure > `"$log`" 2>&1"
  $runs = (Select-String -Path $log -Pattern 'Test #\d+: read_lease_d3d11_producer_death').Count
  $fails = Select-String -Path $log -Pattern 'decision 3:|line \d+:' | ForEach-Object { $_.Line.Trim() }
  Write-Host "series $i : $runs runs; " + $(if ($fails) { 'FAILED' } else { 'no failure' })
  $fails | ForEach-Object { Write-Host "  $_" }
}
Write-Host done
} finally { $m.ReleaseMutex() }
