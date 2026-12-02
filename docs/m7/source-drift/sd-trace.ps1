# One m4_source_drift case (+1000 ppm) with FRAMELINK_TRACE, on the
# existing sd-a2989669 diagnostic build. Under the validation mutex.
$m = New-Object System.Threading.Mutex($false, 'Local\FrameLinkFocusedWindowsValidation')
try { $got = $m.WaitOne([TimeSpan]::FromHours(2)) } catch [System.Threading.AbandonedMutexException] { $got = $true }
if (-not $got) { Write-Host 'mutex busy'; exit 3 }
try {
$d = "$env:USERPROFILE\dev\apichk\m7\sd-a2989669"; $o = "$d-out\traced"
if (Test-Path $o) { Remove-Item -Recurse -Force $o }
$env:GSTREAMER_1_0_ROOT_MSVC_X86_64 = 'C:\Program Files\gstreamer\1.0\msvc_x86_64\'
$env:PATH = "$env:GSTREAMER_1_0_ROOT_MSVC_X86_64" + "bin;$d\build;$env:PATH"
$env:FL_DIAG_SOURCE_DRIFT = '1'; New-Item -ItemType Directory "$d-out\trace" -Force | Out-Null; $env:FRAMELINK_TRACE = "$d-out\trace\fl"; $env:FRAMELINK_GST_TRACE = "$d-out\trace\gst"; $env:FRAMELINK_TRACE_EVENTS = '262144'
python "$d\test\m4_source_drift.py" --build "$d\build" --output $o --rates 1000 --skip-recovery 2>&1 | Select-Object -Last 2
Write-Host "rc $LASTEXITCODE"
} finally { $m.ReleaseMutex() }
