<#
.SYNOPSIS
    Log the NEXUS Touchpad's battery level, as Windows reads it over
    Bluetooth, and estimate how long a charge lasts.

.DESCRIPTION
    Every few minutes it reads the battery level the touchpad reports to
    Windows over Bluetooth (no cable, no probe build), appends it to a CSV
    and prints the drain so far.

    Run it with the touchpad on battery (USB unplugged: USB charges it) and
    connected to this PC over Bluetooth, and use the touchpad as usual. The
    level is a voltage reading in 1% steps, so give it a few hours. In deep
    sleep (10 min without a touch) Bluetooth is off and Windows keeps the
    last level, so the log holds steady until a touch wakes it.

    Works from any folder: the CSV goes next to this script unless -Out
    says otherwise. Ctrl+C stops it; run it again to carry on the same CSV.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File "<repo>\tools\battery_log.ps1"
    powershell -ExecutionPolicy Bypass -File "<repo>\tools\battery_log.ps1" -Minutes 2 -Out run1.csv
#>
param(
    [int]$Minutes = 5,
    [string]$Out = (Join-Path $PSScriptRoot 'battery.csv'),
    [string]$Name = "NEXUS Touchpad"
)

# DEVPKEY_Bluetooth_Battery: the level from the device's Battery Service.
$key = '{104EA319-6EE2-4701-BD47-8DDBF425BBE5} 2'

if (-not (Test-Path $Out)) {
    "time,percent" | Out-File -Encoding ascii $Out
}
"Logging $Name's battery every $Minutes min to $Out (Ctrl+C stops)"
$first = $null

while ($true) {
    $now = Get-Date
    $dev = Get-PnpDevice -Class Bluetooth -ErrorAction SilentlyContinue |
        Where-Object { $_.FriendlyName -eq $Name } |
        Select-Object -First 1
    $pct = $null
    if ($dev) {
        $pct = (Get-PnpDeviceProperty -InstanceId $dev.InstanceId -KeyName $key `
                -ErrorAction SilentlyContinue).Data
    }

    if ($null -eq $pct) {
        "{0:HH:mm}  no Bluetooth device named '{1}' with a battery level (paired with this PC?)" -f $now, $Name
    } else {
        "$($now.ToString('s')),$pct" | Out-File -Append -Encoding ascii $Out
        if (-not $first) {
            $first = @{ t = $now; p = [int]$pct }
        }
        $hours = ($now - $first.t).TotalHours
        $used = $first.p - [int]$pct
        if ($hours -gt 0 -and $used -gt 0) {
            $rate = $used / $hours
            "{0:HH:mm}  {1}%  {2:N1} %/h so far, a full charge ~{3:N0} h" -f $now, $pct, $rate, (100 / $rate)
        } else {
            "{0:HH:mm}  {1}%" -f $now, $pct
        }
    }
    Start-Sleep -Seconds ($Minutes * 60)
}
