# Runs ROMs on the console one after another with nobody at the reset button:
# each ROM is uploaded with `sc64deployer upload --reboot` (the running debug
# ROM answers and restarts into it: src/debug/remote.h), its USB log captured
# to a file, and the next ROM follows when the log shows the end marker.
#
#   tools\a3d_run.ps1 -Roms build\a.z64,build\b.z64 [-LogDir build] [-Until "^BENCH_PLAYLIST,END"]
#                     [-TimeoutMin 15] [-FirstByReset] [-StopCapture]
#
# One log per ROM: <LogDir>\usb-<rom name>.log. Output: one line per event,
# the last one "A3D_RUN,END,<done>,<planned>".
#
# The ROM running on the console when a ROM is uploaded must be a debug build
# with the remote module. Otherwise the upload goes through but the console
# keeps running the old program: the script prints A3D_RUN,NEEDS_RESET and
# waits for the log as usual, so pressing reset at the console continues the
# chain. -FirstByReset says so in advance for the first ROM (a sitting's
# first ROM, or after a crash screen: a crashed ROM cannot answer).
#
# A capture that is already running belongs to somebody's test: the script
# refuses to start unless -StopCapture is given. On a timeout the capture is
# left running (the log is the only record of that run).
param(
    [Parameter(Mandatory = $true)][string[]]$Roms,
    [string]$LogDir = "build",
    [string]$Until = "^BENCH_PLAYLIST,END",
    [int]$TimeoutMin = 15,
    [switch]$FirstByReset,
    [switch]$StopCapture
)
$ErrorActionPreference = "Continue"
if (-not (Get-Command sc64deployer -ErrorAction SilentlyContinue)) { $env:PATH = "C:\tools\sc64deployer;" + $env:PATH }
$capture = Join-Path $PSScriptRoot "usb_capture.ps1"

# sc64deployer and one comma-separated -Roms value (how -File passes a list)
$Roms = @($Roms | ForEach-Object { $_ -split "," } | Where-Object { $_ })
foreach ($rom in $Roms) { if (-not (Test-Path $rom)) { Write-Output "A3D_RUN,ERROR,missing,$rom"; exit 2 } }

if (Get-Process sc64deployer -ErrorAction SilentlyContinue) {
    if (-not $StopCapture) { Write-Output "A3D_RUN,ERROR,capture_running (pass -StopCapture if it is not somebody's test)"; exit 2 }
    & $capture stop | Out-Null
}

$done = 0
$index = 0
foreach ($rom in $Roms) {
    $index++
    $name = [IO.Path]::GetFileNameWithoutExtension($rom)
    $log = Join-Path $LogDir "usb-$name.log"
    if (Test-Path $log) { Remove-Item $log -Force }

    $byReset = $FirstByReset -and $index -eq 1
    $uploadArgs = @("upload")
    if (-not $byReset) { $uploadArgs += "--reboot" }
    $uploadArgs += $rom
    $out = (& sc64deployer @uploadArgs 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0) {
        Write-Output "A3D_RUN,ERROR,upload,$name"
        Write-Output $out
        exit 3
    }
    $answered = -not ($out -match "no response")
    & $capture start $log | Out-Null
    $t0 = Get-Date
    if ($byReset) {
        Write-Output "A3D_RUN,NEEDS_RESET,$name,first ROM of the chain: press reset at the console"
    } elseif (-not $answered) {
        Write-Output "A3D_RUN,NEEDS_RESET,$name,the running ROM did not answer: press reset at the console"
    } else {
        Write-Output "A3D_RUN,REBOOTED,$name"
    }

    $deadline = $t0.AddMinutes($TimeoutMin)
    $hit = $false
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 4
        if ((Test-Path $log) -and (Select-String -Path $log -Pattern $Until -Quiet)) { $hit = $true; break }
    }
    if (-not $hit) {
        Write-Output "A3D_RUN,TIMEOUT,$name,$TimeoutMin min without /$Until/ (capture left running: $log)"
        Write-Output "A3D_RUN,END,$done,$($Roms.Count)"
        exit 4
    }
    Start-Sleep -Seconds 2
    & $capture stop | Out-Null
    $done++
    $secs = [int]((Get-Date) - $t0).TotalSeconds
    $boot = (Select-String -Path $log -Pattern "^REMOTE," | Select-Object -First 1).Line
    Write-Output "A3D_RUN,DONE,$name,${secs}s,$((Get-Item $log).Length) bytes,$boot"
}
Write-Output "A3D_RUN,END,$done,$($Roms.Count)"
