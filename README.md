# Qoqdir

A small file explorer for Windows 10 and 11: tabs, a folder tree, a detail
list. One portable exe of about 430 KB, C++ and plain Win32, no installer, no
network code.

Download: `qoqdir-<version>.zip` from [Releases](../../releases), for Windows
10 and 11, x64. The exe isn't signed, so see [Download](#download) for the
first start.

![The Qoqdir window: tabs, a folder tree with bookmarks and the notes under it, and the file list with two files selected](docs/screenshot.png)

## Why

Explorer freezes. A network folder on a server that's off hangs it for 20 to
60 seconds, a sleeping disk hangs it until the disk spins up, and another
program's icon handler can hang it too. And typing in its list only jumps to a
name.

Qoqdir reads folders, icons and file types on worker threads, so the window
never waits on a disk or a server. Copy, move, delete, rename, the right-click
menus, Properties and undo are still Windows' own, so they work as in
Explorer.

The layout (tabs, tree, fast detail list) is borrowed from CubicExplorer.

## What it does

- Typing in the list filters it. `*.pdf; *.mp4` works too. Esc clears it.

  ![Typing tom narrows 30 files to 7, Esc shows all again, and the patterns for pdf and mp4 files leave 3](docs/filter.gif)

- The mouse wheel over the tab bar switches tabs. Middle-click a folder to
  open it in a background tab. On Windows 11 the tabs sit in the title bar.

  ![The mouse wheel turned over the tab bar: each step shows the next tab and its folder, then back again](docs/wheel-tabs.gif)

- Drops go where you point: a folder row, a tab, a folder or bookmark in the
  tree. A plain drop that could move files asks first, with Windows' menu.

  ![Files dragged over the folder plans, the tab photos and the bookmark invoices: each lights up, and the tip names it](docs/drop.gif)

  Network folders take drops too, once their server has answered, so a
  server that is off never freezes the window. A folder reached through a
  symbolic link, or on a drive rclone or a similar program mounts, counts as
  a network folder.

- A tab on a drive that's gone stays where it was, with an empty list and the
  reason in the status bar. F5 tries again. No popups.

  ![A tab on a drive that was pulled: the list is empty, and the status bar says the folder is not available and that F5 tries again](docs/not-available.png)

- Bookmarks and saved tabs are plain shortcuts in a folder next to the exe.
  Ctrl+S saves the open tabs, Ctrl+O opens them again.

  ![After Ctrl+S, the tree shows Bookmarks, then Tabs, with the shortcuts 1 garden, 2 photos, 3 invoices and 4 Bach, cello suites](docs/saved-tabs.png)

- Details or icons: Ctrl+Shift+6 / Ctrl+Shift+3, or the button beside
  "…" at the toolbar's right end.

  ![The photos folder as large icons, the first one selected](docs/icons.png)

- Notes under the tree for paths and commands, in several notes with their own
  titles. Ctrl+Enter runs a line, and `%n`, `%f` and friends fill in the
  selected files (see [Notes](#notes)).

  ![The notes made taller, the note titled Commands shown with an ffmpeg line and a 7z line, two files selected in the list](docs/notes.png)

- `qoqdir .` from a terminal opens the folder you're in; Ctrl+` opens a
  terminal in the folder shown. The address bar runs commands like Win+R.
- A Home button (Alt+Home) for the folder you go back to most; right-click it
  to choose which.
- Pick files in several folders, then move or copy them all at once.
- Changes from other programs show up within about half a second.
- Everything it writes stays next to the exe, so it runs from a USB stick.

Speed, measured with [scripts/bench.ps1](scripts/bench.ps1) on a laptop with an
Intel Core i5-1035G1, 8 GB and an NVMe SSD, Windows 11, 2026-12-14: from the
start to a folder of 3,000 files on screen 0.20 s, and 0.20 s for 30,000
files, the window then using 33 MB.

Not included, on purpose: thumbnails, previews, search across subfolders, dark
mode, archives, dual panes, plugins. The right-click menu has Open in Explorer
and Search in Explorer for those.

## Download

Get `qoqdir-<version>.zip` from [Releases](../../releases), unzip it somewhere
you can write to (not Program Files: settings and notes are saved next to the
exe), and run `qoqdir.exe` in the `qoqdir` folder it makes. Windows 10 or 11,
x64.

The exe isn't signed, so Windows may say "Windows protected your PC" the first
time: More info, Run anyway. Each release lists the zip's SHA-256.

## Command line

```
qoqdir [options] [folder ...]

  {folder}           open the folder in a tab (qoqdir . works too)
  {file}             open its folder, with the file selected
  --tab="{folder}"   the same: --tab="D:\logs"
  -t="{folder}"      short for --tab=: -t="D:\logs" -t="C:\My Files"
  -h, --help, -?     print the help
```

With no folder it opens your Home folder (your user folder, or another one you
set by right-clicking the Home button). In PowerShell, quote the folder after
`-t=`. `qoqdir --help` has the details.

## Using it

The tree starts with Bookmarks, your user folders, then This PC. Click a folder
to open it here, middle-click for a new tab, right-click for Windows' menu.

The address bar (Ctrl+L) takes a folder, a file (opens it) or a command, run in
the current folder the way Win+R runs it. A program named without a folder is
always the one on your PATH, never a file of that name in the folder.

Folders sort before files, and numbers in names sort by value (`file2` before
`file10`).

Bookmarks: shortcuts in the `Bookmarks` folder next to `qoqdir.exe`. Add one
from a tab's right-click menu (Bookmark this folder) or by Alt+dragging a
folder onto Bookmarks. Subfolders group them. Saved tabs go to
`Bookmarks\Tabs`; rename that folder to keep a set. Closing a window with four
or more tabs asks whether to save them.

Undo: Windows keeps one undo list for all programs, so to undo a rename, move
or delete, click the desktop and press Ctrl+Z.

## Notes

A plain text box under the tree. Drag files onto it to get their paths. Keep
several notes; the tabs above switch between them, and Change note title on
the right-click menu names one. Sort A to Z / Z to A sorts lines. Ctrl+M hides
the notes.

Ctrl+Enter on a line does what typing it in the address bar does: a folder
opens, a command runs. Before running a command or opening a file Qoqdir asks,
since text in the notes may have been pasted in or written by another program.
"Don't ask again" turns that off (`AskNotes=1` in `qoqdir.ini` turns it back
on).

The notes are saved to `qoqdir-notes.txt` two seconds after you stop typing,
with a page break between notes. Several windows can change them, and so can
two PCs running Qoqdir from the same shared folder. A window shows what another
saved when it comes to the front. If you type in notes that were changed
elsewhere since this window read them, that key is undone and the newer notes
show, so nothing is saved over the other window's text.

A line in the notes can also run a command on the files you select.
Placeholders in it stand for those files:

| Write | You get |
|---|---|
| `%n` / `%f` | each selected file's name / full path (the line runs once per file) |
| `%N` / `%F` | all the names / full paths, in one go |
| `%b` | each name without its extension |
| `%e` | the first file's name without its extension |
| `%d` / `%p` | the folder you're in: its full path / its name |
| `%{%Y-%m-%d}` | today's date (and `%H%M` for the time) |
| `%%` | a plain `%` sign |

For example, `ffmpeg -i %n %b.mp4` converts each selected video, and
`7zr a %e.7z %N` packs them all into one archive named after the first.
Programs you want to carry along with Qoqdir, like `7zr.exe`, go in a
`qoqdir-tools` folder next to `qoqdir.exe`, with Qoqdir in a folder of its
own (not directly in Downloads or on the Desktop). These are the same
placeholders Linux file managers like Thunar and Nemo use.

[Running your own tools](docs/COMMANDS.md) explains it all, with examples to
copy for 7-Zip, zip files, ffmpeg, ImageMagick and more. Inside Qoqdir,
right-click the notes and choose Commands and codes for a short version.

## Keys

| Keys | Action |
|---|---|
| Ctrl+T / Ctrl+W | new tab (on Home) / close tab |
| Ctrl+Shift+T | reopen the tab closed last |
| Ctrl+S / Ctrl+O | save the tabs / open the saved tabs |
| Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+1 to 9 | switch tab |
| Ctrl+Shift+PgUp / PgDn | move the tab left / right |
| Ctrl+L, Alt+D, F4 | address bar |
| Ctrl+F, F3 | filter box (or just type in the list) |
| F5, Ctrl+R | refresh |
| Ctrl+H | show or hide hidden files |
| Ctrl+B | show or hide the folder tree |
| Ctrl+Shift+3 / Ctrl+Shift+6 | icons / details |
| Ctrl+M | show or hide the notes |
| Ctrl+Enter in the notes | open or run the caret's line |
| Ctrl+S in the notes | save the notes now |
| Ctrl+PgUp / PgDn in the notes | previous / next note |
| Ctrl+` | terminal in the folder (Windows Terminal, or cmd) |
| Alt+Left / Alt+Right / Alt+Up | back / forward / up |
| Alt+Home | Home folder |
| Tab, Shift+Tab | move between address bar, filter, tree, notes, list |
| Enter / Ctrl+Enter | open / open in a background tab |
| Backspace | up |
| Delete / Shift+Delete | recycle / delete for good |
| F2 | rename |
| Ctrl+Shift+N | new folder |
| Ctrl+A | select all |
| Ctrl+C / Ctrl+X / Ctrl+V | copy / cut / paste |
| Ctrl+Shift+C | copy as path |
| Alt+Enter | properties |
| Esc | clear the filter |
| Ctrl+Backspace | delete the word before the cursor |
| F1 | key list |

The mouse's back and forward buttons work. Drop with Ctrl to copy, Shift to
move, Alt for shortcuts. The current tab's × or a middle-click closes a tab,
and a tab's right-click menu has Duplicate tab and Close other tabs. "…" at the
toolbar's right end lists what has no button, with its key.

## Files and privacy

- Next to `qoqdir.exe`: `qoqdir.ini` (window and view settings, never paths
  but Home), `qoqdir-notes.txt` and the `Bookmarks` folder. Nothing goes to the
  registry or AppData.
- No network code: Qoqdir itself never connects to the internet, checks for
  updates or sends anything. Network folders are read through Windows, as
  Explorer reads them.
- If it crashes or hangs, it writes `%TEMP%\qoqdir-crash.log`, which stays on
  your PC. It holds the time, the version and where in the code it stopped
  (module names and offsets), nothing about your files.
- A notes line asks before it runs a command or opens a file (see
  [Notes](#notes)).

## Bugs

Open an issue with the last line of `%TEMP%\qoqdir-crash.log` (it has the
version) and your Windows version. Read the line before you post it.

## Build

You need MinGW-w64 GCC 13.2 from winlibs, which comes with CMake and Ninja:
`winlibs-x86_64-posix-seh-gcc-13.2.0-mingw-w64ucrt-11.0.1-r8.zip` from
https://github.com/brechtsanders/winlibs_mingw/releases/tag/13.2.0posix-18.1.5-11.0.1-ucrt-r8.
Unpack its `mingw64` folder into `%LOCALAPPDATA%\Programs` (no admin rights
needed), then in PowerShell:

```powershell
$env:PATH = "$env:LOCALAPPDATA\Programs\mingw64\bin;" + $env:PATH
cmake -S . -B build -G Ninja
cmake --build build
```

That gives `build\qoqdir.exe`. `docs/BUILDING.md` has the tests, a build with
g++ alone, and how releases are made. `docs/DEVELOPING.md` is about the code,
`docs/SPEC.md` is what it must do.

## License

MIT, see `LICENSE`. The exe includes parts of the MinGW-w64 runtime; their
license is in `THIRD-PARTY-NOTICES.txt`.
