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
#
# The signal column is the display's own figure for how well it hears the access point, read once per
# printed line from the open page http://<display>/info (limit 2 s per read, so a display that does not
# answer delays that line by at most 2 s). It reads like "-71 dBm": closer to 0 is stronger; -65 or
# better is good, -66 to -75 fair, -76 to -85 weak, below -85 very weak. It reads "-" when the page
# does not answer or the firmware does not report a signal yet (firmware older than the Wi-Fi
# resilience update never does). The per-position summary shows the typical (median) signal.
param(
    [string]$Target = "albumdisplay.local",
    [int]$Seconds = 0,          # 0 = run until q
    [int]$WindowSeconds = 5,    # one printed line covers this long
    [int]$IntervalMs = 250,     # gap between pings
    [int]$TimeoutMs = 1000,
    [int]$InfoTimeoutMs = 2000  # limit for one read of the display's /info page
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

function Get-Signal($ip) {
    # The display's Wi-Fi signal in dBm from the open /info page, or $null when the read fails or the
    # reply has no signal. The connect and the reply are each limited to $InfoTimeoutMs, so a display that
    # does not answer costs about that; one that trickles bytes can hold the read a little longer.
    try {
        $req = [System.Net.HttpWebRequest]::Create("http://$ip/info")
        $req.Timeout = $InfoTimeoutMs
        $req.ReadWriteTimeout = $InfoTimeoutMs
        $req.Proxy = $null
        $req.KeepAlive = $false
        $resp = $req.GetResponse()
        try {
            $reader = New-Object System.IO.StreamReader($resp.GetResponseStream())
            $text = $reader.ReadToEnd()
            $reader.Close()
        } finally { $resp.Close() }
        $info = $text | ConvertFrom-Json
        if ($null -ne $info.rssi -and "$($info.rssi)" -match '^-?\d+$') { return [int]$info.rssi }
    } catch { }
    return $null
}

function Format-Signal($rssi) {
    if ($null -eq $rssi) { return "-" }
    return "{0} dBm" -f $rssi
}

function Get-Median($values) {
    $v = @($values | Sort-Object)
    if ($v.Count -eq 0) { return $null }
    return $v[[int][math]::Floor($v.Count / 2)]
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
Write-Host "time      label  display                        router                        signal"

$pingA = New-Object System.Net.NetworkInformation.Ping
$pingB = New-Object System.Net.NetworkInformation.Ping
$label = "-"
$byLabel = [ordered]@{}
$signalByLabel = @{}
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
    $rssi = Get-Signal $displayIp
    Write-Host ("{0:HH:mm:ss}  {1,-5}  {2}  {3}  {4}" -f (Get-Date), $script:label, (Format-Stats $d), (Format-Stats $r), (Format-Signal $rssi))
    if (-not $byLabel.Contains($script:label)) {
        $byLabel[$script:label] = New-Object System.Collections.Generic.List[int]
        $signalByLabel[$script:label] = New-Object System.Collections.Generic.List[int]
    }
    if ($null -ne $rssi) { $signalByLabel[$script:label].Add($rssi) }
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
Write-Host "Summary (display only; signal is the typical value read from /info)"
foreach ($name in $byLabel.Keys) {
    $s = Get-Stats $byLabel[$name]
    $typicalSignal = Format-Signal (Get-Median $signalByLabel[$name])
    Write-Host ("  position {0,-3} {1}  signal {2,-8}  from {3} pings" -f $name, (Format-Stats $s), $typicalSignal, $s.Sent)
}
