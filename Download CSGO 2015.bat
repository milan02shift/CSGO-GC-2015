<# :
@echo off
title CS:GO 2015 - download
rem ==================================================================
rem  This file is BAT + PowerShell in one.
rem  The top part is run by cmd, everything below is PowerShell code.
rem  Right click -> Edit = shows all the code.
rem ==================================================================
set "CSGO2015_BAT=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command "iex ([IO.File]::ReadAllText($env:CSGO2015_BAT))"
echo.
pause
exit /b
#>

# ========================= SETTINGS (can be changed) ==========================
$AppId      = 730
$Depots     = @(
    @{ Depot = 731; Manifest = '899345656560393047'  },   # game content (maps, models, sounds...)
    @{ Depot = 732; Manifest = '1269160134356424675' }    # Windows files (csgo.exe, bin\)
)
$FolderName = 'Counter-Strike Global Offensive 2015'      # goes into <Steam>\steamapps\common\
# =============================================================================

function Say([string]$t, [string]$c = 'Gray') { Write-Host $t -ForegroundColor $c }

# Reads the Steam log even while Steam keeps it open
function Read-Log([string]$f) {
    if (-not (Test-Path -LiteralPath $f)) { return @() }
    $fs = [IO.File]::Open($f, 'Open', 'Read', 'ReadWrite, Delete')
    try { (New-Object IO.StreamReader($fs)).ReadToEnd() -split "`r?`n" } finally { $fs.Dispose() }
}

# ---- 1. Find where Steam is installed (C:, D:, anywhere) ----
$steam = $null
foreach ($key in 'HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam', 'HKLM:\SOFTWARE\Valve\Steam') {
    $p = Get-ItemProperty $key -ErrorAction SilentlyContinue
    if (-not $p) { continue }
    foreach ($v in @($p.SteamPath, $p.InstallPath)) {
        if ($v -and (Test-Path -LiteralPath (Join-Path $v 'steam.exe'))) { $steam = [IO.Path]::GetFullPath($v); break }
    }
    if ($steam) { break }
}
if (-not $steam) { Say 'Steam was not found on this computer.' Red; exit 1 }

$target     = Join-Path $steam "steamapps\common\$FolderName"
$contentDir = Join-Path $steam "steamapps\content\app_$AppId"
$logs       = @((Join-Path $steam 'logs\console_log.previous.txt'), (Join-Path $steam 'logs\console_log.txt'))

Say ''
Say "Steam:      $steam"
Say "Target:     $target"
Say ''
if (Test-Path -LiteralPath $target) {
    Say 'That folder already exists.' Yellow
    if ((Read-Host 'Overwrite the files in it? (Y/N)') -notmatch '^[yY]') { Say 'Cancelled.'; exit 0 }
}

# ---- 2. Steam console + commands (via clipboard, Ctrl+V) ----
$start = Get-Date -Format 'yyyy-MM-dd HH:mm:ss'
Start-Process 'steam://open/console'
Start-Sleep -Seconds 3

# Did Steam accept the command? Steam writes "Downloading depot N" into its log.
function Started($depot) {
    foreach ($f in $logs) {
        foreach ($line in (Read-Log $f)) {
            if ($line -match "^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)\] (Downloading depot $depot |Depot download complete .*depot_$depot`")" -and $Matches[1] -ge $start) { return $true }
        }
    }
    return $false
}

function Wait-Started($depot) {
    Write-Host -NoNewline '  checking if Steam started it'
    for ($i = 0; $i -lt 30; $i++) {
        Start-Sleep -Seconds 1; Write-Host -NoNewline '.'
        if (Started $depot) { Write-Host ''; return $true }
    }
    Write-Host ''; return $false
}

# Windows functions: bring Steam to front, click its console input box, press keys
Add-Type @'
using System; using System.Runtime.InteropServices;
public class SteamWin {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, uint d, UIntPtr e);
    [DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
    public static void Key(byte k, bool up) { keybd_event(k, 0, up ? 2u : 0u, UIntPtr.Zero); }
    public static void Click() { mouse_event(2, 0, 0, 0, UIntPtr.Zero); mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
}
'@
[SteamWin]::SetProcessDPIAware() | Out-Null

# Types the command into the Steam console by itself. Returns $false if Steam could not be brought to front.
function Send-ToSteam([string]$cmd) {
    Start-Process 'steam://open/console'; Start-Sleep -Milliseconds 1500
    $p = Get-Process steamwebhelper -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 -and $_.MainWindowTitle -eq 'Steam' } | Select-Object -First 1
    if (-not $p) { return $false }
    $h = $p.MainWindowHandle
    if ([SteamWin]::IsIconic($h)) { [SteamWin]::ShowWindow($h, 9) | Out-Null }
    (New-Object -ComObject WScript.Shell).AppActivate($p.Id) | Out-Null
    [SteamWin]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 500
    if ([SteamWin]::GetForegroundWindow() -ne $h) { return $false }     # never type into another window
    $r = New-Object SteamWin+RECT; [SteamWin]::GetWindowRect($h, [ref]$r) | Out-Null
    $scale = [SteamWin]::GetDpiForWindow($h) / 96.0; if ($scale -le 0) { $scale = 1 }
    [SteamWin]::SetCursorPos([int]($r.L + ($r.R - $r.L) * 0.3), [int]($r.B - 80 * $scale)) | Out-Null   # console input box
    Start-Sleep -Milliseconds 200; [SteamWin]::Click(); Start-Sleep -Milliseconds 300
    if ([SteamWin]::GetForegroundWindow() -ne $h) { return $false }
    Set-Clipboard -Value $cmd
    [SteamWin]::Key(0x11, $false); [SteamWin]::Key(0x56, $false); [SteamWin]::Key(0x56, $true); [SteamWin]::Key(0x11, $true)   # Ctrl+V
    Start-Sleep -Milliseconds 200
    [SteamWin]::Key(0x0D, $false); [SteamWin]::Key(0x0D, $true)                                                                 # Enter
    return $true
}

foreach ($d in $Depots) {
    $cmd = "download_depot $AppId $($d.Depot) $($d.Manifest)"
    Say ''
    Say "Sending to Steam console:  $cmd" Yellow
    if ((Send-ToSteam $cmd) -and (Wait-Started $d.Depot)) { Say "  OK - Steam is downloading depot $($d.Depot)." Green; continue }

    # automatic did not work -> by hand
    while ($true) {
        Set-Clipboard -Value $cmd
        Say ''
        Say "COPIED:  $cmd" Yellow
        Say 'Go to the STEAM window (tab CONSOLE), click the dark input bar at the bottom,'
        Say 'press Ctrl+V, then Enter. Do NOT paste it in this black window.'
        $in = Read-Host 'When done, press Enter HERE'
        if ($in -match 'download_depot') { Say '  You pasted it in THIS black window - it must go into the STEAM window.' Red; continue }
        if (Wait-Started $d.Depot) { Say "  OK - Steam is downloading depot $($d.Depot)." Green; break }
        Say '  Steam did NOT start this download (command did not reach the Steam console). Try again.' Red
    }
}
Start-Process 'steam://open/console'

# ---- 3. Wait until Steam finishes both downloads (reads the Steam log) ----
Say ''
Say 'Waiting for Steam to download everything (can take long, do not close this window)...' Cyan
$done = @{}
while ($done.Count -lt $Depots.Count) {
    foreach ($f in $logs) {
        foreach ($line in (Read-Log $f)) {
            if ($line -notmatch '^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)\] Depot download (complete|failed)(.*)$') { continue }
            if ($Matches[1] -lt $start) { continue }          # old line from an earlier download
            $kind = $Matches[2]; $rest = $Matches[3]
            if ($kind -eq 'failed') { Write-Host ''; Say "STEAM ERROR: $line" Red; exit 1 }
            if ($rest -match '"([^"]+)"\s*\(manifest (\d+)\)') {
                $path = $Matches[1]; $man = $Matches[2]
                foreach ($d in $Depots) {
                    if ($d.Manifest -eq $man -and -not $done.ContainsKey($d.Depot)) {
                        $done[$d.Depot] = $path
                        Write-Host ''; Say "Depot $($d.Depot) finished: $path" Green
                    }
                }
            }
        }
    }
    if ($done.Count -lt $Depots.Count) {
        $sum = (Get-ChildItem -LiteralPath $contentDir -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum
        Write-Host -NoNewline ("`r  downloaded: {0:N2} GB   ({1}/{2} done)   " -f ($sum / 1GB), $done.Count, $Depots.Count)
        Start-Sleep -Seconds 10
    }
}

# ---- 4. Merge both depots into one folder ----
Say ''
Say "Merging into: $target" Cyan
foreach ($d in $Depots) {
    $src = $done[$d.Depot]
    if (-not (Test-Path -LiteralPath $target)) {
        try { Move-Item -LiteralPath $src -Destination $target -ErrorAction Stop; Say "  depot $($d.Depot) moved"; continue } catch { }
    }
    robocopy $src $target /E /MOVE /R:2 /W:2 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { Say "  ERROR while copying depot $($d.Depot) (robocopy $LASTEXITCODE)" Red; exit 1 }
    Say "  depot $($d.Depot) moved"
}
if ((Test-Path -LiteralPath $contentDir) -and -not (Get-ChildItem -LiteralPath $contentDir -Force)) { Remove-Item -LiteralPath $contentDir }

# steam_appid.txt (so csgo.exe runs outside the Steam library too)
$appidFile = Join-Path $target 'steam_appid.txt'
if (-not (Test-Path -LiteralPath $appidFile)) { [IO.File]::WriteAllText($appidFile, "$AppId") }

# ---- 5. Sound fix (crackling) ----
# Newer CS:GO saved snd_mixahead "0.025" in <Steam>\userdata\<id>\730\local\cfg\config.cfg.
# That works in the new game (sound mixed on its own thread), but the 2015 game mixes sound
# on the main thread -> with 0.025 the sound crackles on every small lag. 2015 default = 0.1.
# config.cfg is executed AFTER autoexec.cfg and launch options, so the file itself must change.
Say ''
Say 'Sound fix (snd_mixahead)...' Cyan
$latin1 = [Text.Encoding]::GetEncoding(28591)
foreach ($cfg in Get-ChildItem -LiteralPath (Join-Path $steam 'userdata') -Directory -ErrorAction SilentlyContinue | ForEach-Object { Join-Path $_.FullName '730\local\cfg\config.cfg' }) {
    if (-not (Test-Path -LiteralPath $cfg)) { continue }
    $text = $latin1.GetString([IO.File]::ReadAllBytes($cfg))
    $m = [regex]::Match($text, '(?m)^(snd_mixahead\s+")([0-9.]*)(")')
    if (-not $m.Success) { continue }
    $val = 0.0
    if ([double]::TryParse($m.Groups[2].Value, [Globalization.NumberStyles]::Float, [Globalization.CultureInfo]::InvariantCulture, [ref]$val) -and $val -ge 0.05) { continue }
    $text = $text.Substring(0, $m.Groups[2].Index) + '0.1' + $text.Substring($m.Groups[2].Index + $m.Groups[2].Length)
    [IO.File]::WriteAllBytes($cfg, $latin1.GetBytes($text))
    Say "  $cfg : snd_mixahead $($m.Groups[2].Value) -> 0.1" Green
}

Say ''
Say "DONE: $target" Green
Say 'You can copy that folder anywhere you want.'
Start-Process explorer.exe -ArgumentList "`"$target`""
