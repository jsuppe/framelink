# Decision 14: schedule d14-run.ps1 to start by itself at a local time today
# (the interactive, elevated task of d14-start.ps1, without starting it now).
param([string]$rev, [string]$vkrRev, [string]$at = '23:00')
$script = "$env:USERPROFILE\d14-run.ps1"
$args = "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File $script -rev $rev -vkrRev $vkrRev"
schtasks /create /f /tn FrameLinkD14 /sc once /st $at /it /rl highest /tr "powershell $args" | Out-Null
schtasks /query /tn FrameLinkD14 /fo list | Select-String 'Next Run Time|Status|Logon Mode'
