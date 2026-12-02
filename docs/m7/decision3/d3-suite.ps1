# Decision 3 (A), step 2: in the existing diagnostic tree, build everything and
# repeat tests 1-22 in suite order (as in the two suite failures) until
# read_lease_d3d11_producer_death fails. Under the mutex.
param([string]$rev, [int]$sets = 300)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\d3-$rev"; $out = "$d-out\sets"
New-Item -ItemType Directory $out -Force | Out-Null
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 10 | ForEach-Object { Write-Host "build: $_" }
Write-Host "build exit $LASTEXITCODE"
$other = @{}
for ($i = 1; $i -le $sets; $i++) {
  $log = "$out\set-$i.log"
  cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build -I 1,22 --output-on-failure > `"$log`" 2>&1"
  $failed = Select-String -Path $log -Pattern '\*\*\*Failed|\*\*\*Timeout|\*\*\*Exception' | ForEach-Object { $_.Line.Trim() }
  foreach ($f in $failed) { if ($f -notmatch 'read_lease_d3d11_producer_death') { $other[$f] = $i } }
  if ($failed -match 'read_lease_d3d11_producer_death') {
    Write-Host "set $i : read_lease_d3d11_producer_death FAILED"
    Select-String -Path $log -Pattern 'decision 3:|line \d+:' | ForEach-Object { Write-Host "  $($_.Line.Trim())" }
    break
  }
  if ($failed) { Write-Host "set $i : other failures: $($failed -join ' | ')" } else { Remove-Item $log }
}
Write-Host "sets run: $([Math]::Min($i, $sets))"
Write-Host done
} finally { $m.ReleaseMutex() }
