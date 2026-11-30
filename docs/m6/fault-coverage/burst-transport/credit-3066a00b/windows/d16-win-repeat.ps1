# Decision 16: repeat one test on an already built revision, under the validation mutex.
param([string]$rev, [string]$test, [int]$n = 10)
$ErrorActionPreference = 'Continue'
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\d16\$rev"
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$env:PATH"
Write-Host ("revision " + (git -C $d rev-parse HEAD))
for ($i = 1; $i -le $n; $i++) {
  $r = cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d $d && ctest --test-dir build -R ^^$test$ --output-on-failure 2>&1"
  $s = ($r | Select-String -Pattern 'Passed|Failed' | Select-Object -First 1)
  $why = ($r | Select-String -Pattern 'AssertionError|FAIL:' | Select-Object -First 1)
  Write-Host "run $i : $s $why"
}
Write-Host done
} finally { $m.ReleaseMutex() }
