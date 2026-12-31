# Checks of the menus and questions of kokodir.exe as they really come up (7.3), on a desktop of their own: nothing
# shows on the screen, and the keyboard, the mouse and the focus stay with whoever uses the PC. Uses a private copy of
# the exe in a temp folder. What a choice does is checked by what it leaves: a file, a window, a line in kokodir.ini.
#
#   powershell -File tests\menu-checks.ps1 -Exe build\kokodir.exe
param([Parameter(Mandatory)][string]$Exe, [string]$Inside)   # -Inside: the folder, for the part on the other desktop
. "$PSScriptRoot\check.ps1"

Add-Type @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class Ui {
  delegate bool EnumProc(IntPtr h, IntPtr p);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr p);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
  [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetMenuString(IntPtr menu, uint item, StringBuilder s, int n, uint flags);
  [DllImport("user32.dll", SetLastError=true, CharSet=CharSet.Unicode)] static extern IntPtr CreateDesktopW(string name, IntPtr device, IntPtr devmode, int flags, uint access, IntPtr sa);
  [DllImport("user32.dll")] static extern bool CloseDesktop(IntPtr h);
  [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] struct STARTUPINFO { public int cb; public string lpReserved, lpDesktop, lpTitle; public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags; public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError; }
  [StructLayout(LayoutKind.Sequential)] struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int pid, tid; }
  [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, int flags, IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
  [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
  [DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr h, int code);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  // Runs a command line on a desktop of its own, for ms at most. False: it did not start, or was ended.
  public static bool OnOwnDesktop(string desktop, string cmd, uint ms) {
    IntPtr d = CreateDesktopW(desktop, IntPtr.Zero, IntPtr.Zero, 0, 0x10000000, IntPtr.Zero);   // GENERIC_ALL
    if (d == IntPtr.Zero) return false;
    var si = new STARTUPINFO(); si.cb = Marshal.SizeOf(si); si.lpDesktop = desktop; PROCESS_INFORMATION pi;
    bool ok = CreateProcessW(null, new StringBuilder(cmd), IntPtr.Zero, IntPtr.Zero, false, 0x08000000, IntPtr.Zero, null, ref si, out pi);   // CREATE_NO_WINDOW
    if (ok) {
      ok = WaitForSingleObject(pi.hProcess, ms) == 0;
      if (!ok) TerminateProcess(pi.hProcess, 1);
      CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    CloseDesktop(d);
    return ok;
  }
  // This desktop's visible windows of a class, of one process or (0) any.
  public static IntPtr[] Windows(uint pid, string cls) {
    var found = new List<IntPtr>();
    EnumWindows((h, p) => {
      uint owner; GetWindowThreadProcessId(h, out owner);
      var c = new StringBuilder(64); GetClassName(h, c, 64);
      if ((pid == 0 || owner == pid) && IsWindowVisible(h) && c.ToString() == cls) found.Add(h);
      return true;
    }, IntPtr.Zero);
    return found.ToArray();
  }
  // Sizes and places as Kokodir has them: else Windows scales those in a message, the -1, -1 of the menu key among them.
  [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
  [StructLayout(LayoutKind.Sequential)] struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
  public static int Width(IntPtr h) { RECT r; GetClientRect(h, out r); return r.Right; }
  public static string Title(IntPtr h) { var s = new StringBuilder(512); GetWindowText(h, s, 512); return s.ToString(); }
  [DllImport("user32.dll", EntryPoint = "SendMessageW", CharSet = CharSet.Unicode)]
  static extern IntPtr GetText(IntPtr h, uint m, IntPtr w, StringBuilder l);
  public static string ItemText(IntPtr h, int id) { var s = new StringBuilder(512); GetText(GetDlgItem(h, id), 0xD, (IntPtr)512, s); return s.ToString(); }
  public static string Class(IntPtr h) { var s = new StringBuilder(64); GetClassName(h, s, 64); return s.ToString(); }
  static IntPtr Menu(IntPtr menuWindow) { return SendMessage(menuWindow, 0x01E1, IntPtr.Zero, IntPtr.Zero); }   // MN_GETHMENU
  // Whether the line at that place of an open menu is grayed out (MF_BYPOSITION; MF_GRAYED).
  public static bool Gray(IntPtr menuWindow, uint at) { return (GetMenuState(Menu(menuWindow), at, 0x400) & 1) != 0; }
  // An open menu's lines, "" for a separator, without what follows a tab or marks a letter.
  public static string[] Lines(IntPtr menuWindow) {
    IntPtr menu = Menu(menuWindow);
    var lines = new List<string>();
    for (uint i = 0; i < GetMenuItemCount(menu); i++) {
      var s = new StringBuilder(256); GetMenuString(menu, i, s, 256, 0x400);   // MF_BYPOSITION
      lines.Add(s.ToString().Split('\t')[0].Replace("&", ""));
    }
    return lines.ToArray();
  }
}
'@

function WaitFor([scriptblock]$what, [int]$ms = 10000) {   # asks every 50 ms until $what gives something, for $ms at most
  $clock = [Diagnostics.Stopwatch]::StartNew()
  while ($true) {
    $got = & $what
    if ($got -or $clock.ElapsedMilliseconds -ge $ms) { return $got }
    Start-Sleep -Milliseconds 50
  }
}

if (-not $Inside) {
  $dir = Join-Path $env:TEMP 'kokodir-menu-checks'
  function StopMine {   # the copies a run left open, by where their exe is
    Get-CimInstance Win32_Process |
      Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith("$dir\", 'OrdinalIgnoreCase') } |
      ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
  }
  # By cmd and with \\?\ in front: PowerShell can't remove the folder below whose name ends in a blank.
  function Clear-Dir { if (Test-Path $dir) { cmd /c "rd /s /q `"\\?\$dir`"" } }
  StopMine
  Clear-Dir
  if (Test-Path $dir) { "can't remove $dir (a copy from an earlier run still open?)"; exit 1 }
  foreach ($d in 'app\kokodir-tools', 'temp', 'files\sub', 'files\t1', 'files\t2', 'files\t3') { New-Item -ItemType Directory (Join-Path $dir $d) | Out-Null }
  Copy-Item $Exe (Join-Path $dir 'app\kokodir.exe')
  Copy-Item $Exe (Join-Path $dir 'app\kokodir-tools\second.exe')
  foreach ($f in 'one.txt', 'two.txt') { [IO.File]::WriteAllText((Join-Path $dir "files\$f"), $f) }
  $log = Join-Path $dir 'log.txt'
  $ended = [Ui]::OnOwnDesktop('kokodir-menu-checks', ("powershell.exe -NoProfile -ExecutionPolicy Bypass -Command " +
    "`"& '$PSCommandPath' -Exe '$Exe' -Inside '$dir' *> '$log'; exit `$LASTEXITCODE`""), 180000)
  StopMine
  $said = if (Test-Path $log) { @(Get-Content $log) } else { @() }
  $said | Where-Object { $_ -match '^(ok|FAIL) ' }
  $failures = @($said -match '^FAIL ').Count
  Check ($ended -and $said -contains 'the end') 'the checks on their own desktop ran to their end'
  if (-not $failures) { Clear-Dir } else { $said | Where-Object { $_ -notmatch '^(ok|FAIL) ' } }
  FinishChecks
  exit 0
}

# From here on: on the other desktop. An error ends it before its last line, which fails the run, and says why first.
$ErrorActionPreference = 'Stop'
trap { "FAIL  line $($_.InvocationInfo.ScriptLineNumber): $($_.Exception.Message)"; exit 1 }
[void][Ui]::SetThreadDpiAwarenessContext([IntPtr](-4))   # DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
$app = Join-Path $Inside 'app'; $files = Join-Path $Inside 'files'; $ini = Join-Path $app 'kokodir.ini'
$env:TEMP = $env:TMP = Join-Path $Inside 'temp'   # a copy's crash log
function Post($h, [uint32]$m, [long]$w = 0, [long]$l = 0) { [void][Ui]::PostMessage($h, $m, [IntPtr]$w, [IntPtr]$l) }
function Ask($id, [uint32]$m, [long]$w = 0) { [Ui]::SendMessage([Ui]::GetDlgItem($win, $id), $m, [IntPtr]$w, [IntPtr]::Zero).ToInt64() }
function Start-Copy([string]$arguments, [string]$title) {   # $p and $win: the copy, once it shows that folder
  $with = if ($arguments) { @{ ArgumentList = $arguments } } else { @{} }
  $script:p = Start-Process (Join-Path $app 'kokodir.exe') @with -PassThru
  [void]$p.Handle
  $script:win = WaitFor { [Ui]::Windows($p.Id, $class) | Where-Object { [Ui]::Title($_) -eq $title } | Select-Object -First 1 }
}
function Boxes { [Ui]::Windows($p.Id, '#32770') }
# Whether kokodir.ini has that text. While Kokodir writes it, it can't be read: no error then, WaitFor asks again.
function In-Ini([string]$text) { Select-String -LiteralPath $ini -SimpleMatch $text -Quiet -ErrorAction SilentlyContinue }
function Open-Menu($control) { Post $win 0x7B ([Ui]::GetDlgItem($win, $control).ToInt64()) -1 }   # WM_CONTEXTMENU, by its key
# Waits for a menu, reads its lines, and chooses one as the arrow keys and Enter do, or none (Esc). Gives the lines.
function Choose([string]$line) {
  $menu = WaitFor { [Ui]::Windows($p.Id, '#32768') | Select-Object -First 1 }
  if (-not $menu) { return @() }
  $lines = [Ui]::Lines($menu)
  $at = if ($line) { [Array]::IndexOf($lines, $line) } else { -1 }
  if ($at -ge 0) {
    [void][Ui]::SendMessage($menu, 0x1E5, [IntPtr]$at, [IntPtr]::Zero)   # MN_SELECTITEM
    Post $menu 0x100 0x0D   # WM_KEYDOWN, VK_RETURN
  } else { Post $menu 0x100 0x1B }   # VK_ESCAPE
  [void](WaitFor { -not [Ui]::Windows($p.Id, '#32768') } 5000)
  "menu: $($lines -join '|')" | Write-Host   # shown when a check failed
  $lines
}
function Go([string]$typed) {   # typed in the address bar, with Enter
  [void][Ui]::SendMessage([Ui]::GetDlgItem($win, 103), 0xC, [IntPtr]::Zero, $typed)   # WM_SETTEXT
  Post ([Ui]::GetDlgItem($win, 103)) 0x100 0x0D
}
function Close-Copy {
  Post $win 0x10   # WM_CLOSE
  if (-not $p.WaitForExit(10000)) { $p.Kill(); return $false }
  $p.ExitCode -eq 0
}
$class = 'Kokodir'   # of its main window
$list = 108; $tree = 107; $homeButton = 113; $more = 115; $notes = 111

# The empty space's menu: Kokodir's own lines first, then Windows' (5.8). Open in new window: a second window.
Start-Copy "--tab=`"$files`"" 'files'
[void](WaitFor { (Ask $list 0x1004) -eq 6 })   # LVM_GETITEMCOUNT
Open-Menu $list
$lines = @(Choose 'Open in new window')
Check (($lines[0..4] -join '|') -eq 'Paste|Paste shortcut|Open in new window|Open in Explorer|Search in Explorer' -and $lines.Count -gt 7) `
  "the empty space's menu has Kokodir's lines, then Windows'"
$second = WaitFor { [Ui]::Windows(0, $class) | Where-Object { $_ -ne $win -and [Ui]::Title($_) -eq 'files' } | Select-Object -First 1 }
Check ([bool]$second) 'Open in new window opens the folder in a second window'
if ($second) { Post $second 0x10; [void](WaitFor { -not [Ui]::IsWindowVisible($second) }) }

# The "..." menu: a line does what its key does (5.1).
Post $win 0x111 $more   # WM_COMMAND
$was = [Ui]::IsWindowVisible([Ui]::GetDlgItem($win, $tree))
[void](Choose 'Folder tree')
$gone = WaitFor { -not [Ui]::IsWindowVisible([Ui]::GetDlgItem($win, $tree)) } 5000
Post $win 0x111 $more
[void](Choose 'Folder tree')
$back = WaitFor { [Ui]::IsWindowVisible([Ui]::GetDlgItem($win, $tree)) } 5000
Check ($was -and $gone -and $back) "the ... menu hides the folder tree and shows it again"

# Home's menu: this folder as Home, saved at once (5.1). The first time, a new kokodir.ini takes the old one's place, and
# Kokodir waits until the disk has it: long on a busy disk, and meanwhile the file can't be read, or a reader keeps the
# new one out. So it is looked at once the window answers again (WM_NULL).
Open-Menu $homeButton
[void](Choose 'Make this folder Home')
[void][Ui]::SendMessage($win, 0, [IntPtr]::Zero, [IntPtr]::Zero)
$saved = WaitFor { In-Ini "Home=$files" } 5000
Check $saved "Home's menu makes the folder shown Home, in kokodir.ini at once (its size: $((Get-Item $ini).Length))"

# The tree's menu is Windows' own, for the node picked (TVM_SELECTITEM, TVGN_CARET; its first, TVM_GETNEXTITEM).
[void][Ui]::SendMessage([Ui]::GetDlgItem($win, $tree), 0x110B, [IntPtr]9, [IntPtr](Ask $tree 0x110A 0))
Open-Menu $tree
$lines = @(Choose '')
Check ($lines -contains 'Properties') "a tree folder's menu is Windows'"
Check (Close-Copy) 'after these the window closes, with exit code 0'

# An item's menu, on the file the start selected: Rename opens the box in the list, Properties Windows' own window, Pick
# keeps the file for Copy picked items here in another folder (5.13).
Start-Copy "`"$files\one.txt`"" 'files'
[void](WaitFor { (Ask $list 0x1032) -eq 1 })   # LVM_GETSELECTEDCOUNT
Open-Menu $list
[void](Choose 'Rename')
$edit = WaitFor { (Ask $list 0x1018) -ne 0 } 5000   # LVM_GETEDITCONTROL
Check $edit "a file's menu renames it in the list"
[void](Ask $list 0x10B3)   # LVM_CANCELEDITLABEL
Open-Menu $list
[void](Choose 'Properties')
$box = WaitFor { Boxes | Where-Object { [Ui]::Title($_) -like '*one*' } | Select-Object -First 1 } 15000
Check ([bool]$box) "a file's menu shows Windows' Properties for it"
if ($box) { Post $box 0x10; [void](WaitFor { -not (Boxes) }) }
Open-Menu $list
[void](Choose 'Pick')
[void](WaitFor { -not (Boxes) })
$status = [Ui]::GetDlgItem($win, 109)   # "1 item picked" at the status bar's right end, clicked once it is there
[void](WaitFor { (Ask 109 0x406) -eq 3 })   # SB_GETPARTS
function Open-Picked {   # its menu, and which of its lines are grayed out
  Post $status 0x202 0 ([Ui]::Width($status) - 60 + (4 -shl 16))   # WM_LBUTTONUP, left of the grip
  $menu = WaitFor { [Ui]::Windows($p.Id, '#32768') | Select-Object -First 1 }
  if ($menu) { 0..2 | ForEach-Object { [Ui]::Gray($menu, $_) } }
}
$gray = @(Open-Picked) -join ' '
$lines = @(Choose '')
Check (($lines -join '|') -eq 'Move here|Copy here|Clear picked items' -and $gray -eq 'False False False') `
      "a click on the status bar's picked items gives their menu"
Go 'This PC'
[void](WaitFor { [Ui]::Title($win) -eq 'This PC' })
$gray = @(Open-Picked) -join ' '
[void](Choose '')
Check ($gray -eq 'True True False') "on This PC, which is no folder, Move here and Copy here are grayed out ($gray)"
Go "$files\sub"
[void](WaitFor { [Ui]::Title($win) -eq 'sub' })
Open-Menu $list
[void](Choose 'Copy picked items here')
$copied = WaitFor { Test-Path "$files\sub\one.txt" }
Check ($copied -and (Test-Path "$files\one.txt")) "a picked file is copied by the menu of the folder shown"

# The notes' menu goes by the caret, on the line clicked (5.12): the notes another window saves meanwhile are read once
# the menu has closed, or its Run this line would find another line there. 5: kNotesTimer.
$box = [Ui]::GetDlgItem($win, $notes)
[IO.File]::WriteAllText("$app\kokodir-notes.txt", 'one')
[void](WaitFor { Post $win 0x113 5; [Ui]::ItemText($win, $notes) -eq 'one' })   # WM_TIMER
Post $box 0x7B $box.ToInt64() -1   # WM_CONTEXTMENU: the notes' box brings its menu up itself
$menu = WaitFor { [Ui]::Windows($p.Id, '#32768') | Select-Object -First 1 }
[IO.File]::WriteAllText("$app\kokodir-notes.txt", 'two')
Post $win 0x113 5
Start-Sleep -Milliseconds 500
$during = [Ui]::ItemText($win, $notes)
[void](Choose '')
$after = WaitFor { Post $win 0x113 5; $t = [Ui]::ItemText($win, $notes); if ($t -eq 'two') { $t } } 5000
Check ($menu -and $during -eq 'one' -and $after -eq 'two') "the notes another window saved are not read while the notes' menu is up, but once it has closed ('$during', then '$after')"

# A key chooses from that menu, and one more from the menu that opens (5.12): T for Table, and a line's number there.
# Opened by the menu key, and by the right button, pressed and let go near the end of an empty cell: the box itself
# would go on to the next one then.
function Press([string]$keys) {   # each where the keyboard's would go: to the menu, or to the notes once it has closed
  [void](WaitFor { [Ui]::Windows($p.Id, '#32768') })
  foreach ($key in $keys.ToCharArray()) {
    $menus = @([Ui]::Windows($p.Id, '#32768'))
    $to = if ($menus.Count) { $menus[0] } else { $box }
    Post $to 0x100 ([int]$key)   # WM_KEYDOWN
    [void](WaitFor { @([Ui]::Windows($p.Id, '#32768')).Count -ne $menus.Count } 2000)   # Table's opens, or all close
  }
}
function Open-ByKey {   # VK_APPS, down and up
  Post $box 0x100 0x5D
  Post $box 0x101 0x5D
}
[void][Ui]::SendMessage($box, 7, [IntPtr]::Zero, [IntPtr]::Zero)   # WM_SETFOCUS: keys go where that is
[void][Ui]::SendMessage($box, 0xC, [IntPtr]::Zero, "name`tleft`r`nmilk`t12`r`ntea`t3")   # WM_SETTEXT
[void][Ui]::SendMessage($box, 0xB1, [IntPtr]5, [IntPtr]9)   # EM_SETSEL, "left": Cut isn't gray then, and has no T
Open-ByKey
Press 'T1'
$sorted = WaitFor { $t = [Ui]::ItemText($win, $notes); if ($t -eq "name`tleft`r`ntea`t3`r`nmilk`t12") { $t } } 5000
Check ([bool]$sorted) "the menu key, T and 1 in the notes sort a table by the column of the cell selected"
Post $box 0x100 0x31 0x40000001   # WM_KEYDOWN, a repeat of a key held; then a blank pressed, handled after it
Post $box 0x100 0x20 1
$t = WaitFor { $t = [Ui]::ItemText($win, $notes); if ($t -ne $sorted) { $t } } 5000
Check ($sorted -and $t -eq "name`t left`r`ntea`t3`r`nmilk`t12") `
  "...and the 1 held on types nothing into it, but a key pressed after it does ('$($t -replace '\s+', ' ')')"
[void][Ui]::SendMessage($box, 0xC, [IntPtr]::Zero, 'tea 12')
[void][Ui]::SendMessage($box, 0xB1, [IntPtr]::Zero, [IntPtr]6)
Open-ByKey
Press 'T1'
$t = [Ui]::ItemText($win, $notes)
Open-ByKey
Press 'L8'
[void](WaitFor { [Ui]::ItemText($win, $notes) -cne $t } 5000)
$t2 = [Ui]::ItemText($win, $notes)
Check ($t -eq 'tea 12' -and $t2 -ceq 'TEA 12') `
  "where there is no table, T and 1 type no 1 over what is selected; L and 8 make that uppercase ('$t', '$t2')"
foreach ($how in 'the menu key', 'Shift+F10') {
  [void][Ui]::SendMessage($box, 0xC, [IntPtr]::Zero, "name`tleft`r`nmilk`t12`r`ntea`t3" + "`r`n" * 60)
  [void][Ui]::SendMessage($box, 0xB1, [IntPtr]6, [IntPtr]6)   # in "left", then out of view: EM_LINESCROLL
  [void][Ui]::SendMessage($box, 0xB6, [IntPtr]::Zero, [IntPtr]40)
  if ($how -eq 'Shift+F10') { Post $box 0x7B $box.ToInt64() -1 } else { Open-ByKey }   # WM_CONTEXTMENU, as Windows does
  Press 'T1'
  $sorted = WaitFor { [Ui]::ItemText($win, $notes).StartsWith("name`tleft`r`ntea`t3`r`nmilk`t12`r`n") } 5000
  $first = [Ui]::SendMessage($box, 0xCE, [IntPtr]::Zero, [IntPtr]::Zero).ToInt64()   # EM_GETFIRSTVISIBLELINE
  Check ($sorted -and $first -eq 0) "$how opens it at the caret, scrolled into view: T and 1 sort the table there"
}
[void][Ui]::SendMessage($box, 0xC, [IntPtr]::Zero, "a`t`tb`r`nc`t`td")   # WM_SETTEXT
$at = [Ui]::SendMessage($box, 0xD6, [IntPtr]3, [IntPtr]::Zero).ToInt64() + 0x2FFFD   # EM_POSFROMCHAR, b: 3 left, 3 down
Post $box 0x204 2 $at   # WM_RBUTTONDOWN, MK_RBUTTON
Post $box 0x205 0 $at
Press 'T8'
$left = WaitFor { $t = [Ui]::ItemText($win, $notes); if ($t -eq "a`tb`r`nc`td") { $t } } 5000
Check ([bool]$left) "the right button, T and 8, Delete this column, take the column clicked, an empty one, too"

# The notes' question (5.12): a held Enter does not answer it, Cancel runs nothing, Run runs the line, and Don't ask
# again is in kokodir.ini at once. The line starts a second Kokodir, from kokodir-tools: a console program's window would
# come up on the screen, where Windows Terminal is what Windows opens for one.
function Second { [Ui]::Windows(0, $class) | Where-Object { [Ui]::Title($_) -eq 't1' } | Select-Object -First 1 }
function Ask-Run {   # the note's line run, as the notes' menu does it (kRunNoteLine); its question
  Post $win 0x111 205
  WaitFor { Boxes | Select-Object -First 1 } 5000
}
[void][Ui]::SendMessage([Ui]::GetDlgItem($win, $notes), 0xC, [IntPtr]::Zero, "second --tab=`"$files\t1`"")
$box = Ask-Run
if ($box) { Post $box 0x100 0x0D 0x40000001; Start-Sleep -Milliseconds 500 }   # WM_KEYDOWN, a repeat of a key held
$held = $box -and [Ui]::IsWindowVisible($box)
if ($box) { Post $box 0x466 2; [void](WaitFor { -not (Boxes) }) }   # TDM_CLICK_BUTTON, IDCANCEL
Start-Sleep -Milliseconds 2000
$none = -not (Second)
Check ($box -and $held -and $none) "the notes ask before a line runs; a held Enter doesn't answer, and Cancel runs nothing (asked: $([bool]$box), stayed: $held, nothing ran: $none)"
$box = Ask-Run
if ($box) { Post $box 0x471 1; Post $box 0x466 1 }   # TDM_CLICK_VERIFICATION, then IDOK
$ran = WaitFor { Second }
if ($ran) { Post $ran 0x10; [void](WaitFor { -not (Second) }) }
$kept = WaitFor { In-Ini 'AskNotes=0' } 5000
$again = Ask-Run
$ran2 = WaitFor { Second }
if ($ran2) { Post $ran2 0x10; [void](WaitFor { -not (Second) }) }
Check ($ran -and $kept -and $ran2 -and -not $again) "Run runs it, and Don't ask again is kept at once (ran: $([bool]$ran), kept: $([bool]$kept), asked again: $([bool]$again))"
Check (Close-Copy) 'after these the window closes, with exit code 0'

# Closing with four tabs asks whether to save them (5.7): Cancel leaves the window, Yes saves them and closes it.
Start-Copy ((@("$files\t1", "$files\t2", "$files\t3", "$files\sub") | ForEach-Object { "--tab=`"$_`"" }) -join ' ') 't1'
Post $win 0x10
$box = WaitFor { Boxes | Select-Object -First 1 } 5000
if ($box) { Post $box 0x111 2; [void](WaitFor { -not (Boxes) }) }   # WM_COMMAND, IDCANCEL
Start-Sleep -Milliseconds 300
$stays = [Ui]::IsWindowVisible($win)
Post $win 0x10
$box2 = WaitFor { Boxes | Select-Object -First 1 } 5000
if ($box2) { Post $box2 0x111 6 }   # IDYES
$closed = $p.WaitForExit(10000)
$links = @(Get-ChildItem "$app\Bookmarks\Tabs" -Filter *.lnk -ErrorAction SilentlyContinue).Count
Check ($box -and $stays -and $box2 -and $closed -and $links -eq 4) `
  "closing with four tabs asks: Cancel stays, Yes saves all four and closes (stayed: $stays, closed: $closed, saved: $links)"

# A folder whose name ends in a blank or a period (WSL makes them) as Home, opened from its row, alone in its folder: the
# next start opens that one (5.1, 5.4), where the plain path would name another or none.
foreach ($name in 'blank ', 'data.') {
  $in = "in_$($name.Trim(' .'))"
  New-Item -ItemType Directory "$files\$in" | Out-Null   # first: made along with it, the name would lose its end
  cmd /c "md `"\\?\$files\$in\$name`""
  Start-Copy "--tab=`"$files`"" 'files'
  Go "$files\$in"
  [void](WaitFor { [Ui]::Title($win) -eq $in -and (Ask $list 0x1004) -eq 1 })
  Post ([Ui]::GetDlgItem($win, $list)) 0x100 0x28   # VK_DOWN, then Enter
  Post ([Ui]::GetDlgItem($win, $list)) 0x100 0x0D
  $opened = WaitFor { [Ui]::Title($win) -eq $name }
  Open-Menu $homeButton
  [void](Choose 'Make this folder Home')
  Start-Sleep -Milliseconds 300
  [void](Close-Copy)
  Start-Copy '' $name
  $title = if ($win) { [Ui]::Title($win) }
  Check ($opened -and $title -eq $name) "a Home named '$name' is opened by the next start (opened: $opened, then '$title')"
  if ($win) { [void](Close-Copy) } else { $p.Kill() }
}

Check (-not (Test-Path "$env:TEMP\kokodir-crash.log")) 'no copy logged a crash or a hang'
'the end'
