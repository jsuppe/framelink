# Decision 14: collect a pass's evidence. Summaries, logs and small text files
# are copied into a zip; every other file is hashed (raw-sha256.json).
param([string]$name = 'pass1', [string]$dir = 'd14', [string]$since = '2026-11-30T13:30:00Z')
$R = "$env:USERPROFILE\dev\apichk\$dir"; $out = "$R\out"; $stage = "$R\collect-$name"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory $stage | Out-Null
$hashes = [ordered]@{}
Get-ChildItem $out -Recurse -File | ForEach-Object {
  $rel = $_.FullName.Substring($out.Length + 1)
  $small = $_.Name -match '\.(summary\.txt|log|txt|json|sha256|csv)$' -and $_.Length -lt 2MB -and $_.Name -notmatch '\.(audio|video|push|audio-push)\.csv$'
  if ($small) { $dst = Join-Path $stage $rel; New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null; Copy-Item $_.FullName $dst }
  else { $hashes[$rel.Replace('\', '/')] = (Get-FileHash $_.FullName).Hash.ToLower() }
}
Copy-Item "$R\run.log" "$stage\run.log"
foreach ($f in "$R\vkr\run.log") { if (Test-Path $f) { Copy-Item $f "$stage\renderer-run.log" } }
$hashes | ConvertTo-Json | Set-Content "$stage\raw-sha256.json"
$from = [datetime]$since
Get-WinEvent -FilterHashtable @{LogName = 'System'; StartTime = $from.ToLocalTime()} -ErrorAction SilentlyContinue | Select-Object @{n='utc';e={$_.TimeCreated.ToUniversalTime().ToString('o')}}, ProviderName, Id, LevelDisplayName, @{n='msg';e={($_.Message -split "`n")[0]}} | ConvertTo-Json | Set-Content "$stage\system-events.json"
Get-WinEvent -FilterHashtable @{LogName = 'Microsoft-Windows-Windows Defender/Operational'; StartTime = $from.ToLocalTime()} -ErrorAction SilentlyContinue | Select-Object @{n='utc';e={$_.TimeCreated.ToUniversalTime().ToString('o')}}, Id, @{n='msg';e={($_.Message -split "`n")[0]}} | ConvertTo-Json | Set-Content "$stage\defender-events.json"
Get-WinEvent -FilterHashtable @{LogName = 'Microsoft-Windows-Windows Firewall With Advanced Security/Firewall'; StartTime = $from.ToLocalTime()} -ErrorAction SilentlyContinue | Select-Object @{n='utc';e={$_.TimeCreated.ToUniversalTime().ToString('o')}}, Id, @{n='msg';e={($_.Message -split "`n")[0]}} | ConvertTo-Json | Set-Content "$stage\firewall-events.json"
Compress-Archive -Path "$stage\*" -DestinationPath "$R\collect-$name.zip" -Force
Write-Host ("files copied {0}, hashed {1}" -f (Get-ChildItem $stage -Recurse -File).Count, $hashes.Count)
