# Decision 14: start d14-run.ps1 in the interactive desktop session as a
# scheduled task with highest privileges (the display hold needs the
# interactive session; the physical-loss case needs elevation). Run over ssh;
# returns at once. Watch $USERPROFILE\dev\apichk\d14\run.log.
param([string]$rev, [string]$vkrRev, [string]$phases = '')
$script = "$env:USERPROFILE\d14-run.ps1"
$args = "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File $script -rev $rev -vkrRev $vkrRev"
if ($phases) { $args += " -phases $phases" }
Get-Process explorer -ErrorAction SilentlyContinue | ForEach-Object { Write-Host "desktop session $($_.SessionId)" }
schtasks /create /f /tn FrameLinkD14 /sc once /st 23:59 /it /rl highest /tr "powershell $args" | Out-Null
schtasks /run /tn FrameLinkD14
