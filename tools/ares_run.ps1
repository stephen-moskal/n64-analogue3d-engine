# Run a ROM in the ares emulator for a while: its debugf output goes to a log
# and, optionally, pictures of the ares window are saved at given times.
#
#   tools\ares_run.ps1 -Rom engine-debug.z64 -Seconds 20 -OutDir build\ares -Shots "8:boot,15:menu"
#   tools\ares_run.ps1 -Rom engine-debug-bench.z64 -Seconds 1800 -Until "^BENCH_PLAYLIST,END" -OutDir build\ares
#
#   -Rom      the ROM to run
#   -Seconds  stop ares after this long (default 30)
#   -Until    also stop as soon as a log line matches this regular expression
#   -OutDir   where <name>.log and the pictures go (default build\ares; created)
#   -Name     log base name (default: the ROM's file name)
#   -Shots    "seconds:name,..." pictures of the ares window, saved as <name>.png
#
# Rules this script keeps (docs/WORKFLOW.md):
#   * Pictures are of the ares window only. The window renders itself into a
#     bitmap (PrintWindow, PW_RENDERFULLCONTENT), so whatever lies on top of it
#     on the desktop is never captured; a shot is skipped unless the window
#     handle belongs to the ares process started here. Never screenshot the
#     desktop instead.
#   * One ares at a time on this machine: a named mutex makes a second caller
#     wait (several agents may call this script).
#   * ares prints the ROM's ISViewer output on stdout: BENCH rows, asserts and
#     exceptions land in the log. Timings in ares are only indicative.
#   * ares keeps running when its window is not in front. Its "Input > When
#     focus is lost" setting may be Pause (then a run stalls as soon as another
#     window is used, with no error: a "frozen" benchmark); this script
#     overrides it for the run with --setting Input/Defocus=Block and leaves the
#     saved settings alone.
# ares opens a window on the desktop while it runs. A picture can come out
# black when the Vulkan output is not composed into the window's bitmap; the
# log is the evidence that counts.
param(
    [Parameter(Mandatory = $true)][string]$Rom,
    [int]$Seconds = 30,
    [string]$Until = "",
    [string]$OutDir = "build\ares",
    [string]$Name = "",
    [string]$Shots = "",
    [int]$LockWaitMinutes = 45,
    [string[]]$Setting = @()      # more ares settings for this run, "Key=Value" each (e.g. Nintendo64/ExpansionPak=false: a 4 MB console)
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public class AresWin {
  [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Rr, B; }
  [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr h, int attr, out R r, int size);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
# Physical pixels for every window rectangle: PrintWindow renders at the
# window's physical size, so with display scaling a DPI-unaware process sizes
# the bitmap too small and keeps only the top-left of the picture
if (-not [AresWin]::SetProcessDpiAwarenessContext([IntPtr](-4))) { [void][AresWin]::SetProcessDPIAware() }

function Find-Ares {
    $pkg = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages"
    $exe = Get-ChildItem -Path $pkg -Filter ares.exe -Recurse -ErrorAction SilentlyContinue |
           Where-Object { $_.FullName -match "ares-emulator" } | Sort-Object LastWriteTime | Select-Object -Last 1
    if ($exe) { return $exe.FullName }
    $cmd = Get-Command ares.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    throw "ares.exe not found (winget install ares-emulator.ares)"
}

function Save-Window([System.Diagnostics.Process]$p, [string]$romName, [string]$path) {
    $p.Refresh(); $h = $p.MainWindowHandle
    $owner = [uint32]0; [void][AresWin]::GetWindowThreadProcessId($h, [ref]$owner)
    # ares titles its window after the ROM
    if ($h -eq [IntPtr]::Zero -or $owner -ne $p.Id -or
        ($p.MainWindowTitle -notmatch "ares" -and $p.MainWindowTitle -ne $romName)) {
        return "skipped: no ares window (handle $h, title '$($p.MainWindowTitle)')"
    }
    $wr = New-Object AresWin+R; [void][AresWin]::GetWindowRect($h, [ref]$wr)
    $fr = New-Object AresWin+R; [void][AresWin]::DwmGetWindowAttribute($h, 9, [ref]$fr, 16)   # DWMWA_EXTENDED_FRAME_BOUNDS
    $full = New-Object System.Drawing.Bitmap ($wr.Rr - $wr.L), ($wr.B - $wr.T)
    $g = [System.Drawing.Graphics]::FromImage($full); $hdc = $g.GetHdc()
    $ok = [AresWin]::PrintWindow($h, $hdc, 2)                                                 # PW_RENDERFULLCONTENT
    $g.ReleaseHdc($hdc); $g.Dispose()
    if (-not $ok) { $full.Dispose(); return "skipped: PrintWindow failed" }
    # The visible frame (GetWindowRect includes invisible resize borders), kept inside the bitmap
    $cx = [Math]::Max(0, $fr.L - $wr.L); $cy = [Math]::Max(0, $fr.T - $wr.T)
    $cw = [Math]::Min($fr.Rr - $fr.L, $full.Width - $cx); $ch = [Math]::Min($fr.B - $fr.T, $full.Height - $cy)
    if ($cw -le 0 -or $ch -le 0) { $cx = 0; $cy = 0; $cw = $full.Width; $ch = $full.Height }
    $shot = $full.Clone((New-Object System.Drawing.Rectangle $cx, $cy, $cw, $ch), $full.PixelFormat)
    $full.Dispose(); $shot.Save($path); $shot.Dispose()
    return "saved ${cw}x${ch}"
}

$Rom = (Resolve-Path $Rom).Path
$romName = [IO.Path]::GetFileNameWithoutExtension($Rom)
if (-not $Name) { $Name = $romName }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$log = Join-Path $OutDir "$Name.log"
$plan = @()
foreach ($s in ($Shots -split "," | Where-Object { $_ })) {
    $at, $shotName = $s.Split(":"); $plan += [pscustomobject]@{ At = [double]$at; Name = $shotName; Done = $false }
}

$mutex = New-Object System.Threading.Mutex($false, "Global\n64-engine-ares")
$held = $false
try {
    try { $held = $mutex.WaitOne([TimeSpan]::FromMinutes($LockWaitMinutes)) }
    catch [System.Threading.AbandonedMutexException] { $held = $true }     # the previous holder was killed
    if (-not $held) { throw "another ares run held the lock for $LockWaitMinutes minutes" }

    $ares = Find-Ares
    $p = Start-Process -FilePath $ares -ArgumentList ("--setting Input/Defocus=Block " + (($Setting | ForEach-Object { "--setting $_ " }) -join "") + "`"$Rom`"") -WorkingDirectory (Split-Path $ares) `
                       -RedirectStandardOutput $log -RedirectStandardError "$log.err" -PassThru
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $why = "after $Seconds s"
    try {
        while ($sw.Elapsed.TotalSeconds -lt $Seconds) {
            Start-Sleep -Milliseconds 500
            if ($p.HasExited) { $why = "ares exited by itself (code $($p.ExitCode))"; break }
            foreach ($shot in $plan) {
                if (-not $shot.Done -and $sw.Elapsed.TotalSeconds -ge $shot.At) {
                    $shot.Done = $true
                    Write-Output "SHOT $($shot.Name) at $([int]$sw.Elapsed.TotalSeconds) s: $(Save-Window $p $romName (Join-Path $OutDir "$($shot.Name).png"))"
                }
            }
            if ($Until -and (Select-String -Path $log -Pattern $Until -Quiet -ErrorAction SilentlyContinue)) {
                $why = "log matched '$Until' after $([int]$sw.Elapsed.TotalSeconds) s"; break
            }
        }
    } finally {
        if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    }
    Write-Output "ares stopped: $why; log: $log"
    Get-Content $log -ErrorAction SilentlyContinue |
        Select-String "^BENCH,END|ASSERT|assertion|exception|Backtrace|RSP CRASH|VI WARNING" |
        Select-Object -First 20 | ForEach-Object { $_.Line }
} finally {
    if ($held) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
