# Decision 14 (Jon, 2026-11-30: S1, H1, F1): the Windows requalification on the
# final revision. Runs in the interactive session as a scheduled task with
# highest privileges (d14-start.ps1), so the display hold is honoured and the
# adapter disable/enable can run. Phases, in order (-phases to run a subset;
# a phase whose output exists refuses to run again, so no rerun replaces a
# result):
#   host        record host conditions
# Every launch disables Defender's scheduled-scan task for its run window and
# re-enables it at the end, whatever happens (H1); real-time protection stays on.
#   build       the revision from $USERPROFILE\d14.bundle; hashes; exports
#   suite       the whole Windows suite
#   rate-native the four native 1800 s cells (run_local_native_rate_cells.py)
#   rate-cpu    the four shared-CPU 1800 s cells (fl_gst_av_bench --shared-cpu)
#   faults      the declared fault set, 5 runs, on the 8 cells (run_cells.ps1)
#   growth      100-cycle growth, native (device-owner profile, the supported
#               one) and shared CPU (3 restart kinds each)
#   devloss     decision 13: consumer TDR x3, producer TDR x3, forced TDR x3,
#               physical loss x1 (dl-*.ps1, which take the mutex themselves)
#   renderer    vkrender's Windows renderer evidence (d14-vkr.ps1)
# The validation mutex is held for the phases that run here; the devloss and
# renderer scripts take it themselves.
param([string]$rev, [string]$vkrRev, [string[]]$phases = @('host', 'build', 'suite', 'rate-native', 'rate-cpu', 'faults', 'growth', 'devloss', 'renderer'))
$ErrorActionPreference = 'Continue'
$R = "$env:USERPROFILE\dev\apichk\d14"; $d = "$R\src"; $out = "$R\out"
New-Item -ItemType Directory -Force $R, $out | Out-Null
$log = "$R\run.log"
function L($s) { $line = "{0} {1}" -f (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ss.fffZ'), $s; Add-Content $log $line; Write-Host $line }
function Requests($tag) { $r = powercfg /requests; $i = [array]::IndexOf($r, 'DISPLAY:'); $j = [array]::IndexOf($r, 'SYSTEM:'); L ("$tag display requests: " + (($r[($i + 1)..($j - 1)] | Where-Object { $_ }) -join ' | ')) }
function Fresh($path) { if (Test-Path $path) { L "refusing: $path exists (no rerun replaces a result)"; return $false }; New-Item -ItemType Directory -Force $path | Out-Null; return $true }
$mutex = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
function Locked([scriptblock]$body) {
  try { $got = $mutex.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
  if (-not $got) { L 'mutex busy'; return }
  try { & $body } finally { $mutex.ReleaseMutex() }
}
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
$py = (Get-Command python).Source
$scanTask = @{ TaskPath = '\Microsoft\Windows\Windows Defender\'; TaskName = 'Windows Defender Scheduled Scan' }

# Display: wake it (zero-delta mouse move, as vkrender does at presentation
# start) and hold system and display awake for the whole run.
Add-Type -Namespace W -Name U -MemberDefinition @'
[DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, System.UIntPtr e);
[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);
'@
[W.U]::mouse_event(1, 0, 0, 0, [UIntPtr]::Zero)
$prev = [W.U]::SetThreadExecutionState([Convert]::ToUInt32('80000003', 16))
L "start: revision $rev vkrender $vkrRev phases $($phases -join ','); session hold returned $prev"
$scanBefore = (Get-ScheduledTask @scanTask).State
Disable-ScheduledTask @scanTask | Out-Null
L ("defender scheduled scan task: $scanBefore -> " + (Get-ScheduledTask @scanTask).State + "; real-time protection " + (Get-MpComputerStatus).RealTimeProtectionEnabled)
Start-Sleep 10; Requests 'start'

try {
  if ($phases -contains 'host') {
    $h = "$out\host"; if (Fresh $h) {
      Get-MpPreference | Select-Object ScanScheduleDay, ScanScheduleTime, ScanScheduleQuickScanTime, DisableRealtimeMonitoring, ScanAvgCPULoadFactor | Format-List | Out-String | Set-Content "$h\defender-preferences.txt"
      Get-MpComputerStatus | Select-Object RealTimeProtectionEnabled, AntivirusSignatureLastUpdated, QuickScanEndTime, FullScanEndTime | Format-List | Out-String | Set-Content "$h\defender-status.txt"
      Get-ScheduledTask -TaskPath $scanTask.TaskPath | Select-Object TaskName, State | Format-Table | Out-String | Set-Content "$h\defender-tasks-during.txt"
      powercfg /getactivescheme | Set-Content "$h\power.txt"
      powercfg /q SCHEME_CURRENT SUB_VIDEO VIDEOIDLE | Set-Content "$h\display-idle.txt"
      powercfg /requests | Set-Content "$h\requests.txt"
      Get-Process | Where-Object { $_.MainWindowTitle } | Select-Object Name, Id | Format-Table | Out-String | Set-Content "$h\windowed-processes.txt"
      Get-Process | Select-Object Name, Id, SessionId, StartTime | ConvertTo-Json | Set-Content "$h\processes.json"
      nvidia-smi --query-gpu=name,driver_version,pstate --format=csv | Set-Content "$h\gpu.csv"
      Get-CimInstance Win32_OperatingSystem | Select-Object Caption, Version, BuildNumber | Format-List | Out-String | Set-Content "$h\os.txt"
      L 'host recorded'
    }
  }
  if ($phases -contains 'build') { Locked {
    if (Test-Path $d) { L "refusing: $d exists" } else {
      git clone -q --no-checkout "$env:USERPROFILE\d14.bundle" $d; git -C $d checkout -q --detach $rev
      L ("revision " + (git -C $d rev-parse HEAD))
      cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && cmake --preset ci >nul && cmake --build --preset ci 2>&1" | Select-String -Pattern 'error C|LNK[0-9]|FAILED' | Select-Object -First 15 | ForEach-Object { L "build: $_" }
      L "build exit $LASTEXITCODE"
      Get-ChildItem "$d\build" -Include *.exe, *.dll -Recurse -Depth 0 | Get-FileHash | ForEach-Object { "{0}  {1}" -f $_.Hash.ToLower(), (Split-Path $_.Path -Leaf) } | Set-Content "$out\binaries.sha256"
      cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && python tools\check_exports.py build 2>&1" | ForEach-Object { L "exports: $_" }
    } } }
  if ($phases -contains 'suite') { Locked {
    $s = "$out\suite"; if (Fresh $s) {
      cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build --output-on-failure 2>&1" | Set-Content "$s\ctest.log"
      Copy-Item "$d\build\Testing\Temporary\LastTest.log" "$s\LastTest.log" -ErrorAction SilentlyContinue
      Select-String -Path "$s\ctest.log" -Pattern 'tests passed|\*\*\*' | ForEach-Object { L "suite: $($_.Line.Trim())" }
    } } }
  if ($phases -contains 'rate-native') { Locked {
    $s = "$out\rate-native"; if (Fresh $s) { Requests 'rate-native'
      Set-Location $d
      & $py tools\run_local_native_rate_cells.py --exe "$d\build\fl_gst_local_native_bench_win.exe" --plugin "$d\build\gstframelink.dll" --out "$s\cells" --cells bgra1080p60 nv12-1080p60 bgra4k30 nv12-4k30 --duration 1800 2>&1 | ForEach-Object { L "rate-native: $_" }
      L "rate-native exit $LASTEXITCODE"; Requests 'rate-native end'
    } } }
  if ($phases -contains 'rate-cpu') { Locked {
    $s = "$out\rate-cpu"; if (Fresh $s) { Requests 'rate-cpu'
      foreach ($c in @(@('BGRA', '1920x1080', 60, 17), @('NV12', '1920x1080', 60, 17), @('BGRA', '3840x2160', 30, 34), @('NV12', '3840x2160', 30, 34))) {
        $label = "shared-cpu-$($c[0].ToLower())-$($c[1])-$($c[2])"
        & "$d\build\fl_gst_av_bench.exe" "$d\build\gstframelink.dll" --shared-cpu --format $c[0] --size $c[1] --fps $c[2] --arrival-budget-ms $c[3] --pool 2 --video-queue 1 --output-queue-buffers 1 --latency-ms 0 --transport-only --no-output-preroll --raw --seconds 1800 --out $s --label $label *> "$s\$label.stdout"
        L ("rate-cpu $label exit $LASTEXITCODE " + ((Select-String -Path "$s\$label.summary.txt" -Pattern '^(complete|consumer\.video\.deadline_misses|consumer\.audio\.deadline_misses|consumer\.mem\.slope\.kb_per_min)=' | ForEach-Object { $_.Line }) -join ' '))
      }
      Requests 'rate-cpu end'
    } } }
  if ($phases -contains 'faults') { Locked {
    $s = "$out\faults"; if (Fresh $s) {
      foreach ($cell in 'windows-native-bgra-1080p60', 'windows-native-nv12-1080p60', 'windows-native-bgra-4k30', 'windows-native-nv12-4k30', 'windows-shared-cpu-bgra-1080p60', 'windows-shared-cpu-nv12-1080p60', 'windows-shared-cpu-bgra-4k30', 'windows-shared-cpu-nv12-4k30') {
        & "$d\docs\m6\fault-coverage\remaining-cells\run_cells.ps1" "$d\build\fl_gst_av_bench.exe" "$d\build\gstframelink.dll" "$s\$cell" $cell 5 | Out-Null
        $runs = Get-Content "$s\$cell\run.log" -ErrorAction SilentlyContinue
        L ("faults $cell pass {0}/{1}" -f (($runs | Select-String 'pass=yes').Count), $runs.Count)
        $runs | Where-Object { $_ -notmatch 'pass=yes' } | ForEach-Object { L "  faults: $_" }
      }
    } } }
  if ($phases -contains 'growth') { Locked {
    $s = "$out\growth"; if (Fresh $s) {
      foreach ($m in @(@('native', @('--native', '--device-owner', '--format', 'NV12')), @('shared-cpu', @('--shared-cpu', '--format', 'NV12')))) {
        foreach ($k in @(@('restart-producer-kill', @('--restart', 'producer', '--cycle-fault', 'kill', '--cycle-fault-at-ms', '3000')), @('restart-consumer-kill', @('--restart', 'consumer', '--cycle-fault', 'kill', '--cycle-fault-at-ms', '3000')), @('restart-producer-malformed', @('--restart', 'producer', '--cycle-fault', 'malformed', '--cycle-fault-frame', '180')))) {
          $label = "windows-$($m[0])-nv12-1080p60-$($k[0])"
          & "$d\build\fl_gst_av_bench.exe" "$d\build\gstframelink.dll" --size 1920x1080 --fps 60 --pool 2 --video-queue 1 --output-queue-buffers 1 --latency-ms 0 --transport-only --no-output-preroll --seconds 5 --cycles 100 @($m[1]) @($k[1]) --out $s --label $label *> "$s\$label.stdout"
          $gate = & $py "$d\docs\m6\fault-coverage\cycle-faults\check_cycle_faults.py" "$s\$label.summary.txt" 2>&1 | Select-Object -Last 1
          L "growth $label exit $LASTEXITCODE : $gate"
        }
      }
    } } }
  if ($phases -contains 'devloss') {
    $s = "$out\devloss"; if (Fresh $s) {
      foreach ($p in @(@('dl-tdr', 3), @('dl-producer-tdr', 3), @('dl-forcetdr', 3), @('dl-adapter', 1))) {
        & "$d\docs\m6\windows-requal-d14\$($p[0]).ps1" -rev $rev -repeats $p[1] *> "$s\$($p[0]).log"
        L ("devloss $($p[0]) done; " + ((Get-Content "$s\$($p[0]).log" | Select-String -Pattern 'exit|PASS|FAIL' | Select-Object -Last 4 | ForEach-Object { $_.Line.Trim() }) -join ' / '))
        Start-Sleep 30
      }
    } }
  if ($phases -contains 'renderer') {
    $s = "$out\renderer"; if (Fresh $s) {
      & "$d\docs\m6\windows-requal-d14\d14-vkr.ps1" -vkrRev $vkrRev -flRev $rev -reps 3 *> "$s\d14-vkr.log"
      L ("renderer done; " + ((Get-Content "$s\d14-vkr.log" | Select-String -Pattern ' exit ' | ForEach-Object { $_.Line.Trim() }) -join ' / '))
    } }
} finally {
  if ($scanBefore -ne 'Disabled') { Enable-ScheduledTask @scanTask | Out-Null }
  L ("defender scheduled scan task restored: " + (Get-ScheduledTask @scanTask).State)
  Requests 'end'
  [W.U]::SetThreadExecutionState([Convert]::ToUInt32('80000000', 16)) | Out-Null
  L 'done'
}
