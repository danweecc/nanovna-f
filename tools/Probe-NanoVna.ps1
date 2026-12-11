[CmdletBinding()]
param(
    [string]$Port,
    [switch]$Calibration
)

$ErrorActionPreference = 'Stop'

if (-not $Port) {
    $devices = @(Get-PnpDevice -PresentOnly -Class Ports |
        Where-Object { $_.InstanceId -like 'USB\VID_0483&PID_5740*' -and
                       $_.FriendlyName -match '\(COM\d+\)$' })
    if ($devices.Count -ne 1) {
        throw 'Expected one STM32 serial device. Specify the NanoVNA-F port with -Port COM4.'
    }
    $Port = [regex]::Match($devices[0].FriendlyName, 'COM\d+(?=\)$)').Value
}

$commands = @('version', 'info')
if ($Calibration) {
    # These commands query the active arrays. They do not recall or save slots.
    $commands += @('cal', 'frequencies', 'data 2', 'data 3', 'data 4', 'data 5', 'data 6')
}

$serial = [System.IO.Ports.SerialPort]::new($Port, 115200, 'None', 8, 'One')
$serial.DtrEnable = $true
$serial.WriteTimeout = 2000
try {
    $serial.Open()
    Start-Sleep -Milliseconds 300
    $serial.DiscardInBuffer()
    foreach ($command in $commands) {
        Write-Output ">>> $command"
        $serial.Write("$command`r")
        $response = [System.Text.StringBuilder]::new()
        $timer = [System.Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 40
            [void]$response.Append($serial.ReadExisting())
            $reply = $response.ToString()
        } until ($reply -match '(?m)^\s*ch>\s*$' -or $timer.Elapsed.TotalSeconds -ge 15)
        Write-Output $reply
        if ($reply -notmatch '(?m)^\s*ch>\s*$') {
            throw "No shell prompt after '$command' on $Port."
        }
    }
} finally {
    $serial.Dispose()
}
