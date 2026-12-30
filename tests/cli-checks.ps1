# Command-line checks for kokodir.exe. Uses a private copy of the exe in a temp folder (with its
# own kokodir.ini and Bookmarks), so your real settings are never touched. Each check opens a
# Kokodir window until it shows what the check reads, and closes it again.
#
#   powershell -File tests\cli-checks.ps1 -Exe build\kokodir.exe
param([Parameter(Mandatory)][string]$Exe)
. "$PSScriptRoot\check.ps1"

Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public class KokodirHelp {
  delegate bool EnumProc(IntPtr h, IntPtr p);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr p);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  // A number a control of the window gives: how many tabs the tab bar (105) has, how wide a column of the list (108) is.
  public static int Ask(IntPtr window, int id, uint message, int which) {
    return SendMessage(GetDlgItem(window, id), message, new IntPtr(which), IntPtr.Zero).ToInt32();
  }
  // Whether a control gives anything back, a handle or a pointer, that a 32-bit number wouldn't hold.
  public static bool Has(IntPtr window, int id, uint message, int which) {
    return SendMessage(GetDlgItem(window, id), message, new IntPtr(which), IntPtr.Zero) != IntPtr.Zero;
  }
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetDlgItemText(IntPtr h, int id, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, StringBuilder l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
  // What a control of the window says, and what to say instead: the notes (111) or the address bar (103). By WM_GETTEXT
  // and WM_SETTEXT: GetDlgItemText and SetDlgItemText don't reach into another program's edit box.
  public static string ItemText(IntPtr window, int id) {
    var s = new StringBuilder(8192); SendMessage(GetDlgItem(window, id), 0x000D, new IntPtr(s.Capacity), s); return s.ToString();
  }
  public static void SetItemText(IntPtr window, int id, string text) { SendMessage(GetDlgItem(window, id), 0x000C, IntPtr.Zero, text); }
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] struct STARTUPINFO { public int cb; public string lpReserved, lpDesktop, lpTitle; public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags; public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError; }
  [StructLayout(LayoutKind.Sequential)] struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
  [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] static extern bool CreateProcess(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [StructLayout(LayoutKind.Sequential)] struct RECT { public int Left, Top, Right, Bottom; }
  [StructLayout(LayoutKind.Sequential)] struct GUITHREADINFO { public int cbSize, flags; public IntPtr hwndActive, hwndFocus, hwndCapture, hwndMenuOwner, hwndMoveSize, hwndCaret; public RECT rcCaret; }
  [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread, ref GUITHREADINFO info);
  // Whether a window has made itself the active one, or is in front. Its own thread says so, whether or not Windows
  // would let it come to the front at this moment.
  public static bool Active(IntPtr h) {
    uint pid; var info = new GUITHREADINFO(); info.cbSize = Marshal.SizeOf(info);
    GetGUIThreadInfo(GetWindowThreadProcessId(h, out pid), ref info);
    return info.hwndActive == h || GetForegroundWindow() == h;
  }
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
  [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr h, uint flags);
  [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
  public static int LeftEdge() {   // of all monitors, in physical pixels
    IntPtr old = SetThreadDpiAwarenessContext((IntPtr)(-4));
    try { return GetSystemMetrics(76); } finally { SetThreadDpiAwarenessContext(old); }   // SM_XVIRTUALSCREEN
  }
  public static bool OnScreen(IntPtr h) { return MonitorFromWindow(h, 0) != IntPtr.Zero; }   // MONITOR_DEFAULTTONULL
  // Runs a command line. flags 8 (DETACHED_PROCESS): no console, so what starts has no terminal in reach, as from a
  // shortcut. show 4 (SW_SHOWNOACTIVATE): a window that takes no focus, so the checks never pull the keyboard away
  // from whoever is typing (7.3). Returns the process id, 0 when it didn't start.
  public static int Start(string cmd, uint flags, short show) { return Start(cmd, flags, show, 0, 0, 0, 0); }
  // The same with a place and size for its window (w > 0), as Open in new window gives one (5.8).
  public static int Start(string cmd, uint flags, short show, int x, int y, int w, int h) {
    var si = new STARTUPINFO(); si.cb = Marshal.SizeOf(si); PROCESS_INFORMATION pi;
    if (show != 0) { si.dwFlags = 1; si.wShowWindow = show; }   // STARTF_USESHOWWINDOW
    if (w > 0) { si.dwFlags |= 6; si.dwX = x; si.dwY = y; si.dwXSize = w; si.dwYSize = h; }   // _USESIZE, _USEPOSITION
    if (!CreateProcess(null, new StringBuilder(cmd), IntPtr.Zero, IntPtr.Zero, false, flags, IntPtr.Zero, null, ref si, out pi)) return 0;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return pi.dwProcessId;
  }
  [StructLayout(LayoutKind.Sequential)] struct POINT { public int X, Y; }
  [DllImport("user32.dll")] static extern IntPtr MonitorFromPoint(POINT pt, uint flags);
  [DllImport("shcore.dll")] static extern int GetDpiForMonitor(IntPtr monitor, int type, out uint dpiX, out uint dpiY);
  // Where a window is, and px pixels at 100% at the scaling of the monitor at (x, y), in the screen's own pixels: as a
  // program that follows each monitor's scaling sees them, as Kokodir does (not scaled down for this one).
  public static string Place(IntPtr h) {
    IntPtr old = SetThreadDpiAwarenessContext(new IntPtr(-4));   // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    RECT r; GetWindowRect(h, out r);
    SetThreadDpiAwarenessContext(old);
    return r.Left + "," + r.Top + "," + r.Right + "," + r.Bottom;
  }
  public static int Scaled(int px, int x, int y) {
    IntPtr old = SetThreadDpiAwarenessContext(new IntPtr(-4));
    var at = new POINT(); at.X = x; at.Y = y;
    uint dpiX, dpiY;
    GetDpiForMonitor(MonitorFromPoint(at, 2), 0, out dpiX, out dpiY);   // MONITOR_DEFAULTTONEAREST, MDT_EFFECTIVE_DPI
    SetThreadDpiAwarenessContext(old);
    return (int)(px * dpiX / 96);
  }
  // A message box's text (its static control, id 0xFFFF), and its title.
  public static string Text(IntPtr box) { var s = new StringBuilder(8192); GetDlgItemText(box, 0xFFFF, s, s.Capacity); return s.ToString(); }
  public static string Title(IntPtr box) { var s = new StringBuilder(256); GetWindowText(box, s, s.Capacity); return s.ToString(); }
  // The message box (help text) shown by the given process, if any.
  public static IntPtr Dialog(uint pid) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, p) => {
      uint owner; GetWindowThreadProcessId(h, out owner);
      var c = new StringBuilder(64); GetClassName(h, c, 64);
      if (owner == pid && IsWindowVisible(h) && c.ToString() == "#32770") found = h;
      return true;
    }, IntPtr.Zero);
    return found;
  }
  [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, uint pid);
  [DllImport("kernel32.dll")] static extern IntPtr VirtualAllocEx(IntPtr p, IntPtr at, IntPtr size, uint type, uint protect);
  [DllImport("kernel32.dll")] static extern bool VirtualFreeEx(IntPtr p, IntPtr at, IntPtr size, uint type);
  [DllImport("kernel32.dll")] static extern bool WriteProcessMemory(IntPtr p, IntPtr at, byte[] b, IntPtr n, out IntPtr done);
  [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr p, IntPtr at, byte[] b, IntPtr n, out IntPtr done);
  // Sends a control a message whose lParam points to the bytes given, copied into the window's own process (a pointer
  // means nothing in another one), and gives them back as the control left them.
  static byte[] AskWithBuffer(IntPtr control, uint message, int which, byte[] data) {
    uint pid; GetWindowThreadProcessId(control, out pid);
    IntPtr p = OpenProcess(0x38, false, pid);   // PROCESS_VM_OPERATION, _VM_READ, _VM_WRITE
    IntPtr at = VirtualAllocEx(p, IntPtr.Zero, new IntPtr(data.Length), 0x3000, 4);   // MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE
    if (at != IntPtr.Zero) {
      IntPtr n;
      WriteProcessMemory(p, at, data, new IntPtr(data.Length), out n);
      SendMessage(control, message, new IntPtr(which), at);
      ReadProcessMemory(p, at, data, new IntPtr(data.Length), out n);
      VirtualFreeEx(p, at, IntPtr.Zero, 0x8000);   // MEM_RELEASE
    }
    CloseHandle(p);
    return data;
  }
  // Which column of the list (108) has the sort arrow, and which way ("3 down"): its header's items' format.
  public static string SortArrow(IntPtr window) {
    IntPtr header = SendMessage(GetDlgItem(window, 108), 0x101F, IntPtr.Zero, IntPtr.Zero);   // LVM_GETHEADER
    for (int i = 0; i < 4; i++) {
      var item = new byte[80]; item[0] = 4;   // an HDITEMW asking for HDI_FORMAT
      int fmt = BitConverter.ToInt32(AskWithBuffer(header, 0x120B, i, item), 28);   // HDM_GETITEMW; fmt on 64 bits
      if ((fmt & 0x400) != 0) return i + " up";     // HDF_SORTUP
      if ((fmt & 0x200) != 0) return i + " down";   // HDF_SORTDOWN
    }
    return "none";
  }
  // What a part of the status bar (109) says: the counts (0), or a message (1). SB_GETTEXTW.
  public static string StatusText(IntPtr window, int part) {
    byte[] text = AskWithBuffer(GetDlgItem(window, 109), 0x40D, part, new byte[8192]);
    return Encoding.Unicode.GetString(text).Split('\0')[0];
  }
}
'@

# A copy an earlier run left open keeps its exe in use. One that run started, from this folder, is ended first (Ctrl+C
# stops a run before it closes its copies); if the folder can't be cleared all the same, stop, rather than check that
# old exe in place of -Exe.
$dir = Join-Path $env:TEMP 'kokodir-cli-checks'
$tempWas = $env:TEMP, $env:TMP
Get-CimInstance Win32_Process -Filter "Name like 'kokodir%'" |
  Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith("$dir\", 'OrdinalIgnoreCase') } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
try {
  if (Test-Path $dir) { Remove-Item -LiteralPath $dir -Recurse -Force -ErrorAction Stop }
  New-Item -ItemType Directory $dir -ErrorAction Stop | Out-Null
  Copy-Item $Exe $dir -ErrorAction Stop
} catch { "can't set up ${dir}: $($_.Exception.Message) (a copy from an earlier run still open?)"; exit 1 }
$copy = Join-Path $dir (Split-Path $Exe -Leaf)
# The copies' own temp folder: a crash or hang they log (4.10) goes there, not into your crash log, and fails a check.
$temp = Join-Path $dir 'temp'
New-Item -ItemType Directory $temp | Out-Null
$env:TEMP = $temp; $env:TMP = $temp
function WaitFor([scriptblock]$what, [int]$ms) {   # asks every 50 ms until $what gives something, for $ms at most
  $clock = [Diagnostics.Stopwatch]::StartNew()   # not the time of day, which a clock change moves
  while ($true) {
    $got = & $what
    if ($got -or $clock.ElapsedMilliseconds -ge $ms) { return $got }
    Start-Sleep -Milliseconds 50
  }
}
function Box($p) {   # the message box a process shows, or nothing
  $box = [KokodirHelp]::Dialog([uint32]$p.Id)
  if ($box -ne [IntPtr]::Zero) { $box }
}
function CloseBox($p) {   # waits for the process's message box, closes it, and gives what it said
  $box = WaitFor { Box $p } 5000
  if (-not $box) { return @{ Shown = $false; Text = ''; Title = '' } }
  $r = @{ Shown = $true; Text = [KokodirHelp]::Text($box); Title = [KokodirHelp]::Title($box) }
  [void][KokodirHelp]::PostMessage($box, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)   # WM_CLOSE
  [void](WaitFor { -not (Box $p) } 2000)
  $r
}
function StartQuiet([string]$exe, [string[]]$argList, [int[]]$place = @(0, 0, 0, 0)) {   # a window that takes no focus
  $id = [KokodirHelp]::Start("`"$exe`" $($argList -join ' ')", 0, 4, $place[0], $place[1], $place[2], $place[3])
  $p = if ($id) { Get-Process -Id $id -ErrorAction SilentlyContinue }
  if ($p) { [void]$p.Handle }   # opened while it runs, so that its exit code can be read after it ends
  $p
}
# Closes a copy's window, looked for afresh: it may have come up since it was last asked about. A copy that still
# doesn't go is ended and counts as a failed check: left open, it holds the exe against every check after it. One that
# ends with an exit code other than 0 crashed (its crash log is checked at the end), which fails a check too.
function CloseIt($p) {
  $p.Refresh()
  if (-not $p.HasExited) {
    [void]$p.CloseMainWindow()
    if (-not $p.WaitForExit(5000)) {
      $p.Kill(); [void]$p.WaitForExit(5000)
      Write-Host 'FAIL  a window did not close when asked, and was ended'; $script:failures++
      return
    }
  }
  if ($p.ExitCode -ne 0) { Write-Host "FAIL  a window ended with exit code $($p.ExitCode)"; $script:failures++ }
}
# Starts the copy on one folder, with a place and size if given, and waits until its window shows it.
function StartOnPublic([int[]]$place = @(0, 0, 0, 0)) {
  $p = StartQuiet $copy '--tab=C:\Users\Public' $place
  [void](WaitFor { $p.Refresh(); $p.HasExited -or $p.MainWindowTitle -eq 'Public' } 5000)
  $p
}
function PlaceAfterStart([int[]]$place = @(0, 0, 0, 0)) {   # where that window is, and closes it
  $p = StartOnPublic $place
  $at = if ($p.HasExited) { 'none: it stopped' } else { [KokodirHelp]::Place($p.MainWindowHandle) }
  CloseIt $p
  $at
}
# Starts the copy and waits until its window shows $title, and for a focus check $settle ms more (time to take the
# focus, if it would), then reads its title and whether it took the focus, and closes it.
function TitleAfterStart([string[]]$argList, [string]$title, [int]$settle = 0) {
  $p = StartQuiet $copy $argList
  if ($p) { [void](WaitFor { $p.Refresh(); $p.HasExited -or $p.MainWindowTitle -eq $title } 5000) }
  if ($settle) { Start-Sleep -Milliseconds $settle }
  if (-not $p -or $p.HasExited) { return @{ Title = ''; Focused = $false; Tabs = 0 } }   # it stopped by itself (the crash log says why)
  $p.Refresh()
  $r = @{ Title = $p.MainWindowTitle; Focused = [KokodirHelp]::GetForegroundWindow() -eq $p.MainWindowHandle
          Tabs = [KokodirHelp]::Ask($p.MainWindowHandle, 105, 0x1304, 0) }   # TCM_GETITEMCOUNT
  CloseIt $p
  $r
}
function HelpOutput([string]$arg) {   # runs the copy with its output going to a pipe, as in "kokodir -h | more"
  $si = New-Object Diagnostics.ProcessStartInfo $copy, $arg
  $si.UseShellExecute = $false; $si.RedirectStandardOutput = $true; $si.StandardOutputEncoding = [Text.Encoding]::UTF8
  $p = [Diagnostics.Process]::Start($si)
  $read = $p.StandardOutput.ReadToEndAsync()   # read meanwhile: a copy that hangs fails the check, not the whole run
  if (-not $p.WaitForExit(10000)) {
    $p.Kill(); [void]$p.WaitForExit(5000)
    Write-Host "FAIL  kokodir $arg did not end within 10 s, and was ended"; $script:failures++
  }
  $text = if ($read.Wait(5000)) { $read.Result } else { '' }
  @{ Text = $text; Code = $(if ($p.HasExited) { $p.ExitCode } else { 'none: still running' }) }
}
function HelpBox([string]$arg) {   # starts the copy as a shortcut would, with no terminal to print in; closes its box
  [void][KokodirHelp]::Start("cmd.exe /c start `"`" `"$copy`" $arg", 8, 0)   # a cmd with no console starts it
  $name = [IO.Path]::GetFileNameWithoutExtension($copy)
  $p = WaitFor { Get-Process -Name $name -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $copy } | Select-Object -First 1 } 5000
  if (-not $p) { return @{ Shown = $false; Code = 'none: it did not run' } }
  [void]$p.Handle   # opened while it runs, so that its exit code can be read after it ends
  $r = CloseBox $p
  if (-not $p.WaitForExit(5000)) {   # left running, it would hold the exe and its folder against the next run
    $p.Kill(); [void]$p.WaitForExit(5000)
    return $r + @{ Code = 'none: it did not end, and was ended' }
  }
  $r + @{ Code = $p.ExitCode }
}

# Work started in the window goes on after it closes (4.9). A typed command is looked up on a worker, here along a PATH
# whose first folder is on a server that never answers, so the lookup waits for Windows to give up on it, 10 s or more.
# The window goes at once; the process stays until that worker is done, then ends with exit code 0. Posted to the
# address bar (control 103) as a key press would arrive, and the close right after it: nothing global. Typed once the
# list (108) shows the folder's rows: a name typed while the window's first read is still out waits for that read
# (5.3), and the close drops it, so the process goes at once. So it went on GitHub's ARM machine, which reads Public
# slower than a PC. The server is picked at random, out of those the self-test doesn't ask: for half a minute after
# Windows gives up on one, it answers for that one at once, and a run of these checks just before would have it so.
# Begun first, with a copy of its own (its own settings and notes beside it), and judged last: the checks between run
# while it waits on that server.
$lateDir = Join-Path $dir 'late'
New-Item -ItemType Directory $lateDir | Out-Null
Copy-Item $Exe $lateDir
$savedPath = $env:PATH
$env:PATH = "\\192.0.2.$(Get-Random -Minimum 100 -Maximum 255)\share;" + $env:PATH
$late = StartQuiet (Join-Path $lateDir (Split-Path $Exe -Leaf)) '--tab=C:\Users\Public'
$env:PATH = $savedPath
[void](WaitFor { $late.Refresh(); $late.HasExited -or $late.MainWindowTitle -eq 'Public' } 5000)
$lateWindow = $late.MainWindowHandle
$rows = 0
if (-not $late.HasExited) {
  $rows = WaitFor { [KokodirHelp]::Ask($lateWindow, 108, 0x1004, 0) } 10000   # LVM_GETITEMCOUNT
  [KokodirHelp]::SetItemText($lateWindow, 103, 'kokodir-no-such-program')
  [void][KokodirHelp]::PostMessage([KokodirHelp]::GetDlgItem($lateWindow, 103), 0x0100, [IntPtr]0x0D, [IntPtr]::Zero)   # WM_KEYDOWN, VK_RETURN
  [void]$late.CloseMainWindow()
}
$gone = WaitFor { -not [KokodirHelp]::IsWindowVisible($lateWindow) } 3000
$afterWindow = [Diagnostics.Stopwatch]::StartNew()
# A process that doesn't wait for its worker ends within that second.
$stayed = -not (WaitFor { $late.Refresh(); $late.HasExited } 1000)

$r = TitleAfterStart @('--tab=C:\Users\Public', '-t="c:\users\public"') 'Public' 500
Check ($r.Title -eq 'Public' -and $r.Tabs -eq 1) `
  "the same folder given twice (--tab=, then -t= with quotes) opens one tab: '$($r.Title)', $($r.Tabs) tab(s)"
Check (-not $r.Focused) 'started by a script that asks for no focus (SW_SHOWNOACTIVATE), the window takes none'
$ini = Join-Path $dir 'kokodir.ini'
Check ((Test-Path $ini) -and -not (Select-String -Path $ini -Pattern ':\\' -Quiet)) 'kokodir.ini holds no paths (saved tabs are shortcuts in Bookmarks)'
Check (Test-Path (Join-Path $dir 'Bookmarks') -PathType Container) 'a Bookmarks folder is created next to the exe'
$homeName = Split-Path ([Environment]::GetFolderPath('UserProfile')) -Leaf
$r = TitleAfterStart @() $homeName
Check ($r.Title -eq $homeName) "no folders opens the home folder$(if ($r.Title -ne $homeName) { ": '$($r.Title)'" })"   # the name stays out of a log that passes
$r = TitleAfterStart @("`"$env:WINDIR\win.ini`"") 'Windows'
Check ($r.Title -eq 'Windows') "a file opens its folder, as explorer /select, does: '$($r.Title)'"
$r = HelpOutput '--help'   # the switch F1's help names (-h and -? are the same: unit tests)
Check ($r.Code -eq 0 -and $r.Text -match '^Kokodir \d' -and $r.Text -match 'Usage: kokodir \[options\]' -and $r.Text -match '--tab="folder path"') `
  "--help writes the command-line help where its output goes (a pipe here) and exits with 0 (exit code $($r.Code))"
$wide = @($r.Text -split "`r?`n" | Where-Object { $_.Length -gt 72 })
Check ($r.Text -and -not $wide) "the command-line help keeps to 72 columns (5.10)$(if ($wide) { ": '$($wide[0])'" })"
$r = HelpOutput '-x'
Check ($r.Code -eq 1 -and $r.Text.StartsWith('Unknown option: -x') -and $r.Text -match 'Usage: kokodir') `
  "-x writes the error, then the help, and exits with 1 (exit code $($r.Code))"
$r = HelpOutput '--selftest'   # only kokodir-test.exe has the self-test (5.10)
Check ($r.Code -eq 1 -and $r.Text.StartsWith('Unknown option: --selftest')) `
  "the exe users get refuses --selftest as an unknown option (exit code $($r.Code))"
# F1 in the window: posted to the file list as a key press would arrive (nothing global), then the box is closed.
$p = StartOnPublic
[void][KokodirHelp]::PostMessage([KokodirHelp]::GetDlgItem($p.MainWindowHandle, 108), 0x0100, [IntPtr]0x70, [IntPtr]::Zero)   # WM_KEYDOWN, VK_F1
$r = CloseBox $p
CloseIt $p
Check ($r.Text.StartsWith('Navigation') -and $r.Text -match 'Refresh: F5' -and $r.Text -match 'type kokodir --help') `
  "F1 in the window shows the keys and points to kokodir --help (shown: $($r.Shown))"
# The notes' Commands and codes, as its menu item sends it (WM_COMMAND 204, kNotesHelp): how to run a line, the codes.
$p = StartOnPublic
[void][KokodirHelp]::PostMessage($p.MainWindowHandle, 0x0111, [IntPtr]204, [IntPtr]::Zero)   # WM_COMMAND
$r = CloseBox $p
CloseIt $p
Check ($r.Text.StartsWith('Run a line') -and $r.Text -match '%e' -and $r.Text -match 'kokodir-tools') `
  "the notes' Commands and codes tells how to run a line, the codes and where tools go (shown: $($r.Shown))"
$r = HelpBox '-x'
Check ($r.Shown -and $r.Code -eq 1 -and $r.Text.StartsWith('Unknown option: -x') -and $r.Title -match '^Kokodir \d') `
  "with no terminal (as from a shortcut), -x shows the error and help in a box and exits with 1 (shown: $($r.Shown), exit code $($r.Code))"
# The window shows up well under a second after the start (4.7), twice that allowed, as the self-test's speed steps
# allow (a busy PC is slower). Not this copy's first start: a virus scanner reads a new exe first.
$clock = [Diagnostics.Stopwatch]::StartNew()
$p = StartQuiet $copy '--tab=C:\Users\Public'
# One that stops instead shows no window: that is no time.
$shownMs = WaitFor { $p.Refresh(); if ($p.HasExited) { 'none: it stopped' } elseif ($p.MainWindowHandle -ne [IntPtr]::Zero) { $clock.ElapsedMilliseconds } } 5000
CloseIt $p
$took = if ($shownMs -is [long]) { "$shownMs ms" } else { "$shownMs" }
Check ($shownMs -is [long] -and $shownMs -lt 2000) "its window shows up within 2 s of the start, twice the 1 s it should take ($took)"
# A damaged kokodir.ini: a number far off any screen gives the default (x + width must not overflow and stop it), 0
# for X, and the rest is taken as saved. A column width below zero, or of zero (what a window closed in icons once
# saved), gives that column's default too (5.11): the Name column (the list's first, control 108) is 320 wide at
# 100%, the date's 150, give or take a pixel of rounding.
$dw = [KokodirHelp]::Scaled(820, 0, 0); $dh = [KokodirHelp]::Scaled(540, 0, 0)
Set-Content -Path $ini -Value "[Window]`r`nX=2147483000`r`nWidth=$dw`r`nHeight=$dh`r`nColumn0=-1`r`nColumn1=0"
$p = StartOnPublic
$place = if ($p.HasExited) { 'none: it stopped' } else { [KokodirHelp]::Place($p.MainWindowHandle) }
$name = if ($p.HasExited) { -1 } else { [KokodirHelp]::Ask($p.MainWindowHandle, 108, 0x101D, 0) }   # LVM_GETCOLUMNWIDTH
$date = if ($p.HasExited) { -1 } else { [KokodirHelp]::Ask($p.MainWindowHandle, 108, 0x101D, 1) }
CloseIt $p
Check ($place -eq "0,0,$dw,$dh") "a damaged kokodir.ini (X=2147483000) falls back to 0 for X and keeps the rest (at $place)"
$defaults = [Math]::Abs($name - [KokodirHelp]::Scaled(320, 0, 0)) -le 1 -and
            [Math]::Abs($date - [KokodirHelp]::Scaled(150, 0, 0)) -le 1
Check $defaults ("a column width below zero or of zero in kokodir.ini (Column0=-1, Column1=0) gives the column's " +
  "default (Name $name, Date $date wide)")
# A saved width far over any screen: Windows cuts it, and the place it was saved with is then off every monitor.
Set-Content -Path $ini -Value "[Window]`r`nX=-50000`r`nWidth=100000`r`nHeight=$dh"
$p = StartOnPublic
$seen = -not $p.HasExited -and [KokodirHelp]::OnScreen($p.MainWindowHandle)
$place = if ($p.HasExited) { 'none: it stopped' } else { [KokodirHelp]::Place($p.MainWindowHandle) }
CloseIt $p
Check $seen "with X=-50000 and Width=100000 in a damaged kokodir.ini, the window still opens on a monitor (at $place)"
# At the shared edge of a monitor that is gone, only the invisible frame of the window lies on the one that is left.
$edge = [KokodirHelp]::LeftEdge()
$frameX = $edge - $dw + [KokodirHelp]::Scaled(7, 0, 0)
Set-Content -Path $ini -Value "[Window]`r`nX=$frameX`r`nY=100`r`nWidth=$dw`r`nHeight=$dh"
$place = PlaceAfterStart
Check ($place -match '^-?\d+,' -and [int]$place.Split(',')[2] -gt $edge + 100) `
  "a saved place with only the window's invisible frame on a monitor counts as on none (X=${frameX}: at $place)"
# Started with a place and size, as Open in new window starts one (5.8): there, not at the place saved.
Set-Content -Path $ini -Value "[Window]`r`nX=300`r`nY=200`r`nWidth=600`r`nHeight=400"
$w = [KokodirHelp]::Scaled(600, 100, 80); $h = [KokodirHelp]::Scaled(400, 100, 80)   # over its least size, 520 by 320
$place = PlaceAfterStart @(100, 80, $w, $h)
Check ($place -eq "100,80,$(100 + $w),$(80 + $h)") `
  "started with a place and size, it opens there, not at the saved place (at $place)"

# Started with no place, it opens at the place saved in kokodir.ini (5.11), made there directly so a monitor of other
# scaling does not resize it. Physical pixels, over the least size, on the primary monitor.
$sw = [KokodirHelp]::Scaled(820, 120, 90); $sh = [KokodirHelp]::Scaled(540, 120, 90)
Set-Content -Path $ini -Value "[Window]`r`nX=120`r`nY=90`r`nWidth=$sw`r`nHeight=$sh"
$place = PlaceAfterStart
Check ($place -eq "120,90,$(120 + $sw),$(90 + $sh)") `
  "started with no place, it opens at the place saved in kokodir.ini (at $place)"
# Windows maximizes a window only by giving it the focus, which a script's start with no focus doesn't: that window
# shows at its normal place, and as it closes Maximized=1 stays for the next start (5.11).
Set-Content -Path $ini -Value "[Window]`r`nMaximized=1"
$p = StartOnPublic
CloseIt $p
Check (Select-String -Path $ini -Pattern '^Maximized=1$' -Quiet) `
  'a window started with no focus, so not maximized, keeps Maximized=1 in kokodir.ini as it closes'

# The folder tree (control 107), hidden with Ctrl+B, is remembered (5.5).
$savedShown = Select-String -Path $ini -Pattern '^TreeShown=1$' -Quiet
$asks = Select-String -Path $ini -Pattern '^AskNotes=1$' -Quiet   # a line of the notes asks before it runs anything (5.12)
$under = Select-String -Path $ini -Pattern '^NotesBottom=0$' -Quiet   # the notes lie under the tree to start with (5.12)
$wipes = Select-String -Path $ini -Pattern '^LockKeep=0$' -Quiet   # a master password is wiped after 10 minutes (5.12)
Set-Content -Path $ini -Value "[Window]`r`nTreeShown=0`r`nAskNotes=0"
$p = StartOnPublic
$tree = if ($p.HasExited) { [IntPtr]::Zero } else { [KokodirHelp]::GetDlgItem($p.MainWindowHandle, 107) }
$hidden = $tree -ne [IntPtr]::Zero -and -not [KokodirHelp]::IsWindowVisible($tree)   # no tree found is not a hidden one
CloseIt $p
# TreeWidth is in the file only once the window has saved: TreeShown=0 was kept then, not just never written.
$stays = (Select-String -Path $ini -Pattern '^TreeShown=0$' -Quiet) -and (Select-String -Path $ini -Pattern '^TreeWidth=' -Quiet)
Check ($savedShown -and $hidden -and $stays) `
  "a window closed with the tree shown saves TreeShown=1, and TreeShown=0 starts with it hidden and stays (saved: $savedShown, hidden: $hidden, stays: $stays)"
Check ($asks -and (Select-String -Path $ini -Pattern '^AskNotes=0$' -Quiet)) `
  "kokodir.ini says AskNotes=1 to start with, and an AskNotes=0 (Don't ask again) is kept (to start with: $asks)"
Check $under 'a window closed with the notes under the tree saves NotesBottom=0 (NotesBottom=1: the states below)'
Check $wipes 'kokodir.ini says LockKeep=0 to start with (LockKeep=1: the states below)'
# The list's icons (5.4), shown with Ctrl+Shift+3, are remembered too, and the details' column widths with them:
# the list gives none in icons.
Set-Content -Path $ini -Value "[Window]`r`nIconView=1`r`nColumn0=400"
$p = StartOnPublic
$view = if ($p.HasExited) { -1 } else { [KokodirHelp]::Ask($p.MainWindowHandle, 108, 0x108F, 0) }   # LVM_GETVIEW
CloseIt $p
$kept = Select-String -Path $ini -Pattern '^IconView=1$' -Quiet
$width = (Select-String -Path $ini -Pattern '^Column0=(\d+)$').Matches.Groups[1].Value
Check ($view -eq 0 -and $kept -and [Math]::Abs([int]$width - 400) -le 1) `
  "IconView=1 starts with icons and stays as the window closes, and so does Column0=400 (view: $view, kept: $kept, $width)"
# AskNotes is written when "Don't ask again" is chosen: a window that closes later writes none over one that another
# window, or the user, wrote meanwhile (5.11).
Set-Content -Path $ini -Value "[Window]`r`nAskNotes=1"
$p = StartOnPublic
Set-Content -Path $ini -Value "[Window]`r`nAskNotes=0"   # "Don't ask again" in another window
CloseIt $p
$kept0 = Select-String -Path $ini -Pattern '^AskNotes=0$' -Quiet
Set-Content -Path $ini -Value "[Window]`r`nAskNotes=0"
$p = StartOnPublic
Set-Content -Path $ini -Value "[Window]`r`nAskNotes=1"   # the user brings the question back
CloseIt $p
$kept1 = Select-String -Path $ini -Pattern '^AskNotes=1$' -Quiet
Check ($kept0 -and $kept1) `
  "a window that closes leaves an AskNotes written while it was open (0 kept: $kept0, 1 kept: $kept1)"

# Every setting in kokodir.ini (5.11) comes back as it was, in each state a window closes in: details or icons, the
# tree and the notes shown or hidden, the notes under the tree (they go with it) or at the bottom (they don't, 5.12),
# maximized, on the second of two notes, a Home
# chosen (the file then in UTF-16, as Home is written). Started with the file as such a close leaves it, the window
# shows that state, and its close writes the same values again. Sizes are kept at 100% scaling: a pixel of rounding
# either way.
$iniBefore = Get-Content -Raw $ini
$round = Join-Path $dir 'round'
New-Item -ItemType Directory $round | Out-Null
[IO.File]::WriteAllText((Join-Path $round 'big.txt'), ('x' * 3000))
[IO.File]::WriteAllText((Join-Path $round 'small.txt'), 'x')
[IO.File]::WriteAllText((Join-Path $round 'hidden.txt'), 'x')
(Get-Item (Join-Path $round 'hidden.txt')).Attributes = 'Hidden'
[IO.File]::WriteAllText((Join-Path $dir 'kokodir-notes.txt'), "first`fsecond")
$sw = [KokodirHelp]::Scaled(900, 130, 100); $sh = [KokodirHelp]::Scaled(620, 130, 100)
$states = @(
  @{ Name = 'details, the tree and the notes shown, on the second note, hidden files shown, Home chosen, by size'
     Ini = [ordered]@{ X = 130; Y = 100; Width = $sw; Height = $sh; Maximized = 0; TreeWidth = 260; TreeShown = 1
                       IconView = 0; NotesShown = 1; NotesHeight = 150; NotesBottom = 0; NotesPage = 2; NotesWrap = 1; AskNotes = 0
                       ShowHidden = 1; LockKeep = 1
                       SortColumn = 3; SortAscending = 0; Column0 = 300; Column1 = 170; Column2 = 140; Column3 = 90
                       Home = $round } },
  @{ Name = 'icons, the tree hidden and the notes shown at the bottom, Maximized=1, by type'
     Ini = [ordered]@{ X = 140; Y = 110; Width = $sw; Height = $sh; Maximized = 1; TreeWidth = 300; TreeShown = 0
                       IconView = 1; NotesShown = 1; NotesHeight = 220; NotesBottom = 1; NotesPage = 1; NotesWrap = 0; AskNotes = 1
                       ShowHidden = 0; LockKeep = 0
                       SortColumn = 2; SortAscending = 1; Column0 = 350; Column1 = 180; Column2 = 150; Column3 = 100 } },
  @{ Name = 'details, the tree hidden and with it the notes (on the second), by name'
     Ini = [ordered]@{ X = 150; Y = 120; Width = $sw; Height = $sh; Maximized = 0; TreeWidth = 240; TreeShown = 0
                       IconView = 0; NotesShown = 1; NotesHeight = 170; NotesBottom = 0; NotesPage = 2; NotesWrap = 0; AskNotes = 0
                       ShowHidden = 0; LockKeep = 1
                       SortColumn = 0; SortAscending = 1; Column0 = 330; Column1 = 160; Column2 = 130; Column3 = 80 } },
  @{ Name = 'icons, the tree shown and the notes (at the bottom) hidden, hidden files shown, Home chosen, newest first'
     Ini = [ordered]@{ X = 160; Y = 130; Width = $sw; Height = $sh; Maximized = 0; TreeWidth = 280; TreeShown = 1
                       IconView = 1; NotesShown = 0; NotesHeight = 200; NotesBottom = 1; NotesPage = 1; NotesWrap = 1; AskNotes = 1
                       ShowHidden = 1; LockKeep = 0
                       SortColumn = 1; SortAscending = 0; Column0 = 310; Column1 = 190; Column2 = 160; Column3 = 110
                       Home = $round } }
)
foreach ($state in $states) {
  $s = $state.Ini
  Set-Content -Path $ini -Value (@('[Window]') + @($s.Keys | ForEach-Object { "$_=$($s[$_])" })) -Encoding Unicode
  $p = StartQuiet $copy $(if ($s.Home) { @() } else { @("--tab=`"$round`"") })   # Home, if one is chosen
  $count = if ($s.ShowHidden) { 3 } else { 2 }
  $up = WaitFor { $p.Refresh(); $p.HasExited -or ($p.MainWindowTitle -eq 'round' -and
                  [KokodirHelp]::Ask($p.MainWindowHandle, 108, 0x1004, 0) -eq $count) } 5000   # LVM_GETITEMCOUNT
  $wrong = @()
  if ($p.HasExited -or -not $up) { $wrong += "shows '$($p.MainWindowTitle)'" } else {
    $win = $p.MainWindowHandle
    $at = [KokodirHelp]::Place($win)
    if ($at -ne "$($s.X),$($s.Y),$($s.X + $s.Width),$($s.Y + $s.Height)") { $wrong += "at $at" }
    $tree = [KokodirHelp]::IsWindowVisible([KokodirHelp]::GetDlgItem($win, 107))
    if ($tree -ne [bool]$s.TreeShown) { $wrong += "tree shown: $tree" }
    $notes = [KokodirHelp]::IsWindowVisible([KokodirHelp]::GetDlgItem($win, 111))
    # Under the tree they go with it. At the bottom they end where the list does, at the window's right edge.
    if ($notes -ne [bool]($s.NotesShown -and ($s.TreeShown -or $s.NotesBottom))) { $wrong += "notes shown: $notes" }
    $wide = ([KokodirHelp]::Place([KokodirHelp]::GetDlgItem($win, 111)) -split ',')[2] -eq
            ([KokodirHelp]::Place([KokodirHelp]::GetDlgItem($win, 108)) -split ',')[2]
    if ($notes -and $wide -ne [bool]$s.NotesBottom) { $wrong += "notes as wide as the window: $wide" }
    $note = [KokodirHelp]::ItemText($win, 111)
    if ($notes -and $note -ne @('first', 'second')[$s.NotesPage - 1]) { $wrong += "note '$note'" }
    # Whether its lines wrap, as the box has it (EM_GETOPTIONS, ECO_AUTOHSCROLL). Then the menu's Word wrap switches it
    # (kWrapNotes), and the other value is to be saved: the one read would stay in the file by itself.
    $wrap = [int](-not ([KokodirHelp]::Ask($win, 111, 0x44E, 0) -band 0x80))
    if ($wrap -ne $s.NotesWrap) { $wrong += "word wrap $wrap" }
    [void][KokodirHelp]::PostMessage($win, 0x0111, [IntPtr]209, [IntPtr]::Zero)
    $view = [KokodirHelp]::Ask($win, 108, 0x108F, 0)   # LVM_GETVIEW: 0 icons, 1 details
    if ($view -ne 1 - $s.IconView) { $wrong += "view $view" }
    $arrow = [KokodirHelp]::SortArrow($win)
    if ($arrow -ne "$($s.SortColumn) $(if ($s.SortAscending) { 'up' } else { 'down' })") { $wrong += "sort arrow $arrow" }
    if (-not $s.IconView) {
      foreach ($i in 0..3) {
        $width = [KokodirHelp]::Ask($win, 108, 0x101D, $i)   # LVM_GETCOLUMNWIDTH
        if ([Math]::Abs($width - [KokodirHelp]::Scaled($s["Column$i"], $s.X, $s.Y)) -gt 1) { $wrong += "column $i $width wide" }
      }
    }
  }
  # Taken out of the file meanwhile, each value there after the close is one the window saved: it writes only what
  # differs, and would leave the rest as it found it. Home and AskNotes are written when they are chosen (5.11).
  if ($up) { Set-Content -Path $ini -Value (@('[Window]') + @($s.Keys | Where-Object { $_ -in 'Home', 'AskNotes' } | ForEach-Object { "$_=$($s[$_])" })) -Encoding Unicode }
  CloseIt $p
  $saved = @{}
  foreach ($line in Get-Content $ini) { if ($line -match '^([^=]+)=(.*)$') { $saved[$Matches[1]] = $Matches[2] } }
  foreach ($key in $s.Keys) {
    $same = if ($key -eq 'Home') { $saved[$key] -eq $s[$key] }
            elseif ($key -eq 'NotesWrap') { $saved[$key] -eq "$(1 - $s[$key])" }   # switched above
            elseif ($key -match '^(Column\d|TreeWidth|NotesHeight)$') { [Math]::Abs([int]$saved[$key] - $s[$key]) -le 1 }
            else { $saved[$key] -eq "$($s[$key])" }
    if (-not $same) { $wrong += "$key=$($saved[$key]) saved" }
  }
  if (-not $s.Contains('Home') -and $saved.Contains('Home')) { $wrong += "Home=$($saved.Home) saved" }
  Check (-not $wrong) "with $($state.Name), a window starts so and saves each setting as it was, or as switched$(if ($wrong) { ": $($wrong -join '; ')" })"
}
[IO.File]::WriteAllText($ini, $iniBefore)

# Each way a window finds its files as it starts (5.10 to 5.12). With no kokodir.ini or an empty one, and no notes
# file or an empty one: the defaults, details with the tree and the notes shown, the notes empty, to write, with their
# strip. An empty folder and This PC show as they are. A Home on a server that never answers shows the window at
# once, answering, then the user folder in its place and why; begun first, with a copy of its own, and judged last.
$deadDir = Join-Path $dir 'dead-home'
New-Item -ItemType Directory $deadDir | Out-Null
Copy-Item $Exe $deadDir
$deadHome = "\\192.0.2.$(Get-Random -Minimum 100 -Maximum 255)\share"
Set-Content -Path (Join-Path $deadDir 'kokodir.ini') -Value "[Window]`r`nHome=$deadHome" -Encoding Unicode
$dead = StartQuiet (Join-Path $deadDir (Split-Path $Exe -Leaf)) @()
$deadUp = WaitFor { $dead.Refresh(); $dead.HasExited -or $dead.MainWindowTitle -eq 'share' } 2000
$asked = [Diagnostics.Stopwatch]::StartNew()
if (-not $dead.HasExited) { [void][KokodirHelp]::Ask($dead.MainWindowHandle, 108, 0x1004, 0) }   # held while it reads?
$deadAnswers = -not $dead.HasExited -and $asked.ElapsedMilliseconds -lt 1000
$loadingCounts = [KokodirHelp]::StatusText($dead.MainWindowHandle, 0)   # none for a folder not read yet
$emptyDir = Join-Path $dir 'empty'
New-Item -ItemType Directory $emptyDir | Out-Null
$notesAt = Join-Path $dir 'kokodir-notes.txt'
$starts = @(
  @{ Name = 'no kokodir.ini and no notes file'; Ini = $null; Notes = $null; Folder = $round; Title = 'round'; Rows = 2 },
  @{ Name = 'an empty kokodir.ini and an empty notes file'; Ini = ''; Notes = ''; Folder = $round; Title = 'round'; Rows = 2 },
  @{ Name = 'an empty folder'; Ini = ''; Notes = ''; Folder = $emptyDir; Title = 'empty'; Rows = 0 },
  @{ Name = 'This PC'; Ini = ''; Notes = ''; Folder = 'This PC'; Title = 'This PC'; Rows = -1 }   # its drives
)
foreach ($start in $starts) {
  Remove-Item -LiteralPath $ini, $notesAt -ErrorAction SilentlyContinue
  if ($null -ne $start.Ini) { [IO.File]::WriteAllText($ini, $start.Ini) }
  if ($null -ne $start.Notes) { [IO.File]::WriteAllText($notesAt, $start.Notes) }
  $p = StartQuiet $copy @("--tab=`"$($start.Folder)`"")
  $up = WaitFor { $p.Refresh(); $p.HasExited -or ($p.MainWindowTitle -eq $start.Title -and $(
                  $rows = [KokodirHelp]::Ask($p.MainWindowHandle, 108, 0x1004, 0)   # LVM_GETITEMCOUNT
                  if ($start.Rows -lt 0) { $rows -gt 0 } else { $rows -eq $start.Rows })) } 5000
  $wrong = @()
  if ($p.HasExited -or -not $up) { $wrong += "shows '$($p.MainWindowTitle)'" } else {
    $win = $p.MainWindowHandle
    $view = [KokodirHelp]::Ask($win, 108, 0x108F, 0)   # LVM_GETVIEW
    if ($view -ne 1) { $wrong += "view $view" }
    foreach ($part in @(@(107, 'tree'), @(111, 'notes'), @(112, "notes' strip"))) {
      if (-not [KokodirHelp]::IsWindowVisible([KokodirHelp]::GetDlgItem($win, $part[0]))) { $wrong += "no $($part[1])" }
    }
    if ([KokodirHelp]::Ask($win, 111, 0x44E, 0) -band 0x800) { $wrong += 'notes only to read' }   # EM_GETOPTIONS
    # Windows' icons in both: This PC's read, at the start, asks for its drives' icons (5.4, 5.5).
    if (-not [KokodirHelp]::Has($win, 107, 0x1108, 0)) { $wrong += 'no icons in the tree' }   # TVM_GETIMAGELIST
    if (-not [KokodirHelp]::Has($win, 108, 0x1002, 1)) { $wrong += 'no icons in the list' }   # LVM_GETIMAGELIST, small
    $note = [KokodirHelp]::ItemText($win, 111)
    if ($note) { $wrong += "notes '$note'" }
    $counts = [KokodirHelp]::StatusText($win, 0)
    if ($start.Rows -ge 0 -and $counts -ne "$($start.Rows) items") { $wrong += "status '$counts'" }
  }
  CloseIt $p
  Check (-not $wrong) "with $($start.Name), a window starts with the defaults and shows its folder$(if ($wrong) { ": $($wrong -join '; ')" })"
}
[IO.File]::WriteAllText($ini, $iniBefore)
$why = "Home `"$deadHome`" is not available"
$fellBack = WaitFor { $dead.Refresh(); $dead.HasExited -or [KokodirHelp]::StatusText($dead.MainWindowHandle, 1).StartsWith($why) } 30000
$userFolder = -not $dead.HasExited -and $dead.MainWindowTitle -eq (Split-Path $env:USERPROFILE -Leaf)
CloseIt $dead
Check ($deadUp -and $deadAnswers -and $loadingCounts -eq '' -and $fellBack -and $userFolder) `
  "with Home on a server that never answers, the window shows at once and answers, counting no items yet, then the user folder and why (shown: $([bool]$deadUp), answers: $deadAnswers, counts '$loadingCounts', why: $([bool]$fellBack), user folder: $userFolder)"

# The notes (5.12, control 111): any window can change them, on this PC or another that runs Kokodir from the same
# folder. A window holds their file only while it has a change to save, so two windows open at once both have them
# to write (the box without its ECO_READONLY option), and each shows what the other saved.
[IO.File]::WriteAllText((Join-Path $dir 'kokodir-notes.txt'), 'kept')
$p = StartOnPublic; $q = StartOnPublic
$both = -not $p.HasExited -and -not $q.HasExited
function Notes($w) {   # whether a window has the notes to write, to read or not at all, and what they say
  if (-not $both -or [KokodirHelp]::GetDlgItem($w.MainWindowHandle, 111) -eq [IntPtr]::Zero) { return @{ Has = 'none'; Text = '' } }
  $readOnly = [KokodirHelp]::Ask($w.MainWindowHandle, 111, 0x44E, 0) -band 0x800   # EM_GETOPTIONS, ECO_READONLY
  @{ Has = if ($readOnly) { 'read' } else { 'write' }; Text = [KokodirHelp]::ItemText($w.MainWindowHandle, 111) }
}
function ToFront($w) {   # the message a window gets as it comes to the front; nothing takes the focus
  [void][KokodirHelp]::PostMessage($w.MainWindowHandle, 6, [IntPtr]1, [IntPtr]::Zero)   # WM_ACTIVATE
}
$first = Notes $p; $second = Notes $q
Check ($first.Has -eq 'write' -and $second.Has -eq 'write' -and $second.Text -eq 'kept') `
  "two windows open at once both have the notes to write (first: $($first.Has), second: $($second.Has), '$($second.Text)')"
# Changed in the first window, with the second brought to the front at once: the first saves two seconds after the
# change, and the second shows it then.
if ($both) {
  [KokodirHelp]::SetItemText($p.MainWindowHandle, 111, 'kept, and more')
  [void][KokodirHelp]::Ask($p.MainWindowHandle, 111, 0xB9, 1)   # EM_SETMODIFY: changed, as by typing
  # The message alone must not make the window the active one. Read at once: later, anything on the PC may have made
  # it so (a click on it, another window closing). A window that was active already tells nothing.
  $was = [KokodirHelp]::Active($q.MainWindowHandle)
  ToFront $q
  Start-Sleep -Milliseconds 300
  $stays = $was -or -not [KokodirHelp]::Active($q.MainWindowHandle)
}
$shown = WaitFor { (Notes $q).Text -eq 'kept, and more' } 6000
Check $shown "a second window brought to the front before the first has saved shows the change once it is saved"
Check ($both -and $stays) 'told so by that message alone, it does not make itself the active window'
# Then changed in the second: saved there too, and the first shows it once it comes to the front.
if ($both) {
  [KokodirHelp]::SetItemText($q.MainWindowHandle, 111, 'kept, and more from the second')
  [void][KokodirHelp]::Ask($q.MainWindowHandle, 111, 0xB9, 1)   # EM_SETMODIFY
}
$backSaved = WaitFor {   # not while the second holds the file to save it
  try { [IO.File]::ReadAllText((Join-Path $dir 'kokodir-notes.txt')) -eq 'kept, and more from the second' } catch { $false }
} 6000
if ($both) { ToFront $p }
$backShown = WaitFor { (Notes $p).Text -eq 'kept, and more from the second' } 4000
Check ($backSaved -and $backShown) "the second window's change is saved too, and the first shows it once it comes to the front (saved: $([bool]$backSaved))"
CloseIt $p; CloseIt $q
# A notes file another editor saved as UTF-16: read as UTF-8 and saved back, its text would be lost. It is shown to
# read only, and a change made all the same (by a message: nothing is typed) is not written.
$notesFile = Join-Path $dir 'kokodir-notes.txt'
$odd = [byte[]]([Text.Encoding]::Unicode.GetPreamble() + [Text.Encoding]::Unicode.GetBytes('milk'))
[IO.File]::WriteAllBytes($notesFile, $odd)
$p = StartOnPublic
$reads = -not $p.HasExited -and ([KokodirHelp]::Ask($p.MainWindowHandle, 111, 0x44E, 0) -band 0x800)   # EM_GETOPTIONS, ECO_READONLY
if (-not $p.HasExited) {
  [KokodirHelp]::SetItemText($p.MainWindowHandle, 111, 'changed')
  [void][KokodirHelp]::Ask($p.MainWindowHandle, 111, 0xB9, 1)   # EM_SETMODIFY
}
CloseIt $p
$after = [IO.File]::ReadAllBytes($notesFile)
Check ($reads -and [Convert]::ToBase64String($after) -eq [Convert]::ToBase64String($odd)) `
  "a notes file that is not UTF-8 text (saved as UTF-16) is shown to read only, and is as it was after the window closes (read only: $([bool]$reads), $($after.Length) bytes)"
# Changed just before the window closes, well before their save two seconds after the last change: the close saves
# them (5.12).
[IO.File]::WriteAllText($notesFile, '')
$p = StartOnPublic
$closed = $false
if (-not $p.HasExited) {
  [KokodirHelp]::SetItemText($p.MainWindowHandle, 111, 'typed just now')
  [void][KokodirHelp]::Ask($p.MainWindowHandle, 111, 0xB9, 1)   # EM_SETMODIFY: changed, as by typing
  [void]$p.CloseMainWindow()
  $closed = $p.WaitForExit(1500)   # gone before their save two seconds on: the close saved them, or nothing did
}
CloseIt $p
$saved = [IO.File]::ReadAllText($notesFile)
Check ($closed -and $saved -eq 'typed just now') `
  "notes changed just before the window closes are saved as it closes ('$saved', closed at once: $closed)"
# Lines that start with an emoji: Windows' box can lose the line end in front of the first (clearStack in src\shell.h),
# in one window and not in the next, and notes it doesn't give back as their file has them can only be read.
$emoji = "$([char]0x2714)$([char]0xFE0F)"   # a check mark, with the unseen U+FE0F behind it
$list = "Buy:`r`n$emoji milk`r`n$emoji tea"
[IO.File]::WriteAllText($notesFile, $list)
$windows = @(1..8 | ForEach-Object { StartOnPublic })
$other = @($windows | ForEach-Object { Notes $_ } | Where-Object { $_.Has -ne 'write' -or $_.Text -ne $list })
$windows | ForEach-Object { CloseIt $_ }
$said = $(if ($other) { ", not in $($other.Count): " + ($other.ForEach{ "$($_.Has) '$($_.Text)'" } -join ', ') }) -replace '\s*\n', '|'
Check (-not $other) `
  "notes whose lines start with an emoji are shown as their file has them, to be changed, in each of 8 windows$said"
# Several notes, a page break between each and the next: the one shown as the window closed comes back (5.11, 5.12).
[IO.File]::WriteAllText($notesFile, "milk`ftea`fjuice")
Set-Content -Path $ini -Value "[Window]`r`nNotesPage=2"
$p = StartOnPublic
$second = if ($p.HasExited) { '' } else { [KokodirHelp]::ItemText($p.MainWindowHandle, 111) }
CloseIt $p
Check ($second -eq 'tea' -and (Select-String -Path $ini -Pattern '^NotesPage=2$' -Quiet)) `
  "with NotesPage=2 in kokodir.ini it starts on the second note, and keeps that as it closes (shown: '$second')"

# A word's run (5.14) and the window's close: the first close leaves the window and says why, the next one stops the
# run with the window, and the process ends once the unfinished file is removed. On a file of 4 GB that takes no
# time to make, as nothing is written to it: its run is still on when the second close comes, however fast the PC.
$words = Join-Path $dir 'words'
New-Item -ItemType Directory $words | Out-Null
$big = Join-Path $words 'big.bin'
$file = [IO.File]::Create($big); $file.SetLength(4GB); $file.Close()
$p = StartQuiet $copy "`"$big`""
[void](WaitFor { $p.Refresh(); $p.HasExited -or ($p.MainWindowHandle -ne [IntPtr]::Zero -and
                 [KokodirHelp]::Ask($p.MainWindowHandle, 108, 0x1032, 0) -eq 1) } 10000)   # LVM_GETSELECTEDCOUNT: shown, selected
$atWork = $false; $held = ''; $stays = $false; $went = $false; $ended = $false
if (-not $p.HasExited) {
  $window = $p.MainWindowHandle
  [KokodirHelp]::SetItemText($window, 103, ':base64')
  [void][KokodirHelp]::PostMessage([KokodirHelp]::GetDlgItem($window, 103), 0x0100, [IntPtr]0x0D, [IntPtr]::Zero)   # WM_KEYDOWN, VK_RETURN
  $atWork = [bool](WaitFor { Test-Path -LiteralPath "$big.b64.part" } 5000)
  [void]$p.CloseMainWindow()
  Start-Sleep -Milliseconds 500   # what the close said is still there to read, not what the run says of itself
  $held = [KokodirHelp]::StatusText($window, 1)
  $stays = [KokodirHelp]::IsWindowVisible($window)
  [void]$p.CloseMainWindow()
  $went = [bool](WaitFor { -not [KokodirHelp]::IsWindowVisible($window) } 3000)
  $ended = $p.WaitForExit(10000)
}
CloseIt $p
$left = @(Get-ChildItem -LiteralPath $words | Where-Object { $_.Name -ne 'big.bin' } | ForEach-Object { $_.Name }) -join ' '
Check ($atWork -and $held -eq 'Still encoding big.bin: closing again stops it' -and $stays -and $went -and $ended -and -not $left) `
  "a close during a word's run leaves the window and says why; the next one stops the run, and the process ends with no unfinished file left (at work: $atWork, said: '$held', stayed: $stays, then gone: $went, ended: $ended, left: '$left')"
Remove-Item -LiteralPath $words -Recurse -Force

# The command typed just before its window closed (begun above): the process ended by itself once Windows gave
# up on that server.
$ended = $late.WaitForExit(120000)
$lived = $afterWindow.ElapsedMilliseconds
if (-not $ended) { $late.Kill(); [void]$late.WaitForExit(5000) }
Check ($gone -and $stayed -and $ended -and $late.ExitCode -eq 0) `
  "a command typed just before the window closes is still looked for after it, and then the process ends by itself (window gone: $gone, stayed: $stayed, ended: $ended, exit code $($late.ExitCode); typed with $rows rows shown, the process went $lived ms after its window)"

# A folder it can't write to, as Program Files is for most users: only adding files and folders is denied
# (to you, by your SID), so it can still start.
$ro = Join-Path $dir 'read-only'
New-Item -ItemType Directory $ro | Out-Null
Copy-Item $Exe $ro
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
[void](icacls $ro /deny "*${sid}:(OI)(CI)(WD,AD)")
$p = StartQuiet (Join-Path $ro (Split-Path $Exe -Leaf)) '--tab=C:\Users\Public'
[void](WaitFor { $p.Refresh(); $p.HasExited -or $p.MainWindowTitle -eq 'Public' -or (Box $p) } 5000)
Start-Sleep -Milliseconds 500   # time for an error box, if one were to follow the start
$p.Refresh(); $title = $p.MainWindowTitle; $box = [KokodirHelp]::Dialog([uint32]$p.Id)
CloseIt $p
$written = @(Get-ChildItem -LiteralPath $ro -Force | Where-Object { $_.Name -ne (Split-Path $Exe -Leaf) }).Count
[void](icacls $ro /remove:d "*$sid")
Check ($title -eq 'Public' -and $box -eq [IntPtr]::Zero -and $p.ExitCode -eq 0 -and $written -eq 0) `
  "from a folder it can't write to, it runs and closes with no error box and writes nothing there ('$title', exit code $($p.ExitCode), files written: $written)"

$crashLog = Join-Path $temp 'kokodir-crash.log'
$crashed = if (Test-Path $crashLog) { (Get-Content -LiteralPath $crashLog -TotalCount 1) } else { '' }
Check (-not $crashed) "no copy logged a crash or a hang$(if ($crashed) { ": $crashed" })"
# A crash's whole log is shown, and the copies' folder kept for a look (the next run clears it first).
if ($crashed) {
  Get-Content -LiteralPath $crashLog | ForEach-Object { "  $_" }
  "the copies' folder is kept: $dir"
} else {
  Remove-Item -LiteralPath $dir -Recurse -Force
}
$env:TEMP, $env:TMP = $tempWas   # run with & rather than -File, the shell keeps a folder that is gone otherwise
FinishChecks
