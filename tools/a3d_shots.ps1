# Names the pictures a ROM sent during a captured run (remote_screenshot():
# make BENCH=1 BENCH_SHOTS=1, make TOUR=1). The log holds a `SHOT,<label>,...`
# row before each picture and sc64deployer's "Wrote ... pixels to
# [screenshot-<time>.png]" line after it; the PNG files lie beside the log.
#
#   tools\a3d_shots.ps1 -Log build\usb-run.log [-OutDir build\shots\run]
#
# Moves each picture to <OutDir>\<label>.png and prints one line per picture.
param(
    [Parameter(Mandatory = $true)][string]$Log,
    [string]$OutDir = ""
)
$ErrorActionPreference = "Stop"
$logDir = Split-Path -Parent (Resolve-Path $Log).Path
if (-not $OutDir) { $OutDir = Join-Path $logDir ("shots-" + [IO.Path]::GetFileNameWithoutExtension($Log)) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$label = $null
$moved = 0
$lost = 0
foreach ($line in Get-Content $Log) {
    if ($line -match "^SHOT,([^,]+),") {
        if ($label) { Write-Output "A3D_SHOTS,LOST,$label"; $lost++ }
        $label = $Matches[1]
    } elseif ($label -and $line -match "Wrote \d+x\d+ pixels to \[(screenshot-[^\]]+\.png)\]") {
        $src = Join-Path $logDir $Matches[1]
        $dst = Join-Path $OutDir ($label + ".png")
        if (Test-Path $src) {
            Move-Item -Force $src $dst
            Write-Output "A3D_SHOTS,OK,$label,$dst"
            $moved++
        } else {
            Write-Output "A3D_SHOTS,MISSING,$label,$src"
            $lost++
        }
        $label = $null
    }
}
if ($label) { Write-Output "A3D_SHOTS,LOST,$label"; $lost++ }
Write-Output "A3D_SHOTS,END,$moved,$lost"
