# The ROM's USB log (debugf over the SummerCart64) captured to a file by a
# detached process, so it survives the terminal or tool call that started it.
#
#   tools\usb_capture.ps1 start build\usb-run.log     start capturing (refuses if one is running)
#   tools\usb_capture.ps1 status                      the capture process and its log's size
#   tools\usb_capture.ps1 stop                        stop it and free the COM port
#
# `sc64deployer debug` holds the cart's COM port, so stop the capture before
# `sc64deployer upload`, and wait for stop to return (the port is released a
# moment after the process ends). It exits when its stdin closes, hence the
# long-running `ping` piped into it. The cart loads an uploaded ROM only when
# the console is reset.
# Do not stop a capture while someone may still be running a test on the
# console: the log is the only record of that run.
param(
    [Parameter(Mandatory = $true, Position = 0)][ValidateSet("start", "stop", "status")][string]$Action,
    [Parameter(Position = 1)][string]$Log = ""
)
$ErrorActionPreference = "Stop"
if (-not (Get-Command sc64deployer -ErrorAction SilentlyContinue)) { $env:PATH = "C:\tools\sc64deployer;" + $env:PATH }

function Get-Capture { Get-Process sc64deployer -ErrorAction SilentlyContinue }
function Get-Feeder {
    Get-CimInstance Win32_Process -Filter "Name='PING.EXE'" | Where-Object { $_.CommandLine -match "-n 86400 127\.0\.0\.1" }
}

switch ($Action) {
    "start" {
        if (-not $Log) { throw "usage: usb_capture.ps1 start <log file>" }
        if (Get-Capture) { throw "a capture is already running (usb_capture.ps1 stop first)" }
        $dir = Split-Path -Parent $Log
        if ($dir) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
        $full = Join-Path (Resolve-Path $(if ($dir) { $dir } else { "." })).Path (Split-Path -Leaf $Log)
        # In the log's folder: sc64deployer writes the pictures a ROM sends
        # (remote_screenshot) as screenshot-<time>.png into its working directory
        Start-Process cmd.exe -ArgumentList "/c", "ping -n 86400 127.0.0.1 >nul | sc64deployer debug > `"$full`"" -WindowStyle Hidden -WorkingDirectory (Split-Path -Parent $full)
        Start-Sleep -Seconds 3
        $p = Get-Capture
        if (-not $p) { throw "sc64deployer debug did not start (is the cart connected and the port free?)" }
        Write-Output "capture running (pid $($p.Id)) -> $full"
    }
    "status" {
        $p = Get-Capture
        if ($p) { Write-Output "capture running (pid $($p.Id), since $($p.StartTime))" } else { Write-Output "no capture running" }
        if ($Log -and (Test-Path $Log)) { Write-Output "${Log}: $((Get-Item $Log).Length) bytes" }
    }
    "stop" {
        Get-Capture | Stop-Process -Force
        Get-Feeder | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
        Start-Sleep -Seconds 2
        Write-Output "capture stopped"
    }
}
