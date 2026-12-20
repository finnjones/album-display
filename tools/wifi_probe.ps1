# Live Wi-Fi link check for the album display. Pings the display and the router side by side and
# prints one line every few seconds, so you can turn or move the display and watch the link change.
#
#   powershell -File tools\wifi_probe.ps1                 (run from the project folder)
#   powershell -File tools\wifi_probe.ps1 -Target 192.168.0.42 -Seconds 60
#
# While it runs, press 1-9 to label the lines that follow (say 1 = facing the router, 2 = turned
# away), and q to stop and print a summary per label. The router column is the control: if it also
# drops replies, the trouble is on the PC's side of the network, not the display's.
#
# Reading the display column: a good link loses nothing and answers in a few ms. Lost replies, or a
# typical time over about 50 ms, mean a weak link. It needs no device key and no firmware change.
param(
    [string]$Target = "albumdisplay.local",
    [int]$Seconds = 0,          # 0 = run until q
    [int]$WindowSeconds = 5,    # one printed line covers this long
    [int]$IntervalMs = 250,     # gap between pings
    [int]$TimeoutMs = 1000
)

$ErrorActionPreference = "Stop"

function Resolve-Ip4([string]$name) {
    $addr = $null
    if ([System.Net.IPAddress]::TryParse($name, [ref]$addr)) { return $addr }
    $found = [System.Net.Dns]::GetHostAddresses($name) | Where-Object { $_.AddressFamily -eq 'InterNetwork' }
    if (-not $found) { throw "no IPv4 address for $name" }
    return @($found)[0]
}

function Get-Stats($samples) {
    # $samples: reply times in ms, -1 for a lost reply
    $all = @($samples)
    $ok = @($all | Where-Object { $_ -ge 0 } | Sort-Object)
    $lostPct = if ($all.Count) { 100.0 * ($all.Count - $ok.Count) / $all.Count } else { 0 }
    $typical = if ($ok.Count) { $ok[[int][math]::Floor($ok.Count / 2)] } else { $null }
    $worst = if ($ok.Count) { $ok[$ok.Count - 1] } else { $null }
    return [pscustomobject]@{ Sent = $all.Count; LostPct = $lostPct; Typical = $typical; Worst = $worst }
}

function Format-Stats($s) {
    if ($null -eq $s.Typical) { return "lost {0,3:N0}%   no replies      " -f $s.LostPct }
    return "lost {0,3:N0}%  {1,4} ms (max {2,4})" -f $s.LostPct, $s.Typical, $s.Worst
}

function Read-Key {
    try {
        if ([Console]::KeyAvailable) { return [Console]::ReadKey($true).KeyChar }
    } catch { }  # no keyboard (output piped or run by a script)
    return $null
}

try { $displayIp = Resolve-Ip4 $Target }
catch {
    Write-Host "Could not find $Target on the network. Is the display powered and on Wi-Fi?"
    Write-Host "If it is, pass its address: -Target <ip> (the router's device list shows it)."
    exit 2
}
$route = Get-NetRoute -DestinationPrefix "0.0.0.0/0" | Sort-Object RouteMetric | Select-Object -First 1
$routerIp = [System.Net.IPAddress]::Parse($route.NextHop)
$viaWifi = $route.InterfaceAlias -match "Wi-?Fi|Wireless|WLAN"

Write-Host "Display $displayIp, router $routerIp (this PC reaches it over $($route.InterfaceAlias))."
if ($viaWifi) { Write-Host "This PC is on Wi-Fi too, so watch the router column: it shows the PC's own link." }
Write-Host "Keys: 1-9 label what follows, q stops. One line per $WindowSeconds s."
Write-Host ""
Write-Host "time      label  display                        router"

$pingA = New-Object System.Net.NetworkInformation.Ping
$pingB = New-Object System.Net.NetworkInformation.Ping
$label = "-"
$byLabel = [ordered]@{}
$winDisplay = New-Object System.Collections.Generic.List[int]
$winRouter = New-Object System.Collections.Generic.List[int]
$started = Get-Date
$winStart = $started
$stop = $false

function Send-One($ping, $ip) {
    try {
        $r = $ping.Send($ip, $TimeoutMs)
        if ($r.Status -eq 'Success') { return [int]$r.RoundtripTime }
    } catch { }
    return -1
}

function Close-Window {
    if ($winDisplay.Count -eq 0) { return }
    $d = Get-Stats $winDisplay
    $r = Get-Stats $winRouter
    Write-Host ("{0:HH:mm:ss}  {1,-5}  {2}  {3}" -f (Get-Date), $script:label, (Format-Stats $d), (Format-Stats $r))
    if (-not $byLabel.Contains($script:label)) { $byLabel[$script:label] = New-Object System.Collections.Generic.List[int] }
    $byLabel[$script:label].AddRange($winDisplay)
    $winDisplay.Clear()
    $winRouter.Clear()
    $script:winStart = Get-Date
}

while (-not $stop) {
    $winDisplay.Add((Send-One $pingA $displayIp))
    $winRouter.Add((Send-One $pingB $routerIp))

    $key = Read-Key
    if ($key -eq 'q') { $stop = $true }
    elseif ($key -match '^[1-9]$') {
        Close-Window  # what was measured so far belongs to the old label
        $label = [string]$key
        Write-Host "          now measuring position $label"
    }

    $now = Get-Date
    if (($now - $winStart).TotalSeconds -ge $WindowSeconds) { Close-Window }
    if ($Seconds -gt 0 -and ($now - $started).TotalSeconds -ge $Seconds) { $stop = $true }
    if (-not $stop) { Start-Sleep -Milliseconds $IntervalMs }
}
Close-Window

Write-Host ""
Write-Host "Summary (display only)"
foreach ($name in $byLabel.Keys) {
    $s = Get-Stats $byLabel[$name]
    Write-Host ("  position {0,-3} {1}  from {2} pings" -f $name, (Format-Stats $s), $s.Sent)
}
