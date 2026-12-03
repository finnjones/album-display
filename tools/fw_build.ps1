# Device builds of the firmware must run from a path WITHOUT spaces (ESP-IDF hybrid compile).
# This mirrors firmware/ into a space-free folder and runs pio there.
# Usage: tools\fw_build.ps1 [-Env esp32dev] [-Dest <folder>] [extra pio args, e.g. -t upload]
param(
  [string]$Env = "esp32dev",
  [string]$Dest = (Join-Path $env:USERPROFILE "album-fw-build"),
  [Parameter(ValueFromRemainingArguments = $true)] [string[]]$PioArgs
)
$src = Join-Path (Split-Path -Parent $PSScriptRoot) "firmware"
if ($Dest -match "\s") { Write-Output "Dest must not contain spaces: $Dest"; exit 1 }

$cmd = Get-Command pio -ErrorAction SilentlyContinue
$pio = if ($cmd) { $cmd.Source } else { Join-Path $env:APPDATA "Python\Python310\Scripts\pio.exe" }
if (-not (Test-Path $pio)) { Write-Output "pio not found"; exit 1 }

# /MIR keeps Dest identical to firmware/; generated files and caches are excluded (and preserved).
robocopy $src $Dest /MIR /NFL /NDL /NJH /NJS /NP /XD .pio managed_components .dummy /XF CMakeLists.txt dependencies.lock sdkconfig.defaults sdkconfig.esp32dev | Out-Null
if ($LASTEXITCODE -ge 8) { Write-Output "robocopy failed ($LASTEXITCODE)"; exit 1 }

$t = Get-Date
& $pio run -e $Env -d $Dest @PioArgs
$code = $LASTEXITCODE
Write-Output ("build exit {0} in {1:N0} s; bin: {2}" -f $code, ((Get-Date) - $t).TotalSeconds, (Join-Path $env:USERPROFILE ".pio-build\album-display\$Env\firmware.bin"))
exit $code
