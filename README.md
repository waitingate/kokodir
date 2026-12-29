# Kokodir

A small file explorer for Windows 10 and 11, with tabs, a folder tree and a
detail list. It's one portable exe of about 500 KB, written in C++ and plain
Win32. No installer, and no network code.

Get `kokodir-<version>.zip` from [Releases](../../releases) (x64). The exe isn't
signed, so Windows may warn you the first time; see [Download](#download).

![The Kokodir window: tabs, a folder tree with bookmarks and the notes under it, and the file list with two files selected](docs/screenshot.png)

## Why

Explorer freezes. Open a folder on a server that's off and it hangs for 20 to
60 seconds. A sleeping disk hangs it until the disk spins up, and another
program's icon handler can hang it too. And typing in its list only jumps to a
name.

Kokodir reads folders, icons and file types on worker threads, so the window
never waits for a disk or a server. Copy, move, delete, rename, the right-click
menus, Properties and undo are still Windows' own, so they work just as they
do in Explorer.

The layout (tabs, tree, a fast detail list) is borrowed from CubicExplorer.

## What it does

- Type in the list to filter it. Patterns like `*.pdf; *.mp4` work too, and
  Esc clears the filter.

  ![Typing tom narrows 30 files to 7, Esc shows all again, and the patterns for pdf and mp4 files leave 3](docs/filter.gif)

- Turn the mouse wheel over the tab bar to switch tabs. Middle-click a folder
  to open it in a background tab. On Windows 11 the tabs sit in the title bar.

  ![The mouse wheel turned over the tab bar: each step shows the next tab and its folder, then back again](docs/wheel-tabs.gif)

- Files go where you drop them: on a folder in the list, on a tab, or on a
  folder or bookmark in the tree. If a plain drop could move files, Windows'
  menu asks first.

  ![Files dragged over the folder plans, the tab photos and the bookmark invoices: each lights up, and the tip names it](docs/drop.gif)

  Network folders take drops too, but only once their server has answered,
  so a server that's off can't freeze the window. A folder reached through a
  symbolic link, or on a drive that rclone or a similar program mounts, is
  treated as a network folder.

- If a tab's drive goes away, the tab stays where it was, with an empty list
  and the reason in the status bar. F5 tries again. No popups.

  ![A tab on a drive that was pulled: the list is empty, and the status bar says the folder is not available and that F5 tries again](docs/not-available.png)

- Bookmarks and saved tabs are plain shortcuts in a folder next to the exe.
  Ctrl+S saves the open tabs, and Ctrl+O opens them again.

  ![After Ctrl+S, the tree shows Bookmarks, then Tabs, with the shortcuts 1 garden, 2 photos, 3 invoices and 4 Bach, cello suites](docs/saved-tabs.png)

- Details or icons: Ctrl+Shift+6 or Ctrl+Shift+3, or the button next to "…" at
  the right end of the toolbar.

  ![The photos folder as icons, the first one selected](docs/icons.png)

- Notes under the tree, for paths and commands. Keep as many notes as you
  like, each with its own title. Ctrl+Enter runs a line, and placeholders such
  as `%n` and `%f` fill in the selected files. A password in a note can be
  locked with a master password (see [Notes](#notes)), and so can whole files:
  `:lock` in a note or the address bar locks the selected ones, `:unlock`
  gives them back, and `:base64` turns them into text. See
  [Running your own tools](docs/COMMANDS.md#words-kokodir-does-itself).

  ![The notes made taller, the note titled Commands shown with two 7zr lines, an ffmpeg line and a folder, two files selected in the list](docs/notes.png)

- `kokodir .` in a terminal opens the folder you're in, and Ctrl+` opens a
  terminal in the folder shown. The address bar runs commands like Win+R.
- The Home button (Alt+Home) takes you to the folder you use most.
  Right-click it to choose which one.
- Pick files in several folders, then move or copy them all at once.
- Changes made by other programs show up within about half a second.
- Its settings, notes and bookmarks stay next to the exe, so it runs from a
  USB stick.

How fast is it? Measured with [scripts/bench.ps1](scripts/bench.ps1) on a
laptop with an Intel Core i5-1035G1, 8 GB and an NVMe SSD, on Windows 11
(2026-12-17, version 0.3.11): 0.19 s from the start until a folder of 3,000
files is on screen, and 0.20 s for 30,000 files. The window then uses 32 MB.

Left out on purpose: thumbnails, previews, search in subfolders, dark mode,
archives, dual panes and plugins. For those, right-click an empty part of the
list: the menu has Open in Explorer and Search in Explorer.

## Download

Get `kokodir-<version>.zip` from [Releases](../../releases) and unzip it
somewhere you can write to. Not Program Files: the settings and notes are
saved next to the exe. Then run `kokodir.exe` from the `kokodir` folder the zip
makes. It needs Windows 10 or 11, x64.

The exe isn't signed, so the first time Windows may say "Windows protected
your PC". Click More info, then Run anyway. Each release lists the zip's
SHA-256, so you can check your download.

Until version 0.3.12 the program was called Qoqdir. To keep what you had
there, rename `qoqdir.ini`, `qoqdir-notes.txt` and the `qoqdir-tools` folder
next to the exe to `kokodir.ini`, `kokodir-notes.txt` and `kokodir-tools`. The
`Bookmarks` folder keeps its name.

## Command line

```
kokodir [options] [folder ...]

  {folder}           open the folder in a tab (kokodir . works too)
  {file}             open its folder, with the file selected
  --tab="{folder}"   the same: --tab="D:\logs"
  -t="{folder}"      short for --tab=: -t="D:\logs" -t="C:\My Files"
  -h, --help, -?     print the help
```

With no folder, it opens your Home folder. That's your user folder, unless
you chose another one by right-clicking the Home button. In PowerShell, put
the folder after `-t=` in quotes. `kokodir --help` has the details.

## Using it

The tree starts with Bookmarks, then your user folders, then This PC. Click a
folder to open it in this tab, middle-click to open it in a new one, or
right-click for Windows' menu.

The address bar (Ctrl+L) takes a folder, a file (which it opens) or a
command. A command runs in the current folder, the way Win+R runs it. A
program named without a folder is always the one on your PATH (or in
`kokodir-tools`, see [Notes](#notes)), never a file of that name in the folder
you're in.

Folders come before files, and numbers in names sort by value, so `file2`
comes before `file10`.

Bookmarks are shortcuts in the `Bookmarks` folder next to `kokodir.exe`. To add
one, right-click a tab and choose Bookmark this folder, or Alt+drag a folder
onto Bookmarks. Subfolders group them. Saved tabs go to `Bookmarks\Tabs`;
rename that folder to keep a set. When you close a window with four or more
tabs, Kokodir asks whether to save them.

Undo is Windows' own, and Windows keeps one undo list for all programs. So to
undo a rename, move or delete, click the desktop and press Ctrl+Z.

## Notes

The notes are a plain text box under the tree. Drag files onto it to get
their paths. You can keep several notes and switch between them with the
tabs above the box; Change note title on the right-click menu names one.
Lines on that menu sorts the lines, deletes duplicates, or deletes the first or
last word or character of each line. It takes the lines selected, or all with
nothing selected. It also changes selected text to uppercase or lowercase.

In a table pasted from Excel or a CSV file, right-click a column and choose
Table. You can sort the rows by that column, where the first, the header, stays
on top, copy the column to paste it in Excel or elsewhere, move it to the
beginning or the end, delete it, or delete all the others. Commas to tabs makes
a CSV table one that Excel takes in columns, and Tabs to commas makes CSV of
one from Excel.

With the keyboard, the menu key opens that menu, and a letter or a number
chooses from it: the menu key, T, 1 sorts the table by the column you are in.

Ctrl+M hides the notes. For long lines, Ctrl+Shift+M puts the notes across the
bottom of the window, and back under the tree; without Word wrap (on the
right-click menu) they run on past the edge, and Shift and the mouse wheel
scrolls sideways. For a font whose letters are all as wide, put
`NotesFont=Consolas` under `[Window]` in `kokodir.ini` and start Kokodir
again. With `NotesFont=MingLiU`, if your Windows has it, Chinese text lines
up too.

Ctrl+Enter on a line does the same as typing it in the address bar: a folder
opens, a command runs. Kokodir asks before it runs a command or opens a file,
because text in the notes may have been pasted in or written by another
program. You can tick "Don't ask again", and `AskNotes=1` in `kokodir.ini`
brings the question back.

The notes are saved to `kokodir-notes.txt` two seconds after you stop typing,
with a page break between notes. Several windows can change them, and so can
two PCs running Kokodir from the same shared folder. A window shows what
another one saved when it comes to the front. If the notes were changed
somewhere else since this window read them, the key you type is undone and the
newer notes show up, so nothing is saved over the other window's text.

A password in a note doesn't have to stay readable. Select it, right-click,
choose Lock a text, and type a master password that only you know. The note
and the file then hold `%{lock:` and a run of letters in its place. To
get the password back, right-click those letters and choose Copy this
locked text. Kokodir remembers the master password for 10 minutes after
you last used it, and never writes it to a file. Without it nobody can open
what you locked, so keep it somewhere safe. It needs 8 characters; a longer one
is much harder to guess, such as four words that don't belong together.

This protects a password from anyone who can read the notes file: on a shared
folder, in a backup, in a scan of the drive. It doesn't protect against
someone who can change the files next to `kokodir.exe`, or against a program
running under your account. The locking is done by
[Monocypher](https://monocypher.org) (Argon2id and XChaCha20-Poly1305),
compiled into the exe; Windows' own encryption isn't used. `docs/SPEC.md`
(5.12) has the exact form with an example, so another program can open a
locked text too.

A line in the notes can also run a command on the files you select.
Placeholders in the line stand for those files:

| Write | You get |
|---|---|
| `%n` / `%f` | each selected file's name / full path (the line runs once per file) |
| `%N` / `%F` | all the names / full paths, in one go |
| `%b` | each name without its extension |
| `%e` | the first file's name without its extension |
| `%d` / `%p` | the folder you're in: its full path / its name |
| `%{%Y-%m-%d}` | today's date (and `%H%M` for the time) |
| `%{lock:…}` | a password you locked: the program gets the real one |
| `%%` | a plain `%` sign |

For example, `ffmpeg -i %n %b.mp4` converts each selected video, and
`7zr a %e.7z %N` packs them all into one archive named after the first. The
placeholders are borrowed from Linux file managers like Thunar and Nemo.

Programs you want to carry along with Kokodir, like `7zr.exe`, go in a
`kokodir-tools` folder next to `kokodir.exe`. Give Kokodir a folder of its own
for that: the tools folder isn't used while `kokodir.exe` sits directly in
Downloads or on the Desktop.

[Running your own tools](docs/COMMANDS.md) explains it all, with lines to copy
for 7-Zip, zip files, ffmpeg, ImageMagick and more, and what to know about
passwords in a command. Inside Kokodir, right-click the notes and choose
Commands and codes for a short version.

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
| Ctrl+Shift+M | notes at the bottom of the window / back under the tree |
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

The mouse's back and forward buttons work too. Hold Ctrl while you drop to
copy, Shift to move, or Alt to make shortcuts. To close a tab, click the × on
the current tab or middle-click any tab; a tab's right-click menu also has
Duplicate tab and Close other tabs. The "…" button at the right end of the
toolbar lists more commands, each with its key.

## Files and privacy

- Next to `kokodir.exe` go `kokodir.ini` (window and view settings; the only
  path in it is Home), `kokodir-notes.txt` and the `Bookmarks` folder. Nothing
  goes into the registry, and the only file of its own that it writes
  anywhere else is the crash log below.
- No network code. Kokodir never connects to the internet, checks for updates
  or sends anything. Network folders are read through Windows, the same way
  Explorer reads them.
- If it crashes or hangs, it writes `%TEMP%\kokodir-crash.log`, which stays on
  your PC. The log has the time, the version and where in the code it stopped
  (module names and offsets), and nothing about your files.
- A notes line asks before it runs a command or opens a file (see
  [Notes](#notes)).
- The master password of locked texts is kept in memory only, for 10 minutes
  after its last use or until the window closes, and a password copied from a
  locked text is marked so that Windows' clipboard history and its sync to
  other devices leave it out.

## Bugs

Open an issue with the last line of `%TEMP%\kokodir-crash.log` (it has the
version) and your Windows version. Read the line before you post it.

## Build

You need MinGW-w64 GCC 13.2 from winlibs, which comes with CMake and Ninja:
`winlibs-x86_64-posix-seh-gcc-13.2.0-mingw-w64ucrt-11.0.1-r8.zip` from
https://github.com/brechtsanders/winlibs_mingw/releases/tag/13.2.0posix-18.1.5-11.0.1-ucrt-r8.
Unpack its `mingw64` folder into `%LOCALAPPDATA%\Programs` (no admin rights
needed). Then, in PowerShell:

```powershell
$env:PATH = "$env:LOCALAPPDATA\Programs\mingw64\bin;" + $env:PATH
cmake -S . -B build -G Ninja
cmake --build build
```

That gives you `build\kokodir.exe`. `docs/BUILDING.md` covers the tests, a
build with g++ alone, and how releases are made. `docs/DEVELOPING.md` is about
the code, and `docs/SPEC.md` says what it must do.

## License

MIT, see `LICENSE`. The exe includes parts of the MinGW-w64 runtime and of
Monocypher; their licenses are in `THIRD-PARTY-NOTICES.txt`.
