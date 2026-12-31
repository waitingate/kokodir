# Kokodir specification

What Kokodir does and how it must behave, in enough detail to rebuild it from an
empty folder. There's no code here and no required design: use the simplest
one that meets every rule.

A build is judged against sections 4 (behavior) and 7 (tests).

## 1. What Kokodir is

A light, fast, reliable file explorer for Windows 10/11, meant to replace
Explorer for everyday work and to be started from Windows Terminal. The idea
(tabs, a folder tree, a fast detail list) comes from CubicExplorer, but it is a
new and much smaller program.

Priorities, in order:

1. Reliable: it never freezes, never loses a tab, never shows surprise popups,
   never damages or loses files.
2. Simple: little code, simple logic, few moving parts. Avoid bugs by design
   instead of patching them one by one. When in doubt, leave a feature out.
3. Fast: faster than Explorer to start, to open folders and to filter.
4. Easy to use: keyboard first, Explorer's shortcuts, nothing new to learn.
5. Portable and easy to maintain: one exe, nothing installed, readable code.

## 2. Working rules

- Keep it small. One clear mechanism beats several special cases. If a rule here
  would take a lot of code, look for a simpler rule first.
- No features that aren't in this document (section 6 lists what is left out
  on purpose).
- Let Windows do the file work. Copy, move, delete, rename, paste, context
  menus, Properties, Open With, icons and type names all come from the Windows
  shell, so they behave exactly as in Explorer: progress windows, conflict
  questions, undo, Recycle Bin. No copy engine or menu entries of our own for
  these. The words of 5.14 are none either: a fixed few, they make a new file
  from a file, copy, move, rename and delete nothing of the user's, and take
  no options.
- Tests never touch the desktop: no global keystrokes or mouse input, no taking
  the focus, no dialogs, no sounds. They drive the app from inside its own
  process, and never close windows or delete files they didn't create. The one
  exception is the command-line checks' message boxes (the help boxes: with no
  terminal, F1's and the notes' Commands and codes; and `-x`'s, 7.3), which
  only a box can show: each comes up with Windows' sound and is closed at once.
- Run every check (8) before calling a change done. For a bug, first add a test
  that fails, then fix it.

## 3. Hard constraints

- Platform: Windows 10 and 11, x64, native Win32 UI (standard Windows controls,
  so it looks like part of Windows). No web view, no UI framework, no .NET, no
  runtime to install.
- Language: C++ (see 3.1). Tools: MinGW-w64 GCC 13 with CMake and Ninja, run
  from its own folder. Nothing installed system-wide, no Visual Studio. One
  part is plain C, so that another program can take it as it is: the lock of
  5.12, and the locked file and the base64 of 5.14 (`lock.c`, with no system
  or library call) and,
  under it, Monocypher
  4.0.3 (`monocypher.c`), the only code of others compiled in, kept unchanged.
  No encryption of Windows' is called.
- Output: one `kokodir.exe`, statically linked, no DLLs next to it, well under
  1 MB. Its embedded manifest asks for per-monitor DPI awareness (v2), long
  paths and the modern common controls.
- Portable: everything it writes is next to the exe:
  - `kokodir.ini` for settings, created on the first save. In a read-only folder
    nothing is saved, and that is not an error.
  - `Bookmarks\`, created at start if missing.
  - `kokodir-notes.txt` for the notes (5.12), created at start if missing.
  - Nothing in the registry or AppData. The one exception is the crash log in
    `%TEMP%` (4.10).

  It reads one more folder there, never made by it: `kokodir-tools\`, programs a
  command finds by name (5.3); none while the exe is directly in Downloads or
  on the Desktop.
- Names: "Kokodir" in window titles and messages, lowercase `kokodir` in file
  names (`kokodir.exe`, `kokodir.ini`, `kokodir-*.log`).
- Unicode everywhere: file names in any language show, sort, rename and open
  correctly. Paths over 260 characters never crash or hang the app; they work as
  far as Windows allows (its long-path setting is off by default, and Explorer
  can't open such folders either).

### 3.1 Runtime checks
The build stops loudly on a memory mistake instead of running on: GCC's library
checks (`_GLIBCXX_ASSERTIONS`) and its signed overflow trap stay on.

## 4. Behavior rules

What the user sees. Each rule must hold in every situation.

### 4.1 Never freeze
- The window keeps answering while any folder is read, however slow: a sleeping
  USB disk, a slow NAS, a share that never answers (Windows can take 20 to 60 s
  to give up). A key or click reacts at once (well under 100 ms), Enter on such
  a path too.
- That covers every place a path is touched: opening a folder, the address bar
  (looking up a typed command's program on the PATH), the tree, a shortcut to a
  network folder, icons on a slow disk, refreshes, a new folder (made on a
  worker).
- Files dragged over a tab, the list, a folder's row or a tree folder whose
  folder isn't on one of this PC's own drives are accepted only once a worker
  has found that server answering. It's asked the first time the drag comes
  over; until it answers, or if it never does, the drop is refused; one its
  server says isn't there is asked no more in that drag. In the list the folder
  shown is asked first and a row after it, so a drag over a share that is off
  asks it once, not once per row crossed. The folder's drop target, which must
  answer a drag at once, is fetched on the window thread. A shortcut on the
  network is never read for a drop (that waits on its server).
- Paste, Copy, Cut, the menus, Properties, a drag out and the end of a rename
  talk to the shell on the window thread. For a folder not on this PC's drives,
  a worker asks its server first, 1 s at most; if it's late, the status bar
  says "Can't reach \\server\share" and the command isn't done. On This PC the
  selected drives' servers are asked the same way ("Can't reach Z:\").
- Yes to "Save these tabs?" (5.7) first asks each network tab's server and the
  Tabs folder's, on workers, 3 s at most (Windows calls a window not responding
  after 5). One that is silent by then keeps the window open and is named.
  Ctrl+S asks the same before writing, so a close, which waits up to 3 s for a
  Ctrl+S save still running, never waits on a server.
- A file in a network folder is opened only after a worker has found it there.
- A path through a symbolic link counts as on the network for all of the above:
  a link on this PC's drive can lead to a share (`mklink /D C:\nas
  \\nas\share`). A junction can't, and stays this PC's. So does a drive a
  program serves (rclone, WinFsp, Dokan), which Windows calls a fixed disk:
  only a drive with a file system of Windows' own (NTFS, ReFS, FAT, exFAT, UDF,
  CDFS) is this PC's.
- A load taking more than about a quarter second shows "Loading…" until it
  arrives or is replaced. Then the earlier message comes back ("Refreshed" after
  F5), unless the tab moved.
- File type names and icons are fetched on the loader thread too. A type's icon
  handler (another program's DLL) can hang, and then it hangs the load, not the
  window (Explorer hangs). Drawing a row asks Windows nothing.
- Known limit: after a load, the folder's time is read and its watch set up on
  the window thread, and opening a shortcut reads the .lnk there. A server that
  stops answering at exactly that moment holds the window for Windows' timeout
  (about 20 s), and so does one that stops between a worker's answer and a drop
  or save. A server that is off from the start never does: the load fails on
  the loader thread. The notes' file (5.12), next to the exe, is read on the
  window thread when the window comes to the front, when the notes get the
  focus and at the first change after a read or save, and written there at
  each save. The key of a locked text (5.12) is made there too: about 35 ms
  for each one locked or opened.

### 4.2 The newest request wins
- A new navigation (another folder, Back, another tab) replaces any load still
  running; the old result is ignored when it comes. The one exception is a tab
  switch's own read when a move takes over from it (below).
- A tab's folder, history and title change only once the new folder has
  loaded. A failed or slow load never leaves a tab half updated.
- A move that takes over from a tab switch lets the switch's read finish. The
  tab shows what it finds, own icons included, as the switch would have, and
  the move continues from that folder. If the move fails first, the tab keeps
  loading until that read is back, with the move's error showing, an automatic
  refresh waiting and the folder not read a second time. A message shown in the
  meantime stays, so does the address bar's text (5.3), and a read that comes
  back with an error shows the tab not available.
- Refreshes never pile up: F5 while the folder still loads starts nothing, so
  holding F5 on a slow share starts one load. A held Backspace, Alt+Left,
  Alt+Right, Alt+Up or Alt+Home doesn't repeat while the folder it went to
  loads: one folder at a time.
- An automatic refresh (the folder changed on disk) never cancels a navigation
  or interrupts a rename; it waits.
- A rename box that is open when a move lands goes away with the rows, and the
  name typed so far is dropped as if by Esc (the move closed it, not the user).
  The same happens when Ctrl+O's saved tabs come in, when a typed path turns
  out to be a file to open, when a file on a server opens once its server has
  answered, when a failed move brings back the filter it
  cleared (5.4), when New folder's reply clears the filter (5.8), and when the
  window closes (its question, 5.7, would take the focus and give the file that
  name).

### 4.3 Tabs keep their folder
- A tab never changes its folder by itself, with one exception: if its folder
  has become a file (a refresh or tab switch finds one there), it shows the
  file's folder with the file selected, as a tab made on a file does.
- If the folder is unavailable (deleted, drive removed, network not connected
  yet), the tab stays on it with an empty list, and the status bar says
  `"<folder>" is not available: <Windows error text>   (F5 tries again)`.
  When the folder is back, F5 shows it and the message goes away.
- While a folder is unavailable there is nothing to act on: paste, new folder
  and the empty-space menu do nothing, its tab takes no drops, and none of them
  waits on the unreachable server (asking Windows about one can block for 20 to
  40 s).
- Going to a folder that can't be opened (typed, Back, a link) doesn't move the
  tab. It stays where it was, the status bar shows the error, and it beeps.
- A history entry whose folder is gone is dropped when Back or Forward fails on
  it, so Back and Forward can get past it.

### 4.4 No surprise windows
- No message boxes of our own for errors: errors go to the status bar with a
  short beep. The only dialogs are Windows' own for file operations the user
  started (progress, overwrite questions, confirming a permanent delete,
  Properties, Open With), the help (F1's keys, the command line's, and
  Commands and codes on the notes' menu), and
  these questions: before closing a window with four or more tabs (5.7), before
  opening many files (5.4), before a line of the notes runs a command or opens
  a file, and before any line runs more than 15 times or works on a whole drive
  (5.12); and the lock's boxes: the text to lock, the master password (5.12) and
  a password for files (5.14).
- When Windows finds nothing to rename or delete (a file gone, but listed still
  from a share's cache, 4.5), it shows no window: the status bar says so ("Not
  renamed: Windows can't find ...", "Not deleted: Windows can't find what was
  selected"). So it does for the menu, Properties or a drag of one ("Windows
  can't find what is selected").
- An unreachable place never brings up a Windows "can't access" window. For
  example, a shortcut to a folder on a server that is off gives the status
  message and is not handed to Windows.
- Folders always open in Kokodir, never in an Explorer window. That includes the
  context menu's Open and Open in new window, shortcuts, and a shortcut's Open
  file location (the target's folder, with the target selected).

### 4.5 Live but calm
- Changes by other programs (files created, deleted, renamed, changed) show up
  by themselves within about half a second, keeping the selection (and the item
  Shift selects from), focus and scroll position. A burst of changes causes one
  refresh, not hundreds, and the watch stays while the same folder is shown.
- When another folder is shown, a refresh asked for the old one is dropped,
  unless the old folder's own changes asked for it and it is inside the new
  one. A notice the old watch sent before it went reads nothing.
- A change made while the folder was still being read is caught too: the
  folder's modified time is compared once the watch is in place.
- A share can answer from Windows' cache for minutes after it told of a
  change (Samba's directory leases: a file made on the server took 4 minutes
  to show). So when a notice about an item in the folder brings a read that
  shows nothing new, the folder is read again after 2, 4, 8 and 16 s and then
  every 30 s, until a read shows a change or 10 minutes have passed; showing
  another folder ends it. A notice about the parent folder, or one that comes
  within 2 s of a read again that showed a change (that read showed it),
  starts none. A folder's first read comes before its watch, so neither it
  nor a read of the folder shown before counts.
- If another program deletes or renames the shown folder itself, the tab
  notices and shows the "not available" state (4.3).
- Plugging in or removing a drive updates the tree and This PC.

### 4.6 Selection and focus
- Going up (or back to a parent) selects the folder you came from.
- After a delete, the item that followed the deleted ones is selected, if the
  list is still on their folder and nothing was selected there meanwhile. A
  folder shown since, even the same one again, keeps its own selection. A held
  Delete deletes once: its repeats leave that item alone.
- After creating or renaming an item, that item is selected. One renamed to a
  name the filter hides leaves the list: the status bar says so, and the item
  in its place takes the focus. A new folder is selected with its name box
  open, if the list stayed on its folder while it was made (as after a delete).
  The box waits until the folder is made and read (a slow share), and only
  opens if the user hasn't started typing in another box in the meantime (a
  rename, a note's title), and no question is up.
- Something in the list always has the keyboard focus, so the arrow keys work
  at once.
- Switching tabs brings back each tab's selection, focus and scroll position;
  the list jumps there without Windows' smooth-scroll glide.
- When the window is activated again, the focus goes back where it was.

### 4.7 Fast with big folders
Targets on an ordinary SSD laptop with a folder of 10,000 files (faster is
fine):
- Open and show the folder: under 1 s.
- Filter as you type: under 0.1 s per key.
- Sort by any column: under 0.1 s. Names are compared by sort keys made once
  per name, in Explorer's order. A folder is sorted as it is read, off the
  window thread.
- Copy all 10,000 selected files to the clipboard (Ctrl+C): under 3 s. A drag,
  Delete or the menu on them: a few seconds at most.
- The copy or delete itself runs at Windows' speed, and the window keeps
  answering.
- The window shows well under a second after start (the first folder's rows
  after about 0.2 s): the first read runs while the controls are made, and the
  Bookmarks watch, the address bar's completion and the folder's own watch wait
  until its rows are drawn.
- A tree folder with 20,000 subfolders (`C:\Windows\WinSxS`) is filled a part
  at a time, about 30 ms of work each, so the window never waits half a second
  (with an antivirus hooking every insert, 10,000 at once held it 1.3 s).
- A folder full of programs only reads the own icons of the rows on screen
  (5.4): reading all 700 of `C:\Windows\System32` at once took 2 s of CPU.
- A read stops past 4,000,000 items, far past any real folder, and the folder
  shows as not available with Windows' "not enough memory": a server or file
  system that lists without end (a loop) would take all the memory there is.

### 4.8 Never lose data
- Delete goes to the Recycle Bin. Shift+Delete deletes for good, after Windows'
  own question.
- Renaming to an empty name, or to the same name, does nothing.
- Files dropped back on the folder they are in do nothing, whatever key is held
  and wherever the drag comes from (this window, another Kokodir window,
  Explorer). So does a folder dropped on itself or on a folder inside it.
  Dropped on a folder in it, files go into that folder (5.8). A drag that can
  only make shortcuts is let through: a shortcut can go anywhere.

### 4.9 Quiet
- It beeps only for user errors (a bad path, an impossible action), and never
  in the self-test.
- A message that turns a command or a notes change down says what to do
  instead, after its reason: "%f needs a selected item: select one in the
  list first", "Not run: cmd and WSL can't start in a network folder, nor a
  shell's line with codes, which may start them; open it through a drive
  letter". Where this document quotes one, it gives the reason.
- Background work started from Kokodir (copies, Properties windows, saving the
  tabs, a delete, a new window, a terminal or command being started) may finish
  after the main window closes. Closing the window doesn't kill it.

### 4.10 Crashes
- On an internal bug the program stops at once instead of running on with
  corrupt memory. When it can, it writes the reason to
  `%TEMP%\kokodir-crash.log` on one line, after the time and the version: the
  fault's address, the failed check, or the exception a library error would
  have thrown, with its type and message. A fault inside a DLL (another
  program's shell extension, say) stops it and is logged the same way, on any
  thread. A buffer on the stack written past its end stops it as its function
  returns, before the return address it ran over is used (a guard value beside
  each array, as MSVC's /GS puts there).
- Another program's message is never taken for one of Kokodir's own replies.
  Programs broadcast numbers in the range the window uses for its workers'
  replies, with anything in them, so the window only takes the object a reply
  carries when its own worker handed that object over. A reply with no object,
  only a result (Ctrl+S, a bookmark, a terminal, a new window), is marked as
  its worker's own.
- A window that answers nothing for 5 s (Windows calls it not responding) gets
  a line in the same log saying where its thread is: each stack frame as an exe
  offset or a DLL name (in UTF-8, whatever its letters), so a hung shell
  extension names itself. The program goes on; one line per hang. On an ARM64
  PC, where the x64 exe runs emulated, the walk can't get past Windows' own
  code there, and the line names only that.
- Long use leaves nothing behind: opening folders and tabs over and over
  doesn't pile up handles, GDI or USER objects (Windows allows a program 10,000
  of each kind of window object, and then drawing fails).

## 5. Features

### 5.1 Window layout, top to bottom
As in Windows' File Explorer, the tabs come first, above the toolbar.
1. The tabs, with a "+" button at the right for a new tab (5.7), flat like the
   toolbar buttons. On Windows 11 they are the title bar, as in Explorer:
   Windows' own minimize, maximize and close buttons follow "+" at the right
   end, on a frame in the tab bar's gray, and the row is as tall as those
   buttons. Where there is no tab and no button, the row is title bar: a drag
   there moves the window, a double-click maximizes it, a right-click gives the
   window menu, and its top edge resizes the window. A middle-click on the bar
   right of the tabs opens a new tab, like "+". After "+", a space half a
   caption button wide stays title bar, however many tabs there are.
   Maximized, the buttons work right up to the top edge of the screen, and
   close also in the corner where the mouse stops. Windows 10, which can't
   colour a caption, and a high-contrast theme keep the normal title bar above
   the tabs; there a double-click or middle-click on the empty part of the tab
   bar opens a new tab.
2. Toolbar: Back, Forward, Up, Refresh and Home buttons (Explorer's icons from
   Windows' icon font, as tall as the text; Refresh does what F5 does, and
   selects nothing), the
   address bar (stretches), the filter box (120 pixels wide at 100% scaling),
   the view button, icons or details (5.4), and at the right end "…" (More).
   More opens a menu of what has no button, for those who don't know the keys:
   New tab, Reopen closed tab, Save tabs, Open saved tabs; New folder, Copy as
   path, Open a terminal here; Hidden files, Folder tree, Notes, each with a
   check while shown, and Notes at the bottom, with a check while that is
   their place (5.12); Keyboard shortcuts. Each line shows its key and does just
   what the key does, on the list. The buttons are flat like Windows' toolbars:
   just the icon on the window's gray. Under the mouse a button is GitHub's
   hover gray, RGB(239, 242, 245), in a frame of its border gray, RGB(209, 217,
   224), and pressed it is all the border gray (a high-contrast theme keeps its
   own look). While empty, the filter box shows a small pale funnel from the
   same icon font at its right end, quieter than a word; typing hides it. Home
   (and Alt+Home) opens the Home folder in this tab: the user folder, unless
   another was chosen on the Home button's right-click menu. "Make this folder
   Home" takes the folder shown (not This PC, nor a tab whose folder is
   unavailable); "Reset Home to user folder" goes back (grayed out when it
   already is). The status bar says what Home is now. The choice is saved in
   `kokodir.ini` at once (5.11); other windows open at the time keep their own
   Home until they restart.
3. The folder tree on the left with the notes under it (5.12), a splitter, and
   the file list on the right. Ctrl+B hides the tree, the notes under it and
   the splitter (5.5). Ctrl+Shift+M puts the notes across the bottom of the
   window instead, under the tree and the list (5.12).
4. Status bar: item counts and selection size on the left, messages on the
   right.

The window title is just the folder's name (`This PC` for This PC), as in
Explorer; the window's icon says which program it is. Both show on the taskbar
and in Alt+Tab, and when the tabs are in the title bar, only there. Back,
Forward and Up are disabled when they can't do anything. Each of the seven
buttons and the filter box has a tooltip with its name and key, if it has one
("Back (Alt+Left)", "Filter (Ctrl+F)"), and screen readers read the same name.

### 5.2 Look
- GitHub's light colours: the list, the tree and the notes are white, and
  around them (the toolbar, the gaps between the panels, the current tab)
  GitHub's light gray, RGB(246, 248, 250) (`#F6F8FA`). Windows' own controls
  keep theirs: the light blue of a selected row or node, the white of the
  address and filter boxes, the status bar's gray. No dark mode. A
  high-contrast theme's colours replace these, also when the theme is turned
  on while Kokodir runs.
- A pale line, GitHub's RGB(223, 228, 233), runs under each row of the file
  list so the eye can follow a row across the columns. Horizontal only, and
  none below the last row. A selected or hovered row has none (its own frame
  marks it), and neither has the focused row while Windows shows its dotted
  focus frame (it hides it until a key is pressed). The same line runs under
  the column header as far as its columns go. In a high-contrast theme it uses
  the theme's gray text colour.
- Kokodir draws the file list's rows itself, pixel for pixel as Windows draws
  them: the theme's look for a selected, hovered or highlighted row, its icons,
  margins, kerning, and "…" where text is cut. Windows' own drawing laid out
  every cell's text again on every paint, most of the cost of a page.
- A line in the same pale colour marks where the panels meet: one between the
  tree and the notes, and one between those and the file list, each in the
  middle of the gap. With the notes at the bottom (5.12), the line above them
  runs across the window and the other ends at it. No line next to a hidden
  panel.
- All tabs have the same width: 150 pixels at 100% scaling while they fit, then
  all narrower together as more open, down to 80. Past that the bar scrolls,
  with arrows at its right end. Switching tabs (wheel, click, key) changes only
  the two names the bullet moves between, and the bar scrolls only as far as
  needed to show that tab whole. No other tab moves or is redrawn, so a fast
  wheel leaves the names readable.
- Kokodir draws its two tab bars (folders and notes) itself, in Explorer's
  style; Windows' plain tabs drew the current one hardly whiter than the others.
  The bar is a darker gray, RGB(230, 234, 239), and continues behind "+". The
  other tabs sit on it with their names in GitHub's muted gray, RGB(89, 99,
  110), lighter than the current tab's black and still clear on the bar. The
  current tab is outlined in GitHub's border gray, RGB(209, 217, 224), and
  joined to what is below it, in that colour: the toolbar's gray for folder
  tabs, the notes' white for note tabs. Its name starts with a bullet ("•"), the
  way Windows' menus mark the chosen option. A high-contrast theme's colours
  replace these. While files are dragged over another tab, that tab shows as
  current, to show where they'll go.
- Tab captions are folder names, left-aligned; long ones are cut with "…".
- The list and tree use Explorer's visual style and the system font at the
  current DPI. Everything scales correctly when the window moves to a monitor
  with a different DPI (fonts, row heights, column widths). The list's column
  header is Windows' own on GitHub's light gray, RGB(246, 248, 250): Windows
  paints it white, and Kokodir turns that white gray, leaving the black names
  and the sort arrow above them. As in GitHub's file list, Date, Type and Size
  are written in gray, RGB(89, 99, 110), and the names in black, so the names
  stand out. In a high-contrast theme, the theme's colours.
- The list's rows and the tree's nodes are 5 pixels taller (at 100% scaling)
  than Windows makes them for the font and icons, so they look less cramped;
  the icon and text stay centered in the row.

### 5.3 Places and paths
- A location is a folder path (local, `D:\`, or UNC `\\server\share\...`) or
  This PC, which lists the drives with label and icon, and as their Type
  "<drive type> · <free> free of <total>". The address bar shows the full path,
  or "This PC".
- The address bar accepts:
  - a folder path: opens in this tab; a file path: Windows opens the file and
    the tab stays;
  - `%VARIABLES%`, `/`, quotes and blanks around the text, `D:` (`D:\`),
    `D:work` (`D:\work`, from the root, never a folder Windows remembers for the
    drive), "This PC", and `..` inside a path;
  - `..` (up), or a subfolder's name: opens in this tab. A shortcut's name there
    counts as its path, so one to a folder opens it here too;
  - a path from the root without a drive (`\Windows`): on the current folder's
    drive or share, as in Explorer;
  - a path starting with `\\?\` or `\\.\`: the same folder, shown the plain way,
    unless it has no plain way (a volume's `\\?\Volume{...}\`, or `\\?\` with a
    name ending in a period or blank, which the plain way would rename; after
    `\\.\` Windows drops that ending anyway). `.` and `..` there go by name,
    never past the root; going up from the root uses the plain way where there
    is one (up from `\\?\C:\data.` is `C:\`, with `data.` selected);
  - anything else runs as a command, as the Run box (Win+R) would (`cmd`,
    `notepad file.txt`, a web address), in the current folder, with
    `%VARIABLES%` expanded. On This PC, or while the tab's folder isn't shown,
    it runs in the home folder (Windows would give it System32). If it can't
    run: `Can't find "<text>": check its name, or put the program in
    kokodir-tools` (5.3 has the message while there is no kokodir-tools) and a
    beep; if Windows doesn't start a program or document
    found (a no to its question, a file it can't run, a kind no program
    opens): `Couldn't start "<text>":` and Windows' reason. A line whose
    program, as found on the PATH, is cmd, a .bat or .cmd file (`npm` is one),
    wsl, a WSL distribution's launcher (`ubuntu`), WSL's bash (System32's) or
    gsudo, which may go through cmd, doesn't run in a network folder
    (`\\server\share`), nor a line with codes whose program is any shell or
    launcher (5.12), which may start one (`sudo cmd ...`, `powershell -c
    npm ...`): cmd would go on in C:\Windows and WSL in a folder of its own,
    the names it was given meaning files there ("Not run: cmd and WSL can't
    start in a network folder, nor a shell's line with codes, which may start
    them; open it through a drive letter"). Git's bash, as the line's program
    without codes, takes a network folder as it is.
    A line with codes (5.12) whose program is a console one closes its
    window as it ends, and what it said goes with it (7zr, ffmpeg; a .bat or
    .cmd file, a .py file python runs: the program that really runs counts).
    So its runs go one after another, each once the one before has ended:
    `7zr a %e.7z %n` adds the files to one archive in turn, where runs side
    by side would collide, and 16 files for ffmpeg are converted one at a time.
    The address bar is free again once the first run has started. A run that
    ends with an exit code other than 0 doesn't stop the rest, and once they
    are over the status bar says so, without a beep, as it may be no error
    (robocopy ends with 1 when it copied): "7zr.exe ended with code 2", or for
    several runs "7zr.exe ended with code 2 in 1 of 5 runs" (the first error's
    code; Windows' own in hex, "0xC0000005"; `exit(-1)` as -1). A run its
    user stops (Ctrl+C, or its window closed: code 0xC000013A, or 255 from
    7-Zip and ffmpeg, which catch it) is no error, and stops the runs not
    started yet ("7zr.exe was stopped at run 3 of 16: the rest were not
    started"); so does a run that doesn't start ("7zr.exe didn't start for run
    3 of 16: ...", or with Windows' reason: "Run 3 of 16 didn't start: The
    operation was canceled by the user; the rest were not started"), and
    errors before it are told with it ("...; before it,
    code 2 in 1 of 2 runs"). Not a run of `cmd /k` or `powershell -NoExit`
    (cmd's own `/k`, before its command; `-NoExit` anywhere in the line,
    `-noe` too), whose window stays open to be read: closing it is its end,
    and the next run starts. 255 is a stop only from 7-Zip and ffmpeg, also
    through a cmd or a batch file whose line names them (`cmd /c 7zr ...`):
    ssh ends with it when it can't connect.
    Closing the window while a line with codes and several runs still has runs
    to start (from the Enter until the last has started) leaves it open, once,
    and once more for a line begun since: "A line is still starting its runs:
    closing again stops those not started yet"; the run going on goes on by
    itself. A line without
    codes (`cmd`, `python`, `ssh host`: programs to talk to) isn't waited for,
    and nor is a program with a window of its own, which shows its errors
    itself and opens together with the others (Explorer started on a folder
    ends with 1 all the same).
    While a tab switch is reading the tab's folder, Enter on anything but a
    full path or `..` waits until the folder is shown (until then a subfolder's
    name can't be told from a program's), then continues. It is dropped by
    going anywhere, the read failing, Esc, or moving on (the address bar no
    longer holding the text, or the focus gone; from the notes, for a notes
    line).
    Text that starts with a full path is a path: `"C:\Tools\app.exe" file.txt`
    doesn't run (the path alone does). A program named without a folder (`cmd`,
    `code`) is the one on the PATH, found the way the Run box finds it, else
    the one in the `kokodir-tools` folder next to the exe; never a file of that
    name in the current folder, where Windows would look first. The
    `kokodir-tools` folder holds only what the user put there (`7zr.exe`), so a
    notes line can use it wherever Kokodir runs, on any PC and from any drive
    letter; Kokodir never makes the folder. It comes last, as the user's folders
    come after the system's on Windows' own PATH: a program put there can add
    one the PC doesn't have, but never stand in for one it has (`cmd`, `git`),
    and Ctrl+` never takes its terminal from there. It is named after Kokodir,
    as its other files are, so that no folder an unpacked download brings
    (`tools`) passes for it. An exe directly in Downloads or on the Desktop
    (the user's or the shared ones; their paths as the registry has them, no
    server asked) has none, as an archive unpacked next to it could bring one,
    or a DLL into it that a tool there would load; a line that can't run then
    says `Can't find "<text>": check its name (kokodir-tools is off while Kokodir
    is directly in Downloads or on the Desktop)`. Whatever else can write next
    to the exe can still change what Kokodir runs, so the exe belongs in a
    folder of its own. A
    document's name (`notes.txt`) still opens the folder's own file. Extensions
    are read as Windows reads them: there's none if a blank follows the period
    (`Mr. Smith` is a program name). A name with an ending no program has
    (`python3.12`) is a document's name: Windows adds `.exe` only to a name
    without an ending, so it runs no `python3.12.exe` put in the folder. With
    several words, if the first word names
    something (a PATH program, a document), it is that and the rest are its
    arguments (`notepad my notes.txt`). Only otherwise is the whole line one
    name in the folder (`my notes.txt`), and never one containing `\` or `/`,
    in quotes too (Windows would run a `tool sub\x.exe` from a folder
    `tool sub`). A PATH
    program that doesn't start ends it there (`regedit import.reg` opens no file
    of that name). A web address is one, blanks and all. A folder in the current
    folder, or a shortcut to one, is never a command's name, first word or whole
    line, because Windows would open it in Explorer (4.4); so `v1.2 notes.txt`
    next to a folder `v1.2` opens the document. Blanks around the text don't
    count, nor does one pair of quotes around all of it (`"cmd.exe"` is
    `cmd.exe`; `"notepad notes.txt"` is one name). A name spelled so that
    Windows would still reach the folder's file (`"cmd" /k`, `cmd.exe.`) is run
    from nowhere, so it's not found. A web address that ends like a program name
    (`www.example.com`) is not a program: Windows gets it as
    `http://www.example.com`. Only the `www.` in front makes it one:
    `homework.bat` and `wwwroot` stay program names. So is one with a page
    behind it (`www.example.com/page`), unless the folder shown has a folder
    `www.example.com`: then it's a path in that.
  - A command's codes for the selection (`%f`, `%n`...) are filled in first
    (5.12).
  - A path that doesn't work, or a command that can't run, stays selected in
    the box to be fixed, unless the focus moved before Windows answered.
  - Nothing, or only blanks and quotes: Enter goes nowhere and the path comes
    back as on Esc.
- Folder names autocomplete as you type (Windows' own). Esc puts the current
  path back and returns to the list. Typed text stays while folders load: the
  bar only changes when the tab moves, another tab shows, or on Esc.
- Ctrl+Backspace deletes the word before the cursor, in the address bar and the
  filter box.
- Text dropped on the address bar, from the notes (5.12) or another program,
  replaces what was there: its first line, selected and focused, ready for
  Enter. The drop runs nothing and is a copy.
- Ctrl+` opens a terminal in the folder shown: Windows Terminal if installed,
  otherwise Windows' own cmd (System32's), never one in `kokodir-tools`. During
  a tab switch's read it opens in that tab's folder; on This PC or an
  unavailable folder, in the home folder. It is found and started on a worker
  (4.1). In a network folder (`\\server\share`) cmd is not started, as a typed
  `cmd` isn't: it would go on in C:\Windows ("No terminal: cmd can't start in a
  network folder; open it through a drive letter").

### 5.4 File list
- Detail view: Name, Date modified, Type and Size (right-aligned, empty for
  folders). Windows' own icons: the type's at once; a file's own (programs,
  shortcuts, icon files) a moment later, read for the rows on screen, a
  screenful at a time as the list scrolls (4.7). A refresh keeps the icons it
  has while it reads them again. Folders come before files.
- Icon view: the same items as Windows' 48-pixel icons in a grid, each with its
  name below, drawn by Windows (no previews of file contents, 6). Ctrl+Shift+3
  shows it and Ctrl+Shift+6 goes back to details, as in Explorer; the view
  button at the right end of the toolbar switches between them, showing a grid
  for icons and a list for details. The view belongs to the window, applies to
  every tab and is saved (5.11). Icons keep the sort from the details view (they
  have no header to click). A refresh keeps the scroll position; a tab that was
  in the other view shows its focused item instead.
- A name ending in a period or a blank (`data.`, which WSL can create) is listed
  and opens as itself, read with `\\?\` in front (a plain path drops that
  ending). Typed as a subfolder's name, or a name or `.` typed inside such a
  folder, it also goes with `\\?\`. Windows' shell takes such a name for a
  different item or none, so it is never handed one: Delete, Rename, Copy, Cut,
  Paste, New folder, Properties, the menus, a drag, opening a file, and a
  command or terminal started in such a folder do nothing and say "Windows
  can't take a name that ends in a period or a blank". A drop there is refused.
  Such a folder has no change watch (F5 reads it) and can't be bookmarked or
  saved as a tab.
- A device name (`CON`, `PRN`, `AUX`, `NUL`, `COM1`, `LPT1`; on older Windows
  `COM0`), which WSL or a Linux checkout can give a file, has no shell item
  either. The same commands do nothing with it, alone or with other items, and
  say `Windows can't take "CON", a device's name; rename it where it was made
  (WSL, Linux)`. The shell says which names
  those are, asked once per name in the root of Windows' own drive (not the
  folder shown, whose server may not answer).
- Clicking a column header sorts by it; clicking again reverses. Name and Type
  start A to Z, Date and Size newest or largest first. Numbers sort by value
  (`file2` before `file10`), ties by name, Type by the text shown. The header
  shows the arrow. The selection stays.
- Hidden files are hidden unless "show hidden" is on (Ctrl+H: "Showing hidden
  files", "Hiding hidden files").
- Filter: a character typed in the list goes to the filter box, which filters
  at once (an input method's word as a whole). It matches anywhere in the name,
  ignoring case. With `*` or `?` it's a wildcard pattern (`*` any run, `?` one
  character), with `;` between several (`*.jpg; *.png`) and blanks around each
  ignored. Matches show from the top, but a highlighted match stays highlighted
  and in view. Esc clears it, Down goes to the list, Enter opens the focused
  item. Moving to another folder clears it as the move starts, and letters
  typed while that loads filter the new folder; a refresh keeps it. A folder
  that fails to open leaves the filter of the folder still shown, also when
  that move took over from another one still loading.
- Said once per run in the status bar, because Explorer users don't expect
  them: on the first typing that moves to the filter, "Typing filters the list;
  Esc shows all again"; on the first Backspace that goes up, "Up (Alt+Left goes
  back)", said as the folder above is shown: a Backspace that another move
  took over from, or whose folder can't be read, leaves it to the next.
- Rename in place with F2 or the menu: the focused item if selected, otherwise
  the first selected one, never one that is only focused (Ctrl+Down). The name
  is selected without its extension. Drives and This PC can't be renamed here;
  the status bar says so.
- Opening (Enter or double-click):
  - one folder: in this tab. One shortcut (`.lnk`) to a folder: that folder in
    this tab (Ctrl+Enter: a background tab). Other shortcuts and `.url` links go
    to Windows (the menu's Open too);
  - files: Windows opens them, the very file: a `build` without an ending never
    runs the `build.bat` beside it. More than 15 at once asks first (a held
    Enter's repeat doesn't answer, 5.9). A folder chosen along with them opens in a
    background tab if another tab came up in the meantime. A shortcut among
    them opens once its file is found, off the window thread (4.1); one whose
    file is gone opens nothing, brings up no Windows question, and says why
    (4.4);
  - several folders: a background tab each. Ctrl+Enter or Ctrl+double-click:
    folders in background tabs.
- Middle-click on a folder opens it in a background tab.
- Pressing below the last row and moving the mouse draws Windows' selection
  box, which picks the files it touches; a click there picks nothing. A click
  on a row's date, type or size is a click on the row, but pressing there and
  moving draws the box from that point, picking rows it touches anywhere.
- In front of every row's icon is a blank space an icon wide, as in Explorer.
  It is the row's: a click, a double-click or a right-click there is one on the
  row, the pointer over it lights the row, and a selected row's colour runs
  through it. Pressing there and moving draws the box, from the list's left
  edge at that height. Icons have no such space.
- Rows touch edge to edge; the header's "Name" sits above the icons, and each
  header above its column.
- Status bar: `N items` (`N items (of M)` when filtered) and, with a selection,
  `K selected  <total size of the selected files>`. No count while the folder
  is still being read or is unavailable.
- Ctrl+Shift+C copies the selection's full paths, quoted, one per line (like
  Copy as path); with nothing selected, the folder's own path. Status: "N
  path(s) copied".

### 5.5 Folder tree
- Roots, in order: Bookmarks (the `Bookmarks` folder next to the exe, 5.6); the
  user's Desktop, Downloads, Documents, Pictures, Music and Videos (those that
  exist, with Windows' names and icons); This PC with the drives, open at
  start.
- Subfolders are read when a node opens (never blocking, 4.1), sorted
  naturally, hidden ones left out. A node has an arrow until it's known to have
  no subfolders. Closed and opened again, it shows its subfolders as they are
  now.
- F5 (Ctrl+R, the Refresh button) re-reads every folder whose subfolders are
  shown, every one known to have none, and an empty Bookmarks (which keeps its
  arrow, 5.6). A node whose subfolders are unchanged stays as it is (a drive
  renamed since shows its new name); one whose subfolders changed shows them
  fresh, closing what was open below it.
- The tree follows the folder shown: when its subfolders (for Bookmarks, its
  shortcuts) change, through Kokodir or another program, its node is re-read.
  The Bookmarks node is followed whatever is shown, so a shortcut dropped on it
  or made there shows at once. After a command from a node's menu, its parent
  is re-read, so a deleted folder leaves the tree; that Delete works like the
  list's (5.8), off the window thread (4.7). A change during a node's read gets
  it read once more afterwards.
- Clicking a node, or moving to it with the keyboard, opens it in this tab
  (clicking the selected node opens it again); a middle-click opens a
  background tab. Moving with the keyboard opens a folder or a folder shortcut,
  never a shortcut to a program or web page (those only on a click, Enter or
  the menu), nor one that claims to be a folder but leads to a file.
- Right-click gives Windows' menu for that folder (Open opens here; Open in new
  tab or window opens a background tab).
- Files dropped on a tree folder are copied or moved there as Explorer would,
  asking as 5.8 says. On a bookmark to an existing folder they go into that
  folder (read from the shortcut alone). The node under the pointer lights up,
  and a closed folder opens after about 0.7 s. Only folders take drops, on this
  PC or, once their server has answered, on the network (4.1): not This PC, a
  shortcut to a file or web page, a folder its server says isn't there, or the
  files' own folder (4.8). Over a node that refuses, the status bar says why
  ("Only a folder takes a drop", "That folder isn't there", "The files come from
  there", "A folder can't go into itself", "Windows can't take that folder's
  name" for one of 5.4's names). Over one that accepts, or over the
  list or a tab, the message goes away; released over the refusing node, it
  stays, saying why nothing was dropped.
- Backspace in the tree goes up.
- The splitter sets the tree's width, which is remembered; dragged past the
  window's edge, it keeps the width shown.
- Ctrl+B hides the tree and splitter and the list takes their place,
  remembered (5.11); pressed again, the tree comes back as wide as before
  ("Folder tree hidden; Ctrl+B shows it", "Showing the folder tree"). While
  hidden it still follows the folder shown, the focus moves from it to the
  list, and Tab skips it.

### 5.6 Bookmarks
- Bookmarks are ordinary files: `.lnk` shortcuts, `.url` links, and plain
  subfolders for grouping, in the `Bookmarks` folder next to `kokodir.exe`. No
  database or special format: they're added, renamed and deleted like any
  file. Alt+drag a folder into Bookmarks, or choose "Bookmark this folder" on
  its tab's menu, which writes the shortcut and shows it in the tree. The
  shortcut is named after the folder; one for another folder with the same name
  becomes "logs (2)" and so on, even while the first is still being written (on
  a server that is off that takes a while), in this window or another.
- The Bookmarks node is open at start and lists its subfolders, then its
  shortcuts. While empty it keeps its arrow, and shows the first bookmark as
  soon as it's made. A folder inside Bookmarks lists its own the same way when
  expanded, so bookmarks can be grouped. Shortcuts show the name and icon
  Windows gives them ("Work", not "Work.lnk") and have no expand arrow.
- Choosing a bookmark in the tree works like opening it in the list (5.4): a
  folder opens in this tab, anything else goes to Windows, and an unreachable
  folder gives the status message, never a Windows popup. With the keyboard
  only folder shortcuts open; a program or web link needs a click, Enter, or the
  menu (5.5). Middle-click (or Open in new tab) opens a folder in a new
  background tab; on any other bookmark it does nothing, as on a file in the
  list.
- A bookmark to a program (.exe), opened on its own, is started by Kokodir as
  Windows starts it: in the shortcut's Start in folder (the shortcut's own
  folder when it names none), with its arguments and their %VARS%, its window
  state, hotkey and the window's monitor, and the shortcut's path, where a
  console finds its look. That takes less than half the time of Windows'
  handling of shortcuts. Windows starts any it does more for or checks first:
  one set to run as administrator, an installer's shortcut, one with a
  compatibility setting of its own, a shortcut or program marked as downloaded,
  one on a server or a disk image (a CD drive), a program whose App Paths entry
  adds folders to the PATH, any while the PC's rules limit which programs run,
  and any start that fails. Shortcuts outside Bookmarks are Windows' to start.
- A shortcut made on the same drive as its target also stores the relative way
  from itself to the target (Windows does this). When the drive letter in the
  full path is gone, that way is tried, so bookmarks and saved tabs on a flash
  drive keep working when it comes back under another letter. A drive that is
  there is never asked here: a sleeping disk or a server that is off would
  freeze the window (4.1, 4.4).
- The Bookmarks folder is created if missing. If it can't be, the app still
  runs.

### 5.7 Tabs
- Any number of tabs, each with its own folder, Back/Forward history and view
  (selection, focus, scroll). A tab shows its folder's name, left-aligned, cut
  with "…" when too narrow; `&` shows as a normal character.
- A new tab (Ctrl+T, "+", a middle-click on the empty part of the bar, 5.1)
  opens Home (5.1) and is shown; "Duplicate tab" on a tab's menu opens its
  folder again. A double-click on a tab only clicks it. New tabs always go at
  the end of the bar.
- Ctrl+W, a middle-click, the tab's menu or the current tab's × closes a tab;
  the only tab left can't be closed and shows no ×. Only the current tab has a
  ×, at its right end, its name cut short of it; while files are dragged over
  another tab, no tab shows one. The × closes only when the button goes down
  and comes up on it, and not within a double-click's time after the current
  tab changed, so neither the click that made a tab current nor a second click
  after a close (the next tab's × slid under the pointer) closes one. A press
  on it moves no tab. Where the rightmost tab was closed, a second quick
  middle-click, or the second click of a double-click on its ×, opens no tab.
- Ctrl+Shift+T reopens the tab closed last, where it was, with its folder,
  history and view, and shows it. The ten closed last are kept while the
  window is open, also those Close other tabs closed. After a close the
  status bar says `Closed "photos": Ctrl+Shift+T brings it back`; with none
  left, Ctrl+Shift+T says "No closed tab to reopen".
- A tab's menu: "Duplicate tab", "Close tab   Ctrl+W", "Close other tabs"
  (disabled with one tab), "Bookmark this folder", "Save tabs   Ctrl+S", "Open
  saved tabs   Ctrl+O".
- Switching: a click (the tab becomes current as the button goes down); the
  wheel over the tabs or above them up to the window's top edge (up: the tab to
  the left; stops at either end); Ctrl+Tab and Ctrl+Shift+Tab (wrapping
  around); Ctrl+1 to Ctrl+8 (that tab, or the last); Ctrl+9 (the last).
- A tab dragged along the bar passes another once the pointer is past that
  tab's middle (a slip during a click moves nothing); Ctrl+Shift+PgUp/PgDn move
  the current tab one place. A moved tab keeps its folder, history and view and
  stays current; this order is what Ctrl+S saves.
- Files dragged over a tab show it as current while over it (the real current
  tab keeps its bullet). A drop copies or moves into its folder as Explorer
  would, asking as 5.8 says. Not onto This PC, a tab not loaded here or failed,
  or the files' own folder (4.8); a network tab only once its server has
  answered during this drag (4.1).
- Tabs aren't remembered automatically. Ctrl+S saves them as shortcuts in
  `Bookmarks\Tabs`, numbered in order ("1 logs.lnk"), replacing the shortcuts
  there (and saying so) and leaving anything else alone. The new set replaces
  the old one only once all of it is written. A save that can't write every
  tab (a name too long, a full disk), or where a tab's server doesn't answer
  within 3 s (4.1), writes nothing and says "Can't save every tab in
  Bookmarks\Tabs". A save cut short (a shutdown) leaves the old set, maybe with
  new files named "1 logs.lnk.new", which the next save removes first, or
  with new shortcuts beside the old ones, one in place of an old one of its
  name: the new ones take their names before the rest of the old set goes.
- Ctrl+O opens the saved folders as tabs after the open ones, skipping any
  already open, and shows the first new one. Renaming the folder keeps a set.
  Both run on a worker (a folder may be on a server that is off). A held Ctrl+S
  saves once. Saves to the same Tabs folder take turns across windows and
  copies: a later one waits for the one writing, then replaces its set; Ctrl+O
  reads only between saves. A save that can't delete a read-only old shortcut
  writes nothing.
- Closing a window with four or more tabs asks "Save these tabs in
  Bookmarks\Tabs before closing?": Yes saves them right then (after any Ctrl+S
  still writing, in any window) and closes; No closes; Cancel keeps the window.
  If Yes can't save them all, the window stays and says "Can't save every tab in
  Bookmarks\Tabs"; if a tab's server is silent for 3 s (4.1), it stays and says
  "Can't reach \\server\share, so the tabs are not saved", writing nothing.
  With fewer tabs it closes at once; a shutdown never asks (5.11). A window
  closed while others stay open asks too. The box itself is checked by hand;
  what each answer does, by the self-test.

### 5.8 File operations (all done by Windows)
- Ctrl+C, Ctrl+X, Ctrl+V: the clipboard works with Explorer both ways; paste is
  Windows' own (progress, conflicts, undo). The status bar says "N item(s)
  copied" or "N item(s) cut". A This PC drive is copied, never cut ("Drives
  can't be cut here"): Windows' paste would move all that is on it.
- Delete goes to the Recycle Bin without asking. Shift+Delete deletes for good
  after Windows' question, and so does Delete where there's no Recycle Bin (a
  share, some USB sticks).
- Rename: F2 (5.4). Windows asks about a name already taken ("b (2).txt") and a
  changed extension, as in Explorer (checked by hand).
- New folder: Ctrl+Shift+N, or New > Folder on the empty space's menu
  (Windows' own would start no rename outside Explorer). It makes "New folder"
  (or "New folder (2)"...) off the window thread (4.1), then selects and
  renames it (4.6). If it can't, the status bar says why.
- Context menus: on items, Windows' full menu for the selection (with Shift,
  the extended one). On empty space: Paste and Paste shortcut (grayed out with
  no files copied; Paste is Ctrl+V), Open in new window (a second Kokodir
  window, one title bar down and right, the same size, maximized if this one
  is, and at the screen's top left if it would go off screen), Open in Explorer
  and Search in Explorer (for what Kokodir leaves to Explorer, 6), then Windows'
  folder menu (New, Properties...), which lacks the Paste items Explorer adds
  itself.
  Ctrl+C marks files "copy or link" as Explorer does, otherwise Windows refuses
  Paste shortcut. The Menu key or Shift+F10 opens the focused item's menu.
  Owner-drawn and cascading menus (Send to, New, Open with, other programs'
  entries) work. A program started from a menu runs in the items' folder, as
  with Enter and in Explorer. A folder's or shortcut's menu starts with Open in
  new tab (Ctrl+Enter), since Windows only shows its own in Explorer. The one
  item a command on Windows' menu creates (Create shortcut, Send to's zip,
  New's files; not Open, whose program may create a lock file) is selected as
  Explorer does, once it shows up within 10 s, unless the selection changed in
  the meantime.
- Properties: Alt+Enter.
- Drag and drop: files dragged from the list to any program or folder (copy,
  move, link; a This PC drive only copy and link), and dropped from anywhere on
  the list (the folder shown), a tab, or a tree folder (5.5). A right-drag, and
  a plain drop into Kokodir that could move files, give Windows' drop menu (Copy
  here, Move here, Create shortcuts here, Cancel), so nothing moves by accident;
  while the menu is up, the drop target stays highlighted. With Ctrl, Shift or
  Alt a drop copies, moves or links at once; one that can only copy (a zip
  folder, a web page) copies at once.
- A folder's row takes a drop and is highlighted while files are over it,
  asking as above; so does a shortcut to a local folder, for its target (5.5).
  What a drag carries is read from the drag itself, so a folder being dragged
  takes no drop and isn't highlighted, and over a file or the empty space of
  the files' own folder nothing happens (4.8).
- Over a file's row, the header, the empty space or a shortcut whose folder is
  gone, the folder shown takes the drop. In a network folder the folder shown
  and a folder's row take one once their server has answered during this drag
  (4.1); a shortcut's row there is not read, so the folder shown takes it,
  and so it does over a folder's row whose server says it isn't there.
- When a drop would ask, the drag tip says "Copy or move to" the folder, with
  no icon (none of Windows' icons means "a menu will come"); with Ctrl, Shift
  or Alt it's Windows' own tip.
- Undo is Windows': Ctrl+Z on the desktop or in Explorer undoes Kokodir's last
  rename, move, copy or delete (one undo list per session). Other programs
  can't trigger it, so Kokodir has no undo of its own.

### 5.9 Keys and mouse
Anywhere in the window:

| Keys | Action |
|---|---|
| Ctrl+T / Ctrl+W | new tab (on Home) / close tab |
| Ctrl+Shift+T | reopen the tab closed last |
| Ctrl+S / Ctrl+O | save the tabs (in the notes: the notes, 5.12) / open the saved tabs |
| Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+1 to 9 | switch tab |
| Ctrl+Shift+PgUp / Ctrl+Shift+PgDn | move the tab left / right |
| Ctrl+L, Alt+D, F4 | address bar (text selected) |
| Ctrl+F, F3 | filter box |
| F5, Ctrl+R, a keyboard's Refresh key | refresh the list and the tree (5.5); the status bar says "Refreshed" |
| Ctrl+H | show or hide hidden files |
| Ctrl+B | show or hide the folder tree (5.5) |
| Ctrl+M | show or hide the notes (5.12) |
| Ctrl+Shift+M | the notes at the bottom of the window, or back under the tree (5.12) |
| Ctrl+Shift+3 / Ctrl+Shift+6 | icons / details in the file list (5.4) |
| Ctrl+` | a terminal in the folder shown (5.3) |
| Alt+Left / Alt+Right / Alt+Up | back / forward / up |
| Alt+Home | the Home folder (5.1) |
| Mouse back and forward buttons | back / forward |
| F1 | the keys help (5.10) |
| Tab, Shift+Tab | move the focus: address, filter, tree, notes, list |

In the file list:

| Keys | Action |
|---|---|
| Enter / Ctrl+Enter | open / open in a new background tab |
| Backspace | up |
| Delete / Shift+Delete | recycle / delete for good |
| F2 | rename |
| Ctrl+Shift+N | new folder |
| Ctrl+A | select all |
| Ctrl+C / Ctrl+X / Ctrl+V | copy / cut / paste |
| Ctrl+Shift+C | copy the paths of the selection, or of the folder (5.4) |
| Alt+Enter | properties of the selection, or of the folder when nothing is selected |
| Esc | clear the filter |
| any character | start filtering |

Keys are handled only for Kokodir's own window. Dialogs opened from it
(Properties, copy progress) keep their own keys.

A held Enter repeats. Enter (also with Ctrl or Alt) acts once, on the first
press; the repeats must not reach anything that gets the focus after it, such
as the list after a folder opened from the address bar or the notes, the notes
after a note's title (5.12), or a question Kokodir asks right then: before a
notes line runs (5.12), or before more than 15 files open (5.4). In the notes,
Enter alone still types new lines: the Enter pressed in them, until they are
given the focus anew. Delete in the list acts once too (4.6). Any key that
chose from a menu, held on, does nothing more: a number would type over the
lines it has just sorted (5.12).

### 5.10 Command line
Options start with `-`; the folder options take their folder after `=`. No
console window appears.

```
kokodir [options] [folder ...]

  {folder}           open the folder in a tab (relative paths work: kokodir .)
  {file}             open the file's folder in a tab, with the file selected
  --tab="{folder}"   the same: --tab="D:\logs"
  -t="{folder}"      short for --tab=: -t="D:\logs"  -t="C:\My Files"
  -h, --help, -?     print the command-line help
```

- `-t=` and `--tab=` are the safe forms for scripts: everything after `=` is
  the folder, even a name starting with `-`. `--tab=` arrives whole in cmd,
  Windows PowerShell 5.1, PowerShell 7 and Git Bash (with PowerShell's
  variables filled in; Git Bash leaves `~` after `=` alone, `"$HOME"` works).
  `-t=` too, when the folder is quoted (unquoted, PowerShell takes `-t=...` as
  its own switch: a dot splits it and variables aren't filled in). Git Bash
  turns an argument starting with `/` into a path, so there's no `/t`.
- Each folder opens once, in order (the same folder in another letter case or
  with a trailing backslash is one tab); the first is shown. With none: Home
  (5.1), the user folder unless another was chosen. A chosen Home that can't be
  read at start gives way to the user folder, saying why, and stays Home, also
  when a move made meanwhile has failed.
- A file opens its folder with the file selected (`explorer /select,`). It's
  found to be a file when its tab loads, so a server that is off never holds up
  the start (4.1); a folder opened in that tab before then is shown instead.
- `kokodir .` opens the terminal's folder; `D:` is `D:\`, `D:work` is
  `D:\work`; `kokodir "This PC"` opens This PC, as the address bar does.
- A folder that can't be opened still gets its tab, "not available" (4.3),
  because network drives may connect later.
- `-h`, `--help`, `-?` print the help and exit with 0; an unknown option prints
  "Unknown option: -x" above it and exits with 1. The help goes to the output
  if it's redirected (a file, a pipe, `nul`), otherwise to the terminal it was
  typed in, otherwise (a shortcut, Run) to a box titled with the version. In a
  terminal that is already waiting for its next command (cmd and PowerShell
  don't wait for a window program), it goes below that line. PowerShell then
  gets an Enter for a fresh input line, but only at its own input line (`PS
  C:\> ` before the cursor), never into a script's question or text typed
  ahead. cmd and `.bat` files get none.
- The help is short and plain, at most 72 columns: version, usage, options,
  examples, notes on quotes and scripts, the files next to the exe.
- F1 shows the keys help over the window: 5.9's main keys in three groups
  (navigation, tabs, files), plus what Explorer users wouldn't guess (typing to
  filter, Backspace for up, Alt+drag onto Bookmarks, saving tabs, Ctrl+H). One
  action per line, named as in the menus, with its main key; a second key only
  when it does something the first can't (Ctrl+F filters from anywhere).
  Explorer's other keys work but aren't listed, nor are Enter and Ctrl+C. No
  tab stops. Then the codes of a command (5.12) in a few lines, with one
  example, where a user's own tools go and where more is (the notes' Commands
  and codes). It ends with the command line by
  example and "More detail: type kokodir --help in a terminal".
- When the first folder shows, the status bar says "F1 shows the keys", unless
  it has something else to say; a folder that fails to open says why instead.
- `--selftest` runs the self-test (7.2) in `kokodir-test.exe`; the exe users get
  treats it as unknown. It isn't in the help.

### 5.11 Settings (`kokodir.ini`)
Saved when the window closes or Windows shuts down, and loaded at start:
- window position and size (the normal, restored size, in screen coordinates,
  so a taskbar at the top or left doesn't move it at every start) and whether it
  was maximized (also when it was minimized from maximized). Windows only
  maximizes a window by giving it the focus, so one a script starts without
  focus (7.3) shows at its normal place; when it closes, a saved "maximized"
  stays, unless it was maximized in the meantime;
- tree width, notes height, whether the tree and the notes are shown, and
  whether the notes are at the bottom (`NotesBottom`, 5.12);
- the note shown (`NotesPage`, from 1; past the last note means the last,
  5.12), and whether the notes' long lines wrap (`NotesWrap`);
- column widths (stored independent of DPI), also when the window closes in
  icon view, which keeps the details' widths; a width of 0 or less means the
  default;
- sort column and direction, and whether the list shows icons (`IconView`);
- show hidden files;
- Home (`Home=`, 5.1), if one was chosen. It's written when chosen, not when
  the window closes. Before the first one is written, a file in the system's
  code page, or one saved by hand as UTF-8 with a BOM, is converted to UTF-16
  with all its keys kept, so a folder name in any script comes back whole;
  Windows then keeps the file that way. One that is UTF-16 already is left as
  it is, with its mark or, where Windows takes it for UTF-16, without. A file
  that is there but can't be
  read is never replaced: Home then stays this window's, and the status bar
  says why. By hand: a full path, quoted or not;
- whether a notes line asks before running a command or opening a file
  (`AskNotes`, 5.12). This one is written when "Don't ask again" is chosen, and
  on close only into a file that has none (as `AskNotes=1`). Otherwise a window
  that still asks would undo another's choice as it closes, and one that no
  longer asks would undo an `AskNotes=1` the user wrote;
- whether a master password is kept until the window closes (`LockKeep`,
  5.12).

Only read, never written: `NotesFont`, the notes' font by its name, for one
whose letters are all as wide (`NotesFont=Consolas`; with MingLiU a Chinese
character is as wide as two letters). It counts from the next start. For a
name Windows doesn't have it takes a font of that kind, Courier New; no name is
the window's font. Known limit, the box's own: in a font without Chinese, a
Chinese character that comes in while an English keyboard is active stands too
close to the next one, until the note is shown anew. Typed with a Chinese
keyboard, pasted or read from the file it has its width.

Nothing else is saved: no tabs, and no paths except Home. A saved network path
could be unavailable at the next start, and a predictable start is better; a
Home that can't be read gives way to the user folder (5.10). Missing or broken
values fall back to the defaults, and a missing or read-only file is never an
error. A saved position must be on a monitor (the window's invisible frame
reaching onto one doesn't count), with its size cut to what a
window can have: a width far wider than the screens would reach one from
anywhere. A window started with its own place and size (in its `STARTUPINFO`,
as Open in new window starts one, 5.8) opens there instead of at the saved
place, if that is on a monitor.

### 5.12 Notes
- A plain text board under the folder tree for keeping text and paths:
  Windows' rich edit box in plain text mode (no fonts, colours or pictures,
  typed or pasted). When empty it shows the word "Notes", as pale as the filter
  box's funnel (5.1). The text is in the window's font, or in the one
  `NotesFont` in `kokodir.ini` names (5.11), as large; that word and the
  strip's names stay in the window's.
- 190 pixels high at 100% scaling to start, with the strip of its notes at the
  top. The line between the tree and the notes sets the height, which is
  remembered (5.11): at least 60 pixels below the strip, and the tree keeps at
  least 100.
- Several notes: a strip of tabs numbers them, with "+" last, and the box shows
  one at a time.
  - A note can have a title, which its tab shows instead of the number. "Change
    note title" on the notes' right-click menu opens a box over the note's tab
    with its title, taking at most 20 characters so the tab stays short. Enter,
    or the focus moving elsewhere (a click on another tab), keeps what is
    typed, and so do Ctrl+S (which then saves the notes, not the tabs), hiding
    the notes (the list gets the focus), closing the window, signing out and
    another window coming to the front (the focus comes back to the notes);
    Esc keeps the old title; only blanks removes the title and brings the
    number back. A character the notes' box would change is kept as it would
    keep it (U+2028 a blank), or the file would be read-only from the next
    start (below). Where the notes can only be read, the menu item is grayed
    out.
  - The file keeps a note's title as a first line `title: ` plus the title,
    before the note's text. A note whose own first line starts that way gets an
    empty title line, so its first line stays text.
  - A click on a tab shows its note; the wheel over the strip, and Ctrl+PgUp
    and Ctrl+PgDn in the notes, show the one before or after. "+", or the wheel
    or Ctrl+PgDn past the last, shows a new empty note; if the last note is
    already empty, that one, so no empty note is made or written.
  - A note left empty, with no title, is removed when another is shown, and the
    next ones move up; the only note stays. A note's text is saved when another
    is shown, and Undo starts fresh there. A note shown again has its caret and
    scroll position as before, sideways too, while the window is open. The note
    shown is remembered (5.11). At most 1000 notes: "+" makes no more.
- Text can be dragged in from another program, out to one, and within the
  notes. Files and folders dragged in (from the list or Explorer) leave their
  full paths, one per line, where dropped; after text on a line they start a
  new line. Every drag is a copy, whatever key or button: text stays where it
  was and files are only read (a right-button drop opens no menu). Copied files
  pasted in leave their paths too. A path in the notes is just text, and
  dragged out it's text; dropped on the address bar it's ready to go to or run
  (5.3).
- Ctrl+Enter takes the caret's line (with lines selected, the first one) to the
  address bar and continues as if typed (5.3): a folder opens, a command runs,
  from the folder shown when the line was taken (if another tab came up while
  it asked, a command still runs there, and a shortcut to a folder opens in a
  background tab). A line of only blanks and quotes does nothing. The line is
  never left in the address bar, however it ends, because Enter there would run
  it without asking.
- Before such a line runs a command or opens a file, Kokodir asks ("Run this
  line from the notes?", "Open this file from the notes?"), showing the whole
  line in rows of 80 characters (keeping an emoji's two halves together),
  because any program can write the notes file and text comes in by drag and
  paste. Run (or Open), the Enter button, goes ahead; Cancel or Esc says "Not
  run" ("Not opened"). A held key's repeat doesn't answer. A line over 500
  characters is not run ("Too long to run from the notes"), and neither is one
  with a character that doesn't show: a control character other than tab, one
  that reverses the text direction (U+202E makes `txt.exe` read `exe.txt`), a
  filler, joiner, variation selector or tag character ("A character in it does
  not show: not run from the notes"). Both rules apply even where the notes
  don't ask, and to each run of a line that runs more than once. Going to a folder asks nothing. "Don't ask again" stops the
  asking (`AskNotes=0`, 5.11; `AskNotes=1` brings it back).
- Codes. A line run from the notes, or typed or dropped in the address bar as a
  command, has these filled in from the list's selection (in its order, folders
  included), after its `%VARIABLES%` (5.3). They mean what they mean in Linux
  file managers: `%f %F %n %N %d` as in the freedesktop.org Desktop Entry
  specification and Thunar, `%b` as in Midnight Commander, `%e %p` as in Nemo,
  and the date's conversions as in `date` (strftime):
  - `%f`: each selected item's full path, running the line once for each;
  - `%F`: all their full paths in one run, each as its own word;
  - `%n`: each one's name, relative to the folder shown (where the line runs),
    once for each;
  - `%N`: all their names in one run, each as its own word;
  - `%b`: each name without its extension, once for each (`ffmpeg -i %n
    %b.mp4`); a name that is all extension (`.gitignore`) stays whole, and
    so does a folder's (`v1.2`), which has none;
  - `%e`: the first selected item's name (in the list's order) without its
    extension, the same way, in one run: `7zr a %e.7z %N` makes one archive
    of them all named after it, as Send to names a zip after one of them
    (`a-1.txt`, `a-2.txt` and `a-3.txt` make `a-1.7z`); in a line that runs
    once for each, each run gets the first's;
  - `%d`: the folder shown (`7zr a %d.7z %N` makes `D:\work\photos.7z` next
    to `D:\work\photos`);
  - `%p`: its name, whole (`7zr a %p.7z %N` makes `photos.7z` inside it); a
    share's own name for `\\server\share`, and a drive's letter for its top
    folder (`D` for `D:\`), whose name as shown (`USB (D:)`) has a `:` that no
    file name can; for a folder with no name of its own (a volume shown as
    `\\?\Volume{...}\`) the line runs nothing ("%p: ... has no name of its
    own");
  - `%{%Y-%m-%d}`: the moment the line runs, in local time, in the
    conversions `date +%Y-%m-%d` has: `%Y` the year, `%y` its last two
    digits, `%m` the month, `%d` the day, `%H` the hour (00 to 23), `%M` the
    minute, `%S` the second, each with its leading zeros, `%F` all of
    `%Y-%m-%d`; and `-`, `_` and `.` as written (`ffmpeg -i %n
    %b_%{%F}.mp4`; `%{%Y%m%d-%H%M}` is `20261214-1307`). Every run of a line
    gets the same moment. It needs no selection and no folder shown.
    Anything else in the braces runs nothing, `%T` too, whose colons no file
    name can have ("%{%Y/%m} is not a date: it takes %Y %y %m %d %H %M %S %F
    and - _ ."), and nor does a `%{` with no `}`, or a locked text (5.12) with
    a blank before its `}` ("%{ has no } to end it").
    Windows' variables aren't read in the braces: one named `Y` would
    otherwise take `%Y%` out of `%{%Y%m%d}`;
  - `%%`: a percent sign; `%%{...}` stays as typed up to its `}`, the
    conversions in it (`%d`, `%F`) being no codes then, unless a blank or a
    quote comes first, which a pattern can't have: then only `%%` is kept.

  A code followed by an ASCII letter or digit is not a code, so an unset
  Windows variable (`%NVM_HOME%`) stays as typed: `%b_small.mp4` has one,
  `%bsmall` has none, and `%b備份.7z` has one, a letter of another script
  ending it; a date's pattern ends at its `}`, whatever follows. With nothing
  selected, a line with a selection code runs nothing ("%f needs a selected
  item"); with no folder shown (This PC, a tab not available) no code but a
  date's is filled in ("%d needs a folder shown"). That is one of three
  things that differ from those file managers on purpose: Thunar would take
  the folder shown as the selection, and `del %F` would be about the folder
  itself. The others: a `%` and a letter that is no code stays as typed (the
  Desktop Entry specification refuses the line, but a Windows variable looks
  the same, and so does cmd's `for %i`); and a code may be inside quotes, as
  Kokodir quotes each value itself. Outside the braces `%d` is the folder
  shown, not the day. A name that starts a word with anything but a letter, a
  digit, `.` or `_` gets `.\` in front, so no program takes it for an option
  or a command (`-x`; `+!cmd`, which nvim runs; `@file`, whose lines gcc reads
  as its arguments). Inside a word it stays as it is: `bak_%n` gives
  `bak_-x`.
  - The first word is the program, as typed: a code in it stops the line ("The
    program can't come from a code"). A word ends at a blank, or is what one
    pair of quotes holds. A value stays inside its code's word, which gets
    quotes if the value holds a blank, `'`, `[` or `{` (a program built with
    Cygwin or MSYS2, as Git's `ls` is, takes `'` for a quote and `[1]` or
    `{a,b}` for a pattern of names in a word without quotes; what is typed
    stays as it is), with trailing backslashes doubled (`"%d"` in `E:\` is
    `"E:\\"`). `%F` and `%N` must be words by themselves ("%F stands
    alone, as a word of its own"). Quotes anywhere else are refused ("In a line
    with codes, quotes go round a whole word"); a backslash before a closing
    quote is the word's (`"D:\"` is `D:\`, doubled as it goes out). A value
    is not read again for codes. `%d\x` in `E:\` is `E:\x`. A line longer than
    Windows accepts (32,767 characters: `%F` of some hundreds of files) runs
    nothing, and says how to do without ("Too long for Windows: %F has too
    many items; select their folder instead", the code named being the `%F`
    or `%N` that made it so).
  - A shell runs its arguments as commands, so it only gets plain values:
    letters, digits and `\ . _ - :`, no blank. That holds for powershell, pwsh
    and `.ps1` files, as a -Command's words are read again and split at a
    blank (`.. -Recurse` as a name), a -File script's too; for sudo and gsudo,
    which start a program elevated and hand their line on as it is; and, with
    no `\` either, for bash and the other Unix shells (sh, zsh, fish, dash,
    ksh, csh, tcsh, nu, xonsh, elvish, busybox), wsl and WSL's distributions
    (`ubuntu`, `debian`, `pengwin`..., and any registered on the PC, by its
    name, as wsldl names their launchers), ssh, plink, mintty, Git's git-bash,
    MSYS2's launchers and conhost, which hand their arguments joined to a
    shell. cmd and `.bat`
    and `.cmd` files take blanks too, in the quotes Kokodir puts round such a
    value, unless another word of the line names a shell or a launcher, which
    would split the value there again (`cmd /c powershell ...`, `cmd /c
    cd&&powershell ...`, `sudo cmd ...`; every word, split at blanks, quotes
    and cmd's `& | ( ) < > ; @ ^ ' , = `` ` ``, each up to a `/` as cmd ends
    a command's name: `powershell/c`). A word that only happens to name one
    counts too (`cmd /k findstr /i bash %F`, a folder `D:\ISO\Ubuntu`, a docker
    image `alpine`); the message names it. A Unix shell or WSL named so takes
    no `\` either, through any shell (`cmd /c wsl cat %f`, `powershell -c wsl
    ...`). Only a shell's or a launcher's line is read so: to another program
    such a word is a word. Otherwise nothing runs ("Not run: a shell gets only
    plain names from a code (powershell in the line); use %n rather than a
    path, rename the file or its folder, or start the program directly, not
    through a shell"), checked once the program is found, after any question.
  - cmd takes the quotes off a first word after its `/c` or `/k` that is no
    program's name (`cmd /k "a b.txt"` would run `a`), so a value Kokodir
    quotes there gets one more pair, which cmd takes off instead. Quotes typed
    there are cmd's to take off, as in a terminal (`cmd /c "dir /b" >
    %p.txt`): its values take no blank then ("(quotes in the line)"). A
    quoted command there with a code and a blank in it (`cmd /k "certutil
    -hashfile %n SHA256"`), a cmd started later in the line too, runs nothing,
    as cmd runs a file of that whole name in its place when there is one
    (`certutil -hashfile a.txt SHA256.bat`): "cmd could take a command in
    quotes for a file's name: take the quotes off". Without them it is the
    same command. cmd reads its own options joined (`/d/c`), with the command
    right after (`/cdir`) and in quotes (`"/c"`) too, where Kokodir would not
    find its `/c` (`cmd /d/c "a b.txt"` would run `a`). So up to the `/c`,
    `/k` or `/r` each is a word of its own, for a cmd started later in the
    line too, or nothing runs: "In a line with codes, cmd's /c and /k stand
    alone: write cmd /d /c dir, not /d/c or /cdir". What follows the `/c` is
    the command's own (`xcopy /e/k/r`).
  - wt, psexec and runas start in a folder of their own (Windows Terminal in
    its profile's, psexec and runas in System32), where a name from a code is
    another file, whatever options they are given. A line with codes runs
    none of them, as its program or named after a shell or a launcher (`sudo
    wt ...`, `cmd /c start psexec ...`): "wt starts in a folder of its own,
    where the names would be other files: use it without codes".
  - PowerShell's commands read a word that starts as a number as one (`0x10`
    is 16, `1kb` 1024, `.5` a half), so in a line that starts PowerShell a
    name from a code that starts its word so, in quotes or after a parameter's
    colon (`-Path:%n`) too, goes with `.\` in front (not one inside a word:
    `bak_%n`).
  - cmd, and a launcher, takes a program it starts by a bare name from the
    folder it starts in, the folder shown, before the PATH's. So a line whose
    program is cmd or a launcher, or a shell whose line names one (`wsl
    cmd.exe /c ...`), has, before each run, every bare word after its program
    (split as above; not options, paths, values or cmd's own commands such as
    `type` and `del`) looked for in the folder shown as a program of the kinds
    PATHEXT lists, in any case and by short names too (`python3.12` as
    `python3.12.exe`; `build.js` only as `build.js.exe` and the like, as it is
    node's to read). While one is there the line runs nothing ("Not run:
    "certutil" is also in the folder shown, where it would be taken first;
    move it away, or write .\certutil to run that one or the full path of the
    other"). A word that only happens to name one there refuses the line too.
    One that a run put there (an archive unpacked) stops the runs after it,
    and says so ("Not run from run 2 of 5: ..."). A line PowerShell alone runs
    is not looked at, as it never takes a program from there; a name from a
    code is the user's choice of file (`cmd /k %n` on `build.bat` runs it). A
    command cmd runs later, after a `cd` or in a batch file, finds its
    programs as cmd always does. For a program that interprets its arguments
    its own way, the question is the check.
  - Selected items whose names Windows reads as other items (a name ending in
    a period or a blank, a device's) are not handed to a program by a code
    either (5.4).
  - No value is passed with a character that Windows would hand an older
    program as a plain sign (in the system code page a full-width quote becomes
    a plain one: "An older program would get a character of ... as another"). A
    letter with no equivalent there passes, arriving as "?". Nor is a value with
    a quote in it, which only a server could send ("A quote in ... would end
    the word it is in").
  - A line that runs more than 15 times asks first, typed lines too ("Run this
    line 16 times, once for each selected item?", showing the first run); a
    notes line that runs more than once asks that instead of its own question.
    A typed line that goes no further stays in the address bar, selected (5.3).
  - A word containing a value that names a whole drive, share or the home
    folder, as Windows reads it from where the value starts (`E:\`, `E:`,
    `E:/*`, `E:\x\..`, `--out=E:\`, `E:.`, `E:*.*`; `3:` is not a drive; a
    name alone is in the folder shown, so `%n` of the home folder selected in
    `C:\Users` is all of it, and `%n\..` in `E:\` all of `E:\`; also
    as an older program would get it, so `Ｅ` is E), asks "This line works on
    all of E:\. Run it?", typed lines too. This question and the one for more
    than 15 runs come even after "Don't ask again", and don't offer it; for a
    whole drive, Enter presses Cancel. A typed line that asks either question
    follows the question's rules too: over 500 characters it isn't run ("Too
    long to show in the question: not run"), nor with a character that doesn't
    show ("A character in it does not show: not run").
- Locked texts. A password in a note need not be readable in the notes' file.
  A text locked with a master password is written `%{lock:`, a run of letters
  and `}`, a code like those above, and only the master password gives it
  back.
  To the notes it is text like any other: saved, sorted, copied, dragged and
  deleted as text, and nothing else in 5.12 changes. It keeps the text from
  whoever can read the file (others on a share, a backup, a scan of the
  drive); not from whoever can change the file or its folder, where the exe
  is too, nor from a program running as the user.
  - Lock a text… on the notes' menu, grayed where the notes can only be read,
    opens a box for the text, filled in with the selection if that is within
    one line: its line end, which three clicks select with a line, is no
    part of it. Blanks (a space, a tab, U+3000) at either end are left out,
    always: a double-click selects the blank after a word and a paste brings
    one along, and locked with it a password would be wrong with nothing to
    show why. The box says so, with the length that will be locked ("11
    characters. Blanks at the beginning and the end are left out."). OK,
    grayed until then, needs 1 to 128 characters ("140 characters. 128 at
    most."). The locked text replaces what was filled in from the selection
    (the blanks at its ends and its line end stay), or goes in at the caret
    (before a selection of several lines), as one step that Ctrl+Z undoes
    ("Text locked"). If the note is no longer as it was when the box opened
    (another window saved meanwhile), nothing goes in ("The notes changed
    meanwhile: nothing was locked").
  - With the caret or the selection inside a locked text, the menu has Copy
    this locked text in that item's place, also where the notes can only be
    read; a line end that the selection ends with is no part of it here
    either. What was locked goes to the clipboard ("Copied what was locked"),
    marked as Windows asks a password to be, so that neither the clipboard's
    history (Win+V) nor its sync to other devices keeps it. Where a mark
    can't be set, nothing is copied ("Not copied").
  - The master password is typed in a box of its own: twice for locking ("The
    two differ"), where it has at least 8 characters ("At least 8 characters"),
    once for opening; 128 at most. Until something is wrong, the box for
    locking advises a longer one ("Longer is safer: four words that don't
    belong together") and says that nobody can open what is locked without it.
    None begins or ends with a blank, and none is left out for the user: behind
    the field's dots a blank is not seen, and what is typed is the master
    password. With one at an end, either box stays open and says where ("No
    blank at the beginning", "No blank at the end"), before it says anything
    else. Windows turns input methods off in such a field, as at its own
    sign-in.
    Kokodir asks for it only when the user locks, copies or runs, never by
    itself; not while the window holds one that opens the locked text at
    hand; and not for what is no locked text (below). One that doesn't open
    it changes nothing and is not held, as it may be mistyped ("The master
    password does not open this locked text"), and neither does Cancel ("Not
    locked", "Not copied", "Not run").
  - The window holds the master password that last locked or opened a text,
    in memory only, for locking and opening. It wipes it 10 minutes after its
    last use, by a timer, and when it closes. "Keep it until Kokodir closes
    (else 10 minutes)", a check box where it is typed, leaves the 10 minutes
    out; the tick is remembered (`LockKeep`, 5.11), and one the window holds
    follows a changed tick at once, also where the one typed opens nothing:
    unticked, its 10 minutes start then. Keys and opened texts are wiped once
    used, where Kokodir holds them; not the line a program was started with,
    which that program holds too.
  - The form, which another program can make and read. After `lock:` come
    these bytes in base64 with `-` and `_` (RFC 4648, section 5), four
    letters for three bytes, without `=` at the end and with the last
    letter's spare bits 0, so that the bytes have one spelling: the form's
    number, 2; a start value, 16 bytes; the text's own number, 24; the locked
    text; its check value, 16: each whole, as other programs keep them. (1
    was the number of a form that no release had; it is not read.) Capital
    and small letters differ. With `%{lock:` and `}`, `Sunflower88` takes 99
    characters and a text of one character 86. Their
    number shows how long a text is to whoever reads the file: nothing is
    added to hide it. The key
    is 64 bytes, made by Argon2id (version 1.3; 19,456 KiB, 2 passes, 1 lane:
    OWASP's minimum, and never read from the file) from the master password's
    UTF-8 bytes and the start value. Its first 32 bytes lock the text's UTF-8
    bytes with XChaCha20-Poly1305 (as libsodium's
    `crypto_aead_xchacha20poly1305_ietf`), its nonce the text's own number,
    the form's number and the start value checked along as
    associated data. Its last 32, as BLAKE2b's key, make the text's own
    number from the text (24 bytes of output): two texts under one key get
    the same number by a chance of 1 in 2^192 only, and two get one key only
    where a start value comes twice. The start value only has to differ from
    one locked text to the next and is no secret: BLAKE2b of the clock, a count
    and an address (16 bytes of output); Windows' random numbers are not
    used. Each locked text stands alone and can be moved to another file.
    With the master password `correct horse battery staple`, the start value
    00 01 … 0f and the text `Sunflower88`, in one piece:
    `lock:AgABAgMEBQYHCAkKCwwNDg_JWBM8hm8niDyKONEF_dHvHp3q`
    `vPdlnrUf8UjrZ3qS0ztfbf5n-9ARl3Qa6WOLXPzptsc`.
    A locked text is opened again before it goes into the note, and must give
    its text. Making a key takes about 35 ms of the window thread (4.1) and 19
    MiB for that long ("Not enough memory to lock or open a text").
  - No locked text: one with a character that is no such letter, with letters
    that stand for no whole bytes (most with a letter missing or one too
    many), with another form's number, or with fewer bytes than a text of one
    byte needs or more than 128 characters can have. Nothing is asked ("Not a
    whole locked text: a part of it is missing or changed"), nor for another
    locked text of the same line. One changed in
    any other way, in any bit, is refused by its check value, as a wrong
    master password is. One that opens to bytes that are no UTF-8 text, or
    have a 0 among them, as another program can lock them, is given out as
    none, in the same words: a line that runs and the clipboard's text would
    end at the 0.
  - In a line that runs, a locked text is a code: the program gets what was
    locked in its place, as a value like a name's,
    under the same limits (a shell gets only a plain one; none with a quote in
    it, nor with a character an older program would get as another), but
    exactly as it was locked, with no `.\` in front. Its word gets quotes
    unless what was locked holds letters, digits, `.` `_` `-` `:` and `\`
    alone: it can hold what no name can, and a program built with Cygwin or
    MSYS2 takes `*` and `?` in a word without quotes for a pattern of names
    too, `~` at its start for the home folder and `@` there for a file of
    arguments. So PowerShell gets only
    one that starts with a letter: `0123` it would hand on as the number 123,
    `-x` as an option ("PowerShell gets a locked text only if it starts with
    a letter: start the program directly, not through PowerShell"). What is
    typed after it stays as typed: a `\` too after one that ends in `\`,
    where `%d\x` gives one up. It needs
    no selection and no folder shown, and makes no word one that names a
    whole drive. A line takes 4 at most ("A line takes at most 4 locked
    texts"). The question before a line runs comes first and shows `***` in
    its place, as every message does that would show a value ("A quote in the
    locked text would end the word it is in", "An older program would get a
    character of the locked text as another"); then the master password is
    asked for, if the window holds none that opens it ("Not run" after
    Cancel). The program gets the text in its command line, where the user's
    other programs and a PC's monitoring can read it, as one typed by hand:
    `net use`, 7zr and curl take a password no other way. An older Kokodir
    runs no such line ("… is not a date").
- The text is kept in `kokodir-notes.txt` next to the exe, as UTF-8, with a page
  break (U+000C) between notes, so another editor shows them one after another.
  A page break typed into a note is saved as a blank. A byte order mark at the
  start is not part of the notes. A CR, an LF or both end a line, and CR CR LF
  is two line ends (as other editors show it; the box would drop it). Saved two
  seconds after the last change, and when the window closes or Windows shuts
  down. A file that can't be written any more is reopened once, and written
  only if it still holds what this window last read or saved, or the start of
  the text being saved over that, as a save that failed half-way leaves it; if
  another window saved there meanwhile, that stays ("The notes' file changed
  elsewhere: not saved over it; copy what you typed, then close this window
  twice"). A save that still fails says "Can't save the notes" (Ctrl+S says it
  again). On this PC's own drives it is tried again every 5 s, quietly, and
  "Notes saved" says when it is done; on a share, where each try could wait for
  Windows' timeout, the next change, Ctrl+S or the close tries again. A write
  Windows reports as shorter than asked is a failed save. Room for longer notes
  is asked for before anything is written, so a full disk leaves the file as it
  was, and once written they are put on the disk at once, so that a power cut
  later finds them whole. A file of 2 GB or more can't be read. A lone half of
  a surrogate pair, which UTF-8 can't hold, is saved as "?". Ctrl+S in the
  notes saves at once, says "Notes saved", and doesn't save tabs (5.7). A
  window closed while its notes can't be saved stays open once: "Can't save the
  notes: closing again loses what was typed in them". It stays once more if
  something was typed since, a title too, and once when a title still typed
  at the close is undone because another window changed the notes.
- Shown read-only, never written: a notes file that isn't UTF-8 text or contains
  a NUL ("The notes' file is not UTF-8 text: here it can only be read"); one
  with characters the box would change (U+2028, U+2029 and a vertical tab into
  line ends; a bell, U+FFFD, U+FFF9 to U+FFFC, U+FFFE, U+FFFF, U+FDD0 into
  blanks), or with more than 1000 notes, the first 1000 shown ("The notes' file
  has characters the notes can't keep: here it can only be read"); one that
  opens but can't be read ("The notes' file can't be read: here they can't be
  changed"); one deleted since the start, whose notes stay in the box ("The
  notes' file is gone: here they can only be read"), as no empty one is made in
  its place before the next start; one that can't be written, as in a folder
  the window can't write to ("The notes' file can't be written: here it can
  only be read"), as found at the start or by the first change, which is undone
  (below). There copy, drag out, Ctrl+Enter and switching notes work; typing,
  dropping and "+" don't. Each message shows when the notes get the focus, or
  on Ctrl+S or "+". Nothing is written then, so an editor can fix the file, and
  the notes can be
  changed again once it is. In a folder it can't write to, a window without a
  notes file has no notes ("No notes here: this folder can't be written to").
- Any window can change the notes, and so can a window on another PC that runs
  Kokodir from the same shared folder. A window holds their file only from a
  change until it is saved, two seconds later (other programs can still read
  it), so no other window writes it meanwhile, and then lets it go. A window
  reads the file again when it comes to the front, once more 2.5 s later, when
  its notes get the focus and after a save, except while a change of its own
  waits to be saved; the caret and the view stay where they were, each note's
  while the number of notes is the same. The first
  change since the notes were read or saved takes the file only if it still
  holds what was read or saved. If another window saved there since, the
  change is undone at once and the notes show as saved there ("The notes
  changed elsewhere: shown as they are now; make your change again"). A change
  is undone the same way while another window or program holds the file ("The
  notes are being changed elsewhere: try again in a moment"), when the file
  can't be opened to write ("Can't write the notes' file: the change is
  undone", and from then on they can only be read),
  or when it opens but can't be read ("The notes' file can't be read: here
  they can't be changed"). The change is the one key, paste, drop, sort, title
  or removed empty note that came first; nothing typed before it is lost. A
  title is saved as it is kept, before the notes are read again, and they
  aren't read while it is typed: one typed while another window saved them is
  undone too, never given to another note.
- Ctrl+M hides and shows the notes ("Notes hidden; Ctrl+M shows them",
  "Showing the notes"), remembered (5.11). Under the tree they hide with it
  when Ctrl+B hides it; Ctrl+M brings both back.
- Ctrl+Shift+M, or Notes at the bottom on the "…" menu (5.1), puts the notes
  across the bottom of the window, for text with long lines: as wide as the
  window, under the tree and the list, which both end above them ("Notes at
  the bottom; Ctrl+Shift+M puts them back"). Again, they go back under the tree
  ("Notes under the folder tree"). Remembered (5.11).
  - Either way shows them if they were hidden, and back under the tree a
    hidden tree comes back with them.
  - They have one height for both places, and the line above them sets it in
    both. At the bottom the list keeps at least 100 pixels, as the tree does.
  - At the bottom Ctrl+B hides and shows only the tree, and Ctrl+M only the
    notes.
  - The note shown, its text and caret, a title being typed and the focus
    stay as they are. The strip changes its width: the shown note's tab stays
    in view on it, with the title's box over it. Another note comes back at
    the text it showed, though its lines wrap anew.
- In the notes, the keys and the right-click menu are a normal edit box's
  (Undo, Cut, Copy, Paste, Delete, Select All). A right-click gives the notes
  the focus and, outside the selection, puts the caret there first, as Notepad
  does; on a tab it puts it before that tab, in a table the cell clicked: the
  menu's items go by the caret, and so by the line, the locked text or the
  column that was clicked. One inside the selection leaves it. The menu then
  has Run this line (Ctrl+Enter), grayed out while the note is empty; Lines and
  Table, each with a menu of its own (below); Word wrap, with a check mark
  while it is on; Change note title; Lock a text… or Copy this locked text
  (above); and Commands and codes, a box that says how to run a line, what each
  code gives, two examples and where one's own tools go, as a user who never
  saw the guide needs it (the window's other boxes of its own are F1's and the
  lock's). Word wrap is on to start with and counts for every note. Off, a line
  runs on past the edge, with a scroll bar along the bottom while one is wider
  than the notes; Shift and the wheel, or a wheel or touchpad moved sideways,
  scrolls them sideways, down going right. Switching it changes no text and
  shows the lines from their start, and the selection, what Ctrl+Z undoes and
  the line at the top stay. Esc goes to the list, Tab moves on (5.9), and the
  window's keys work here, except Ctrl+S.
- The menu key or Shift+F10 opens that menu at the caret, scrolled into view,
  and one key chooses from it: a letter, underlined then, that no other line
  has (Cut has none: its usual T is Table's), and in Lines and Table the number
  in front of the line. So the menu key, T, 1 sorts a table by the caret's
  column. Lines and Table open where all in them is gray too: the key of a gray
  line closes the menu, and a number after that would be typed in the notes,
  over what is selected.
- Lines, all in it grayed out while the note is empty or read-only, has Sort A
  to Z and Sort Z to A; Delete duplicate lines; Delete first word, last word,
  first character and last character of each line; and Uppercase and Lowercase,
  grayed out with nothing selected.
  - A sort takes the lines the selection touches, whole (not a line it only
    reaches the start of), or all of the note's lines, and orders them as
    Explorer orders file names (`item2` before `item10`, ignoring case); blank
    lines, also of wide or no-break blanks, last either way; equal lines keep
    their order.
  - Delete duplicate lines takes the lines a sort would take and leaves the
    first of those that look the same: blanks at a line's end, also wide or
    no-break ones, don't count, letter case does. Blank lines stay. A table's
    line counts whole, with the line ends in its cells. The status bar says how
    many lines went.
  - The next four change the lines a sort would take; one of nothing but blanks
    stays. Blanks (tabs and the wide U+3000 too) part words: the first goes
    with the blanks after it, so an indented line stays indented, the last with
    those on both sides. The first character may be a blank; the last is the
    last that shows, and goes with the blanks after it. An emoji goes with its
    colour and the unseen U+FE0F behind many. A locked text loses no character,
    or it would never open again, but goes as a word.
  - Uppercase and Lowercase change the letters selected, and no others; a
    locked text (above) stays as it is, or it would never open again.
- Table has Sort by this column, A to Z and Z to A, and both once more with
  "first line too"; Copy this column; Move this column to the beginning and to
  the end; Delete this column and Delete other columns; and Commas to tabs or
  Tabs to commas, the one that fits. A table is the lines around the caret up
  to an empty one, its cells parted by tabs, as pasted from Excel, or where it
  has none by commas, as in a CSV file. In an empty line, and where no tab or
  comma parts cells, all in it is grayed out.
  - This column is the one clicked, or those of the cells selected in one line.
    The tab, comma or line end behind a cell counts as the cell's: a
    double-click on an empty cell selects that alone, in CSV all the empty ones
    side by side. A cell in quotes may hold line ends, empty lines and, in CSV,
    commas, but no tab. Between tabs a quote alone stands for "the same", also
    as the last cell of a line and the first of the next; where that first cell
    ends in a quote otherwise (`7"`), the two are taken for one in quotes,
    which they can't be told from. In CSV it starts a cell in quotes, up to the
    next one.
  - No column is meant in a line of one cell, such as a title, with a whole
    line selected, where every column would be, and with more than one line
    selected, also inside one cell. All but Commas to tabs or Tabs to commas is
    grayed out then, and in notes that can only be read all but Copy this
    column.
  - Sort by this column sorts the table's lines by it, or by the first of those
    selected, and leaves its first line, the header, on top; the two with
    "first line too" are for a table without one. Kokodir doesn't guess: Excel
    does, and sorts a header in among the rows where all is text. Lines of one
    cell above that line stay in any case; a title that Excel copied with the
    empty cells of its row has more, and counts as the first line. Numbers go
    by value and before text, in the forms Excel copies them in: 1,068, -9.50
    or (9.50), 50%, a currency's sign as in $5, NT$5 or 5 €, and "-" for 0; but
    its short form of a long number, 1.23457E+11, is text. Text goes as in the
    sorts above, so dates are in order where the year comes first. Lines
    without such a cell, or with a blank one, go last either way, and equal
    ones keep their order. A line goes whole, with the line ends in its cells,
    and the quotes around a cell don't count.
  - Copy this column puts the cells that Delete this column would take out on
    the clipboard, and for the first column a title as well, as they are in the
    notes: a line for each line of the table, an empty one where it has no such
    cell, so that the rows stay in step, as in Excel. The status bar says how
    many lines of the table were copied, or that they can't be put on the
    clipboard.
  - Move this column puts it before the table's others, or behind them. A line
    that lacks cells there gets them, empty, so that the columns stay in step;
    one of a single cell stays.
  - Delete this column takes it out of the table, and Delete other columns all
    but it; a line of one cell stays.
  - Commas to tabs makes of a table as a CSV file has it one that Excel takes
    in columns; Tabs to commas makes CSV of one from Excel. With more than one
    line selected it is those, whole, with the line ends in their cells, and a
    tab in one of them counts for all. Each cell holds what it held, in quotes
    only where it needs them: with a comma, a quote or a line end in CSV;
    between tabs with a line end, or with a quote first, which Excel would take
    for the start of a cell in quotes.
- Each of these but Copy this column is one step that Ctrl+Z undoes, which
  puts the caret or the selection back too. What a sort of lines, Delete
  duplicate lines, Uppercase, Lowercase, Commas to tabs and Tabs to commas
  leave is selected, to be copied at once; where words or characters went,
  lines that were selected stay so until they are empty. Otherwise the caret
  stays in its line, after Sort by and Move this column in its cell too, and
  that line where it was in view; where columns went or moved, the caret is in
  view all the same.
- Dragging out of the notes, the menu, the question box and the lock's boxes
  are checked by hand (7.6): the self-test moves no mouse, shows no menu or
  box, and answers the question itself. The lock's boxes it makes without
  showing them, fills them in and presses their buttons.

### 5.13 Picked items
- Files and folders from several folders can be picked, then moved or copied
  into one folder in one go: one trip to the target folder instead of one from
  each place.
- "Pick" on the right-click menu of files picks the selection. Picking moves
  and copies nothing: it remembers where each item is, by Windows' shell ID,
  each only once (the same path in another letter case is the same item). A
  This PC drive's menu has no Pick: Move here would move all that is on it.
- While items are picked, the status bar has its own part at the right end:
  "3 items picked" ("1 item picked"). With none picked there's no such part and
  the status bar is as before. In a narrow window the counts' part gives way,
  so messages keep a part of their own between it and the picked items.
- "Move picked items here" and "Copy picked items here" on a folder's
  empty-space menu put them into that folder with Windows' copy engine: its
  progress, its questions about names already taken, and its undo. It runs on a
  worker, as Delete does, so the window keeps answering for a big folder (4.7),
  and an item on a server that stopped answering holds up only the worker. When
  done, what it put is no longer picked; if given up (Cancel or Skip), the items
  stay picked. One runs at a time, and a folder that's no longer shown when the
  menu closes (a load landed in the meantime) gets nothing. The menu has these,
  and "Clear picked items", only while something is picked; otherwise it's as
  before.
- Clicking "3 items picked" with either button opens a menu: "Move here" and
  "Copy here" (into the folder shown when it opens; grayed out with none, as on
  This PC) and "Clear picked items".
- They last while the window is open: nothing is written to disk, and each
  window has its own. Picking asks no disk or server, since items are kept by
  their shell IDs (4.1).

### 5.14 Words
- Seven lines are words, which Kokodir does itself on the files selected in
  the list: `:lock`, `:lockwith`, `:unlock` and `:check` for a file locked
  with a password, `:base64` and `:unbase64` for a file as letters, and
  `:stop`. No program is looked for or started and nothing goes through a
  command line: the lock and the letters are Kokodir's own code (`lock.c`,
  3), and Windows is called only to read and write the files, and for the
  time of day that goes into a locked file's start value. The words are on
  no menu and not in F1's help.
- A line is a word only when it is exactly one of them, in small letters,
  blanks at its ends aside, typed in the address bar or run from the notes
  (5.12). Any other line that starts with a colon runs nothing ("Not a word:
  Kokodir has :lock, :lockwith, :unlock, :check, :base64, :unbase64 and
  :stop"): a word mistyped must not go looking for a program, and no file's
  name starts so. A word takes no options.
- `:base64` makes `name.b64` beside each selected file, and `:unbase64` makes
  `name` beside each selected `name.b64`. `:lock` and `:lockwith` make
  `name.klock`, `:unlock` makes `name` beside each selected `name.klock`, and
  `:check` reads a `name.klock` as `:unlock` does and makes nothing. An
  ending counts in any letter case. They work on
  the selected files of the folder shown, in the list's order, one after
  another on a worker (4.1), read and written in pieces, so a file of any
  size takes no more memory than a small one. A typed word starts at once,
  and one from the notes as their lines do ("Run this line from the notes?",
  unless "Don't ask again" was chosen); on more than 15 items either asks
  first ("Run this line 16 times, once for each selected item?"). With
  nothing selected, or no folder shown, it says "Select files first". A typed
  word that goes no further stays in the address bar, selected, like a line
  that runs nothing (5.3). A selection with a name Windows reads as another
  item's (5.4) is refused as a program's would be, and so is a `.b64` or
  `.klock` file whose new file would get such a name (`report..b64`).
- What a word does to files (4.8):
  - It never changes, moves or deletes a file it is given. Each is opened for
    reading, shared for reading only, so that no program writes to it
    meanwhile; one that another program has open for writing, or holds a
    view of to write through, is skipped, in Windows' words.
  - It never writes over anything. A new file's name that is taken is skipped
    ("report.pdf.b64 is already here"), before the file is read, and again by
    the rename itself, which takes no name that is taken.
  - A file being made has `.part` after its name (`report.pdf.b64.part`,
    `report.pdf.klock.part`; `report.pdf.part` for one decoded or unlocked)
    until it is whole and Windows has put it on the disk; only then does it
    get its name.
    So after a stop, an error, a power cut or a server that went away, a file
    under the real name is whole. Kokodir removes its own `.part` after a
    stop or an error, and when Windows shuts down or signs out, which waits for
    that 3 s at most. One left by a power cut is not written over either
    ("report.pdf.b64.part is already here: delete it first").
  - The new file gets the date of the file it was made from, as the list has
    it, and that file's download mark if it has one (the `Zone.Identifier`
    stream Windows gives a file from the Internet, which makes it warn before
    such a file runs): a program turned into letters and back, or locked and
    unlocked, would lose the mark otherwise. A mark that can't be written
    leaves no new file.
  - Folders are skipped ("photos is a folder"), and for `:unbase64` what is
    no `.b64` file by its name ("notes.txt is not a .b64 file"), for
    `:unlock` and `:check` what is no `.klock` file ("notes.txt is not a
    .klock file"). A name that is the ending alone is none either.
- The password of a locked file is asked for in the master password's boxes
  (5.12), and only there:
  - `:lock` locks with the master password: the one the window holds, with
    nothing asked, or one typed twice as for Lock a text, which the window
    holds from then on. A file locked so is as strong as the master password,
    which may have 8 characters.
  - `:lockwith` locks with another password, for these files only: typed
    twice, 14 characters or more ("At least 14 characters"), in that box
    under the title "Password for these files" with the field named
    "Password" and no check box: whether the master password is kept is not
    this box's to change. It is used for the run, wiped, and never the one
    the window holds.
  - `:unlock` and `:check` try the master password the window holds on every
    file first, which is a use of it (5.12). For the files it does not open, or for all where it holds
    none, a box asks once, typed once, under the same title and with no check
    box; what is typed is tried on those files and not held, as it may be a
    `:lockwith` password, which must lock no text afterwards. A file that no
    password opened is left as it is and counted ("Unlocked 2 files, 1 not
    opened by this password"; alone, "report.pdf.klock: not opened by this
    password"). The worker never waits for a box: it ends, and the window
    starts it again on the files left. So that box comes when the worker is
    through, not when the user asked: it does not come while a name is being
    typed in the list, which the file would get as the focus goes (4.2), nor
    while another box is open, nor while the mouse is held in the window: a
    menu is open, something is being dragged out of it, or a button is down
    on it. Those files then count as not opened, and the word can be run on
    them again. Nor does it come after `:stop`, also one that found the last
    file through and stopped nothing.
  - Cancel at the first box does nothing ("Not locked", "Not unlocked", "Not
    checked"), and a typed word stays in the address bar as one that goes no
    further. At the box for the files left it leaves those unopened, and
    what the master password opened stays.
  - Each file has a key of its own, made on the worker (5.12: about 35 ms and
    19 MiB for that long; "report.pdf: not enough memory") from the worker's
    copy of the password. Keys and that copy are wiped once used.
- It tells in the status bar, with no box of its own: while it runs,
  "Encoding report.pdf, 40% (2 of 5)" ("Decoding", "Locking", "Unlocking",
  "Checking"; for a single file without the count), 20 times a second at
  most: a run on thousands of small files must
  not fill the window's message queue, where the message of its end would be
  lost. A lock's percent counts both of its readings (below). Another text
  that comes into the status bar meanwhile (why a close
  was held, an error) stays its own 3 seconds, to be read, before the run says again
  how far it is. At the end one line: "Encoded report.pdf" or "Encoded 5 files"
  ("Decoded", "Unlocked", "Checked"; for `:lock` "Locked 5 files with the
  master password", for `:lockwith` "Locked 5 files");
  with files skipped, "Encoded 4 files; 1 skipped: report.pdf.b64 is already
  here", for several "Encoded 0 files; 2 skipped, the first: ..."; for a
  single file its reason alone. An error of Windows' is told in Windows'
  words after the file's name. The selected files stay selected (4.6).
- One run at a time in a window: a word during one says "Still encoding
  report.pdf: :stop stops it" ("Still locking"). `:stop` stops the run at the
  piece at hand and
  the unfinished file is removed ("Stopped: 2 of 5 files done"). It is never
  asked about, and with no run it says "Nothing is running". A close during
  a run leaves the window open, once ("Still encoding report.pdf: closing
  again stops it"). At the next one the window goes, and the run stops with
  it as by `:stop`: the process stays until the unfinished file is removed
  (4.9). A close that the window outlives (notes that can't be saved, 5.12;
  Cancel at the tabs' question, 5.7) stops no run.
- A `.b64` file is base64 as RFC 4648, section 4, has it (`+`, `/`, and `=`
  to fill the last four letters), in ASCII: lines of 76 letters, each ended
  by an LF, the last one too, and no byte order mark, as `base64` writes it
  and `certutil -decode` reads it. An empty file makes an empty one.
  `:unbase64` reads that, and also lines ended by CR LF, lines of any length
  and a UTF-8 byte order mark at the start. Anything else is refused and
  leaves no new file: a character that is none of base64's, a CR without
  its LF, a letter after an `=`, an `=` out of place, a last letter whose spare bits are not 0
  ("report.pdf.b64: line 3 is not base64"), or an end inside four letters,
  their `=` missing ("report.pdf.b64 is cut short").
- A `.klock` file, which another program can make and read
  (`tests\klock-example.py` does both without Kokodir's code, 7.5):
  - Its bytes: a head of 38, then the file's bytes in pieces. The head is
    `klock` in ASCII; the form's number, 1; a start value, 16 bytes; the
    file's own number, 16. A piece is up to 65,536 bytes of the file, locked,
    and their check value, 16. Only the last piece has fewer than 65,536; it
    has none only for an empty file, and nothing follows it. So a locked file
    is 38 bytes longer than the file, and 16 more for each piece: 54 for an
    empty file. Its length and its date show the file's to whoever sees it,
    and its name the file's name: nothing is added to hide them.
  - The key is a locked text's (5.12): 64 bytes by Argon2id (version 1.3;
    19,456 KiB, 2 passes, 1 lane, never read from the file) from the
    password's UTF-8 bytes and the start value. Its last 32 bytes, as
    BLAKE2b's key, make the file's own number from all the file's bytes (16
    bytes of output; a locked text's has 24, which BLAKE2b takes for another
    function, so a text and a file share no number). Its first 32 lock each
    piece with XChaCha20-Poly1305 as 5.12 has it, the whole head checked
    along as associated data. A piece's nonce, 24 bytes: the file's own number; the piece's count
    from 0, in 7 bytes, the high byte first; then 1 for the last piece and 0
    for any other, as age counts its pieces. So pieces can't be moved,
    doubled, left out or added, nor a file cut at a piece's end, without a
    check value being wrong; and a key and a nonce come twice only for the
    same bytes at the same place of the same file.
  - The start value is made as a locked text's, from the clock, a count and
    an address; Windows' random numbers are not used. Where one comes twice
    under one password, each file still has a number of its own: all that
    shows is that two locked files are the same file.
  - `:lock` reads the file twice: for its number, then piece by piece. Each
    locked piece is opened again in memory and compared with what was read,
    before it is written; and the second reading must give the number of the
    first. A file that was not the same both times, or a piece that does not
    open again to its bytes, leaves no locked file ("report.pdf changed
    while it was read").
  - Opening. What has fewer than 6 bytes, does not start with `klock`, or
    has 0 for the form's number, is no locked file ("report.klock is not a
    .klock file"), and a
    higher number is a later form's ("report.pdf.klock was made by a newer
    Kokodir"); no password is tried on either, and the box for the files
    left is not asked for them. The first piece's check value
    tells whether the password is the file's: where it is wrong nothing is
    made, not even the unfinished file. Whatever else keeps the first piece
    from opening looks the same: a piece that is damaged, a file cut inside
    it or at its end, bytes after it in a file of one piece. A piece is
    written only once its check value is right. A head that is cut, or after
    the first piece one that does not open, one that is short and not the
    last, an empty one, or bytes after the last one: "report.pdf.klock is
    changed or cut short", and the unfinished file is removed. So it is
    where every piece opened and the file's own number is
    not that of the bytes opened: Kokodir makes no such file, and one made
    to open under more than one password has one number, which fits one of
    them at most.
  - With the password `correct horse battery staple`, the start value
    00 01 … 0f and a file that holds `Sunflower88`, its 65 bytes in hex:
    `6b6c6f636b01` `000102030405060708090a0b0c0d0e0f`
    `3cefacd90595a211bb6d577c727b6052` `da5fb82e1e8286af9b8279`
    `3f893ea9291b651d0e2546f7c887d1a5`; an empty file's 54 end in
    `087800d6fed66f838defb0979ebd55eb` `ce4781833582cf9d18c7709647b5b8c5`.
  - What it is not for: a wrong password and a damaged first piece look the
    same; an older locked copy put in place of a newer one is not noticed;
    of a file with one damaged piece Kokodir gives nothing, so a second copy
    is the protection, and `:check` tells whether a copy is whole (what the
    other pieces hold, `tests\klock-example.py` can still write out, 7.5);
    nothing helps against a forgotten password. A password with an accent
    can be typed in two forms (one character or two), and only the form it
    was locked with opens.
  - The form, the words and the endings are final from the first release
    that has them: every later Kokodir reads a form a release had, and
    writes the newest only.

## 6. Out of scope

Not to be built: tabs or sessions that come back by themselves (saved tabs are
shortcuts, 5.7), dark mode or themes, a copy engine or progress window of our
own, previews or thumbnails, search across subfolders (the empty-space menu
hands both to Explorer, 5.8), archive browsing, dual panes, plugins or
scripting, a bookmark manager, other languages, an installer, auto-update,
telemetry. The words of 5.14 are neither a copy engine nor scripting: each
does one fixed thing, with no options.

## 7. Tests

### 7.1 Unit tests (logic only, no window)
At least these, with concrete examples:
- Paths: parent (`C:\` to This PC, share roots, `\\?\` paths the plain way),
  joining, leaf names, cleaning typed input (quotes, blanks, `/`, `%VAR%`, `D:`,
  `D:work`, `C:..`, `..`, a trailing backslash, "This PC", `\\?\` in front, a
  name ending in a period there and after `\\.\`, `.` and `..` on a volume
  path), telling a path from a command, comparing paths ignoring case, the
  child of A that leads to B (with `\\?\` on either side). Names ending in a
  period or a blank are found anywhere in a path (`C:\data.\x`; `.` and `..`
  don't count), and so are device names (`C:\com1\y`, `aux.log`), but not in a
  share's server or share name, nor after `\\?\` (5.4).
- Command line: folders, `--tab=` and `-t=` (also a name starting with `-`),
  duplicates dropped (letter case, trailing backslash), `.`, "This PC" (blanks
  or quotes alone name nothing), `-h`, `-?`, `--selftest`; unknown options
  (`-t` without `=`) are errors. A new window's `--tab=` (5.8) gives its folder
  back whole, `D:\` included.
- A new window's place: one title bar down and right, the same size, or the
  work area's top left if it would go off it (past the right edge, the bottom
  or the top; on a monitor left of the main one with its taskbar at the top).
- Sorting: folders first, numbers by value, each column both ways, ties by
  name, Type by the type text shown.
- Filtering: substring, ignoring case, wildcards (`*.pdf` doesn't match
  `x.pdf.txt`; `a?c` needs one character, an emoji counting as one), empty,
  non-English letters (`資*`, `äbc*`), several patterns (`*.jpg; *.png`), and
  `*a*a*a*a*a*a*a*b` on 40 a's without slowing down.
- Listing a real folder: no `.` or `..`; a missing folder is an error; This PC
  lists a drive; a path that is a file says so; a read past the most items it
  takes ends as "not enough memory".
- Shortcuts by extension (`.lnk`, `.url`, any case); extensions as Windows
  reads them (none if a blank or backslash follows the period).
- Drops: a plain drag that could move is passed on as a right-button drag;
  with Ctrl, Shift or Alt, copy-only, a right-drag, or the drop itself, as it
  is. A drop is refused on the files' own folder, on a folder being dragged and
  inside it (ignoring case, network paths too), but not on `sub2` for `sub`.
  Each drag is decided for its own files, also after one that never ended
  (its program stopped).
- The crash log: a library error that would throw (`std::map::at` with no such
  key) ends the program with exit code 3, also on another thread, the line
  naming the exception's type and message; a signed overflow ends it as
  0xC000001D, and reading past a vector's end with exit code 3 and the check;
  a stack buffer written past its end is stopped by the guard check, never by
  a return to what was written there (0xC0000005).
- The parent process: a program started by this one names it (its exe, lower
  case).
- A file read whole from its start, wherever it was at; one of 4 GB and more
  (sparse) not at all. A lone half of a surrogate pair as "?", a pair kept.
- File systems of Windows' own, in any case, this PC's system drive's among
  them; one a program serves (`FUSE-rclone`) is none.
- PowerShell's input line (`PS C:\> `) told apart from a script's question
  (`(default is "Y"): `), other text, and a line typed after it.
- Command codes (5.12): one run per item or one for all, names relative and
  never taken as an option or a command (`-`, `+`, `@`, `~` first; not a letter
  in any script, a digit, `.` or `_`), as they are inside a word, `%b` of a
  name that's all extension
  and of a folder, `%e` the first's in one run or in each, `%p` of a folder,
  a share and a drive's top folder,
  `%%`, a code
  followed by a letter; a date's pattern at a set moment, in any order, the
  same in each run, without a selection or folder, and refused with anything
  else in its braces or no `}`, or in the program's word; a value with a
  blank, `'`, `[` or `{` in quotes, as typed text with them isn't, a backslash
  before a closing quote doubled, every word coming back whole (random folders
  and names too); nothing selected, This PC, `%F` inside a word, a code in the
  program's word, quotes not around a whole word, a line too long; which
  values are plain, which programs are shells and how much (PowerShell takes
  no blank, ssh none either, cmd none when its line names another shell, the
  one that takes least kept: wsl in `cmd /c powershell -c wsl`), cmd's quoted
  first word after `/c` and a quoted command there, which runs keep their
  window open and which codes are a stop, which can't stay in a network folder
  (cmd, `.bat`, wsl and WSL's distributions, System32's bash, not Git's); wt,
  psexec and runas with codes; the words looked for in the folder
  shown; a word naming a whole
  drive, share or home folder from a value's start, by a name alone in the
  folder shown too, also as an older program
  gets it (`Ｅ` is E under 1252); characters an older program gets as others
  (code pages 1252, 932, 950); a value with a quote in it; characters that
  don't show.
- Several notes (5.12): split at page breaks (none: one note; one at the end:
  an empty note after it) and joined back, a page break inside a note becoming a
  blank; a note's title as a first line `title: ` only for a note that has one,
  or whose own first line starts that way (an empty title), a line end in a
  title becoming a blank, and only that exact start read as a title.
- Sorting a note's lines (5.12): like file names (`file 9` before `file 10`),
  ignoring case, blank lines last both ways, equal lines in order, the lines a
  selection touches, whole, not one whose start it only reaches.
- Something deleted from each line of a note (5.12): the first word with the
  blanks after it, the last with those around it, in an indented line and one
  of a single word; the first and the last character, a blank, two units that
  are one, what hangs on one, and none of a locked text, which goes as a word;
  all lines or those a selection touches, and where the caret goes. The
  caret's column of a table from Excel or CSV, or those of cells selected in
  one line, or all the others: empty cells, one selected alone, a title, short
  lines, another table above and below, quotes, also in the text above, commas,
  line ends and empty lines inside a cell, a quote alone for "the same"; none
  over two lines, with a whole line or without a table. The same columns to be
  copied, with an empty line for a line too short or a title, but for the first
  column, whose cell that is, and none for the empty lines around the table;
  and how many lines there are, whatever their cells hold.
- A table's lines sorted by the caret's column (5.12), both ways, with its
  first line on top and with that sorted too: numbers in the forms of 5.12,
  text that only looks like one, cells in quotes and with line ends, a title
  above, a line without the cell, equal ones, other tables above and below, and
  where the caret goes. The same table as CSV and with tabs, each made of the
  other, by the caret or with the lines selected, also from or to inside a cell
  with line ends: quotes added, kept and taken away, thousands in one cell
  without a wait. Its columns moved to the beginning and to the end, one or
  several, with lines too short, in front or at the end already. Lines that
  look the same deleted but for the first: blanks at the end, letter case,
  blank lines, selected lines only, and a table's line with line ends in its
  cells, also in a note with both kinds or selected from inside one, and how
  many went.
- The lock (5.12), in its plain C files as another program would use them:
  Argon2id's check value from RFC 9106; the form's worked example, letter for
  letter, which other programs make the same (7.5); the same text and key
  giving the same letters, another text another number of its own; another
  master password refused; every single bit of a locked text changed refused;
  what is no locked text (a letter less, spare bits that are not 0, a
  character that is none, another form's number, too short, too long,
  nothing) told before a key is made; a capital for a small letter refused;
  texts of 9 and 10 bytes, with other spare bits, giving the letters another
  program's base64 gives; texts of 1 and of 384 bytes locked, none of 0 or
  385. A key is made a handful of times in all: these add 2 s at most.
- Base64 for files (5.14), in the same plain C file: the examples of RFC
  4648, section 10, both ways; the bytes 0 to 255 in the lines Python's
  `base64.encodebytes` gives for them, with `+` and `/`; a full line of 57
  bytes, and the byte after it starting the next; every length up to 200
  bytes the same in one piece and in pieces of a line, and read back whole
  with the text cut after every character, every 7 and every 76; read with
  CR LF, as one line, without the last line end, and after a byte order
  mark; refused with its line's number: a blank, a tab, `-`, `_`, a 0, a
  byte over 127, a CR without its LF, also with the text cut between the
  two, a byte order mark that is not at the start or only begun,
  an `=` out of place, anything after the filled-up four, spare bits that
  are not 0; and an end inside four letters told as cut short.
- A locked file (5.14), in the same plain C file, made and opened piece by
  piece as the words do it: the form's worked example and an empty file's,
  byte for byte, and files of one whole piece, a piece and a byte, two whole
  pieces, three and a part, each the bytes `tests\klock-example.py` makes
  (7.5), by their BLAKE2b; the file's own number being BLAKE2b of its bytes
  under the key's second half, however the bytes come, and a second reading
  refused with one byte other, one more, one fewer or none; two files under
  one key and one start value with numbers of their own, the same bytes
  giving the same file; another password's key, and the key of another start
  value, opening nothing; every single bit of a locked file changed refused,
  in the mark as no locked file, in the form's number as none or a newer
  form's; every shorter length refused, and a cut at each piece's end; a
  byte or a piece added; pieces moved, doubled, left out or taken from
  another file; a file whose piece opens under a head with the number of
  other bytes; what the form has no piece for neither made nor opened (one
  that is not full and not the last, an empty one after others, one too
  long, a count that does not fit 7 bytes); a file's first bytes told apart.
- Blanks at the ends of a text to lock (a space, a tab, U+3000; not one
  inside); where a line has locked texts, and which one a place in it is
  inside, also a selection that takes the line's end along.
- A locked text as a code: a line's locked texts in its order; what was
  locked as a value in its word, in quotes unless it is plain (`Re*`,
  `a?b`, `~x`, `@x`), with no `.\` in
  front and a `\` typed after it kept, in each run of the line; `***` in
  what is shown; a shell's line
  taking only a plain one, PowerShell's only one that starts with a letter; a
  quote in it, and a character an older program gets as another, refused
  without showing it; five in a line; none naming the program, needing a
  selection or a folder, or making its word name a whole drive.
- Random inputs, thousands per run from a fixed seed, compared with Windows'
  own: the name sort with StrCmpLogicalW; filters with PathMatchSpecW where it
  reads a pattern the same way (it treats a `.` in `*.*`, a run of stars and a
  final `?` differently); `.` and `..` in a `\\?\` path with GetFullPathNameW on
  the plain path; `--tab=` folders and code values coming back whole through
  CommandLineToArgvW; two spellings being one name in lower case exactly when
  Windows' comparison says so (not past U+FFFF: U+10400 and U+10428 are two).
  And columns deleted from tables of Excel's and CSV's cells, copied or moved
  (5.12), compared with the same tables made without them, of them alone, or
  with them in the other place.

### 7.2 Self-test (`kokodir-test --selftest`)
`kokodir-test.exe` is the same compiled app as `kokodir.exe` plus the self-test,
which users don't get. It runs the real app on a fresh test folder in `%TEMP%`
(for example `%TEMP%\kokodir-selftest`) and drives it from inside the process,
through the app's own key handling and controls, never global input. It writes
one line per step (`ok` or `FAIL`, with timings) to a log next to that folder,
then the lines from its crash log (each 5 s hang, with where the window thread
was and the step it happened in; the folder goes at the end), and exits with
code 0 only if every step passed. It must:
- never take the focus (the window opens without activating), never beep,
  never show a window that waits for an answer, and never open an Explorer
  window (Windows' copy progress may flash up during copy steps);
- leave the real `kokodir.ini` and Bookmarks alone (it uses a Bookmarks folder
  in the test folder);
- use the documentation address `192.0.2.1` for an unreachable network (nothing
  ever answers there), and start the steps that cancel such a load while it is
  still running. A step that must wait on such a server uses one that no
  earlier step has asked (`192.0.2.2` to `192.0.2.22`): for half a minute or so
  after Windows gives up on a server, it answers for that server at once;
- give each step a timeout and carry on after a failed step, but stop before a
  step if the list shows the folder the test folder is in: after a failed step
  a Backspace can go there, and the following steps would create, rename and
  paste among the user's own files. A minimized window shows no rows and gets
  no keys, so every following step would fail for that alone: when someone at
  the PC minimizes it (Win+D), it is shown again at once, without taking the
  focus, the log says so, and the run goes on; should it stay minimized, the
  run stops and says why;
- share the clipboard with whatever else runs, so the user can keep copying
  and pasting: a step that copies does it again if its files aren't there, and
  a paste step first puts its file back if another program took the clipboard.
  A paste that brings in anything other than the test's own file fails, and
  nothing in the test folder is deleted: the next run first moves the whole
  folder aside (its name plus " kept"), and doesn't start until it can;
- time the window as the longest gap between two of its 16 ms ticks, minus the
  time the whole process waited for the CPU in that gap (a thread of its own
  that wakes every few ms measures that; on a quiet PC it's nothing). Things
  Windows can hold up, such as copying a program that a virus scanner reads,
  are done first on a separate thread before the timed step: a busy PC is not
  the window's fault;
- leave nothing behind except the test folder and log in `%TEMP%` (three small
  files and an empty folder in the Recycle Bin from the delete tests are fine).
  It may replace the clipboard.

The test folder starts with a few files (one with a Chinese name), a subfolder
`sub` and the test Bookmarks folder. Each scenario is an action and the
expected result:

1. Start: the test folder shows the expected item count, the status bar says
   "F1 shows the keys", and the Chinese name shows correctly. A start that takes
   6 s before its window appears leaves no line in the crash log (4.10).
2. Letters typed in the list go to the filter box and filter the list, and the
   status bar says so the first time; Esc clears the filter and goes back to
   the list.
3. Ctrl+C on a file puts exactly that file on the clipboard, readable by
   Explorer.
4. Filter "sub", then Enter: `sub` opens, unfiltered.
5. Ctrl+V in `sub` pastes the file with Windows' copy engine, and it shows up
   by itself. Ctrl+Shift+C copies the selected items' paths, quoted, one per
   line; with nothing selected, the folder's path.
6. Backspace goes up and selects `sub`, and says so the first time; Alt+Left
   goes back, Alt+Right forward, and so do a mouse's Back and Forward buttons.
   A keyboard's Refresh key refreshes.
   A first Backspace that another move takes
   over from says nothing in that move's folder, and the next one says it. Home
   is the user folder until another is
   chosen; "Make this folder Home" on `sub` makes it Home and says so, also from
   a menu opened on `sub` and chosen after moving elsewhere; the Home button and
   Alt+Home open it; "Reset Home to user folder" undoes it. A Home that can't be
   read at start gives way to the user folder, and the status bar says why. The
   user's own folder is never listed. An ini file saved as UTF-8 is made UTF-16
   with its keys kept, and then keeps a Home with Chinese letters; one already
   UTF-16 is left as it is, with its mark or without, a missing one starts
   empty, and one another program
   holds or that no one may read is never replaced.
7. Ctrl+Shift+N makes "New folder" with its name box open; a name and Enter
   rename it, and it's selected. Next to it, it makes "New folder (2)". Its
   reply arriving in a later visit to the folder opens no name box. The empty
   space's New > Folder, called the way the menu calls it, also makes "New
   folder" with its name box open.
8. F2 on `name.txt` selects only `name`; a new name keeps `.txt`. Rename on
   the item menu, with the focus moved off the selected file, renames the
   selected file, like F2. The same name, or an empty one, renames nothing.
   Under a filter, a name it hides is told, and the item in its place takes the
   focus. A row whose file is gone: its rename, Delete, Properties, menu and
   drag say so.
9. Delete sends the file to the Recycle Bin (one more item there) and it leaves
   the list. One done after the tab moved on to `sub` leaves `sub` alone. Its
   reply in a later visit keeps that visit's selection; in its own visit, it
   selects the item that followed, but not in place of one selected meanwhile.
   A held Delete's repeats delete nothing more. Delete on a tree node returns
   at once; the folder goes to the Recycle Bin on a worker.
10. A file another program creates in the folder shows up by itself. A second
    of change notices, one at every tick, reads the folder a few times, at
    least once while they come and once after the last. A notice about an item
    whose read shows nothing new
    reads the folder again 2 s later, until a read shows the file made then;
    a notice about the parent folder, or one within 2 s of a read again that
    showed a change, reads it once; one within 2 s of the folder opened afresh,
    even just after a read again showed a change, has it read again.
11. The folder shown is deleted by another program: the tab stays, empty, with
    "not available … (F5 tries again)"; once it's back, F5 shows it without the
    message. The same with the folder renamed.
12. Ctrl+T in `sub` opens a second tab on Home, not on `sub`; Ctrl+W goes back
    to one tab on `sub`. A second tab that went to `sub` and back, with `sub`
    selected, closed with Ctrl+W: the status bar names Ctrl+Shift+T, which
    brings the tab back second, with Forward to `sub` and `sub` selected; a
    second Ctrl+Shift+T opens none and says so.
13. A missing path typed with Enter: an error in the status bar, one beep, the
    tab stays where it was; F5's "Refreshed" doesn't beep. Enter on only blanks
    and quotes goes nowhere: the path comes back in the address bar and the list
    has the focus.
14. A typed folder path opens, also with `\\?\` in front, shown the plain way. A
    folder `data.` opens when typed with `\\?\` (not as `data`) and from the
    list next to a `data`, and also with `.` typed there and `data.` typed as a
    subfolder name. Next to `report`, a file `report.` is not deleted, renamed or
    cut (Delete leaves both), and the status bar says why; the same for `CON` and
    `com1` (Delete alone or with `report`, a new name, Ctrl+X, Enter all hand
    Windows nothing), named as device names. The shell refuses an item by its
    path for exactly the names Kokodir treats as device names.
15. `\\192.0.2.1\share` typed with Enter returns within 100 ms; another folder
    opened right after cancels it and is shown.
16. `sub` typed opens it in this tab, `..` goes back up; no Explorer window. So
    does a shortcut to `sub`, by its path or by its name in its folder. The test
    folder's path without its drive (`\Users\...`) or without the backslash after
    the colon (`C:Users\...`) opens it, on its own drive.
17. A folder opened, gone back from, deleted, then Forward and Back onto it:
    its entry is dropped from history and the tab doesn't get stuck.
18. Enter on a shortcut to a folder opens it in this tab.
19. Ctrl+Enter on it opens a background tab there; the current tab stays. No
    Explorer window.
20. In a tab whose network folder is unavailable (set directly), Ctrl+V,
    Ctrl+Shift+N and a file dragged over the tab return within 100 ms. With the
    list on a network folder that stopped answering after it was read:
    Ctrl+Shift+N keeps the window answering (no tick waits half a second for 1
    s); Ctrl+V, Ctrl+C on a file, the empty-space menu, Alt+Enter, a drag out
    and the end of a rename each ask the server first and give up within 1.5 s,
    naming it, and so do Ctrl+C and Alt+Enter on a network drive in This PC;
    a file dragged over the list or a folder's row is refused within
    100 ms, and the row takes the drop once the server has answered for the
    folder shown and then for the row, in that drag only; once the server says
    the row's folder isn't there, it is asked no more, the row isn't lit and the
    folder shown takes the drop; a program's row asks for its own icon without
    holding the window. The reply, once Windows gives up, says why before any
    later step. A tab on a share that stopped answering refuses a drag over it
    within 100 ms while a worker asks the server, and takes the drop once it has
    answered, in that drag only. Yes to saving the tabs with one on a share that
    never answers comes back within 4 s, keeps the window open and names the
    share; Ctrl+S with such a tab writes nothing and says so within a few
    seconds; Yes at a close after that tab is closed saves the others at once.
    A path through a symbolic link to a share counts as on the network, the
    link's own folder as on this PC (only where a link can be made: Developer
    Mode or an administrator; elsewhere the step says it checked nothing).
21. Enter on a shortcut to a folder that doesn't exist: the status bar names
    it, the tab stays, no program window appears. Enter on two shortcuts to
    files that are gone, or on a file or a web link (`.url`) on a share of this
    PC's that doesn't exist, returns at once with the reason in the status bar.
    Enter on two shortcuts to folders created while they were missing (they
    say "file") opens them in background tabs, not in Explorer.
22. F5 held (20 repeats) while a folder loads starts one load; Backspace held
    goes up once while the folder above loads.
23. A change notice while a folder is being opened doesn't cancel the open; the
    new folder is shown.
24. A slow refresh shows "Loading…", which then goes away, and the earlier
    status message comes back; F5 still says "Refreshed".
25. A program's own icon arrives after its folder is shown. In a folder of 300
    shortcuts, own icons are read for a screenful of rows and a few more;
    scrolled to the end, the last rows get theirs, about two screenfuls in all.
    A `.cur` file's row shows its type's icon without the window asking Windows
    about the type.
26. Sorting by Type puts the column in order. Clicking a column header sorts
    sizes and dates largest and newest first, names and types A to Z; a second
    click reverses the order. On This PC, F2 on a drive opens no rename box, nor
    does the list's own rename; F2 and Rename there, and Rename on a drive or
    This PC in the tree, say they can't be renamed here. Ctrl+X on a drive cuts
    nothing and says it can't be cut here, and a drive's menu has no Pick.
27. The Bookmarks folder exists and is the tree's first root, "Bookmarks";
    empty, it keeps its arrow, and F5 lists a folder made in it.
28. Context menus can be built for This PC, a drive and a file. A shortcut's
    Open file location shows the target's folder in this tab with the target
    selected, from the list and from a bookmark. With This PC copied (an item
    with no file path), the empty space offers Paste. A tab made on a file
    (`kokodir <file>`) shows its folder with the file selected, in one read,
    also when a failed move overtakes that read. A refresh that finds a file in
    its folder's place shows that file's folder with the file selected and no
    filter. Open on a program's menu starts it in its own folder, like Enter. A
    folder's menu has Open in new tab, which opens a background tab; a file's
    menu doesn't. The one item Create shortcut makes is selected once it shows
    up, but not if the selection changed in the meantime.
29. A file dropped (a drag simulated in the process) on a second tab is copied
    into its folder; while over it that tab shows as current, and afterwards
    the real one does again. With Ctrl held, a drop that could move copies at
    once without asking (the menu for a plain drop is checked by hand). A file
    dropped on `sub` in the list goes into it, and the row is highlighted while
    it's over it. A drag carrying `sub` is taken by another folder's row but not
    by `sub`'s own, a file's row or the test folder's tab; one that can only make
    shortcuts is let through, even over its file's folder. While a drop on `sub`
    would ask, the tip says "Copy or move to sub" with no icon; with Ctrl,
    Windows' own "Copy to sub"; after the drag leaves, nothing. Over the column
    header the drag goes to the test folder and no row is highlighted; a
    shortcut's row whose folder was deleted isn't highlighted. After a drag
    that never ended, the test folder's own files are refused over it all the
    same.
30. Middle-click on a folder in the list opens a background tab there; the
    current tab stays. A click below the last row picks nothing; one on a file's
    icon or size, or in the space in front of its row, picks that file; the
    space is at least an icon wide, and the pointer in it lights the row. A
    right-click in that space, the pointer moving a pixel while the button is
    down, picks the row alone, or keeps the group it is selected in, and asks
    for the menu once, at the pointer, with no drag; a second click at either
    end of the space on a selected row starts no rename. The header's "Name"
    starts at most 8 pixels (at 100%) right of the icons, and "Type" as close
    to its column's edge.
31. Middle-click on a tree node opens a background tab there; on a program's
    bookmark it starts nothing and opens no tab. Arrowing onto a bookmark that
    claims to be a folder but leads to a file, or onto the program's bookmark,
    starts nothing, and a drag held over that bookmark reads nothing there.
32. The tree lists the drives under This PC. A drive arriving or leaving
    (Windows' notice, sent by the test) re-reads This PC and leaves the rest as
    it was.
33. Expanding a tree folder lists exactly its subfolders, not the hidden ones.
34. With a subfolder `one` and a shortcut `sub.lnk` in Bookmarks, the tree
    rebuilt as at start: Bookmarks open, listing "one", then "sub".
35. Moving to the "sub" bookmark with the keyboard opens `sub`.
36. Creating `Bookmarks\two` shows "one", "two", "sub" by itself. Of a
    subfolder and a hidden one created in `Bookmarks\one` without any watch
    seeing it, Left and Right show the new one, not the hidden one. One created
    while `one` is read again, after that read listed it, shows once the read is
    in.
37. A 10,000-file folder loads within the target of 4.7.
38. Filtering while scrolled to the bottom shows the matches from the top.
39. Filtering and sorting 10,000 files are within the targets of 4.7, sorting
    also with all selected, which stay selected (each speed step allows twice
    its target). A folder's read comes back sorted and isn't sorted again,
    unless the sort changed in the meantime; then it shows in the new order.
40. Copying 10,000 selected files to the clipboard is within the target of 4.7,
    and the clipboard holds 10,000 files. With the clipboard held open by
    another thread, Ctrl+C says so, not "copied", and Ctrl+V, Ctrl+X and
    Ctrl+Shift+C each answer within 100 ms and say why; Ctrl+V pastes nothing.
41. With three tabs (test folder, `sub`, This PC), Ctrl+S leaves one shortcut
    per tab in `Bookmarks\Tabs`, in order: an old shortcut there is removed, a
    text file stays. After closing two tabs, Ctrl+O opens `sub` and This PC after
    the test folder and shows `sub`. A tab on a folder whose name is too long for
    a shortcut's file name: Ctrl+S says the tabs can't all be saved and leaves
    the files as they were. A tab on `R&D` shows the `&`, with its name starting
    where a plain one does, and it, `A&B&C` and `Q&A notes` are as wide as a
    plain tab. With a file where `Bookmarks\Tabs` would be, Yes to saving at a
    close keeps the window and says why; No lets it close, Cancel keeps it. A
    second save while one is writing waits for it and leaves only its own
    shortcuts, also behind another window's lock (simulated), but not one aimed
    at another Tabs folder; a held Ctrl+S saves once; Ctrl+O waits for a save; a
    save that can't delete a read-only old shortcut writes nothing; Yes at a
    close asks the Tabs folder's server too; the next save removes a "7
    left.lnk.new" that a cut-short save left; a save whose second shortcut
    can't take its name (a folder has it) leaves both old shortcuts, and the
    next save only the new set. (While 300 shortcut saves send
    notices, Windows reports no other change, so the test then creates a file
    each second until the list notices one.)
42. With `sub` right of the current tab, Ctrl+Shift+PgDn twice moves the
    current tab to the end, still current; Ctrl+Shift+PgUp twice moves it back.
43. In the 10,000-file folder, a 5-row scroll asked for by the program (a tab's
    saved place) takes under 25 ms, not the glide's 50. Scrolled down: a file
    added while the window is minimized is listed, and after restoring, the list
    is scrolled where it was, also when a copy of picked items ended while it
    was minimized. Ctrl+Shift+3 shows the icons, drawn by Windows
    from its large icon list, the focused file still focused and the button
    showing a list; scrolled, a refresh keeps the place. The button goes to
    details, drawn by Kokodir again, and back; Ctrl+Shift+6 shows details and the
    button a grid.
44. With three tabs, a press on the first tab that slips just into the next
    moves nothing; pressing `sub` makes it current at once, and dragging it to
    the end or start of the bar moves it there.
45. The wheel over the tabs, down (first in four small touchpad steps), shows
    the next tab each time and stops at the last; up goes back to the first. At
    the window's top edge above the first tab it switches too. With 30 tabs, a
    step onto a tab in view moves and rebuilds nothing, and a step past the
    bar's end scrolls only as far as that tab needs. After a double-click's
    time, a press on the current tab's × that comes up off it closes nothing;
    a click on it closes the tab, and a click at once on the next tab's ×
    there closes nothing; the status bar names Ctrl+Shift+T, which brings the
    tab back. A press on the × whose mouse another window takes closes
    nothing when the button comes up there later. Drawn while a drag is over
    another tab, no tab has a ×. Switching between icons and details forgets
    the scroll place of closed tabs too, and that of a folder still being
    read. The second click of a double-click
    on the last tab's ×, on the bar where that tab was, opens no tab.
46. Ctrl+T from the first tab adds the new tab at the end. A worker reply
    number broadcast with a stray pointer, or with an object no worker handed
    over, does nothing, nor does a word's progress (5.14) with no run on; the
    window's own message numbers broadcast empty close,
    switch or move no tab and open no menu; replies that carry no object say
    nothing in the status bar. With one tab, a double-click on it opens none.
    Under Windows' title bar, a double-click or middle-click on the empty bar
    right of the tabs opens one on Home; a middle-click that closes the last tab,
    and a second one right after in the same place, open none. With the tabs in
    the title bar (Windows 11, 5.1): the client area starts at the window's top;
    the tab row is as tall as the caption buttons and ends, "+" included, where
    they start; right of the tabs the bar answers "not mine" and the window
    "title bar", a tab belongs to the bar, and the row's top edge resizes the
    window; a double-click there maximizes and opens no tab, a middle-click
    opens a tab on Home. In Windows' own picture of the window, the current tab
    has the toolbar's gray and the bar and "+" the bar's gray. Maximized, the
    window answers for the caption buttons, which Windows no longer finds under
    the mouse: minimize, maximize and close at their middles, close also at the
    top edge and the corner, title bar just left of them; restored, Windows
    answers again.
47. In the tree (a drag simulated in the process): This PC refuses a file, and
    the reason in the status bar stays after the drag leaves, and goes when it
    moves on to a folder that accepts it or to the list; a closed folder in
    Bookmarks is highlighted, opens after being held over for a moment, and a
    drop copies the file into it.
48. A drop on the bookmark to `sub` copies the file into `sub`. A drag of the
    file in `two` is refused on `two`, and one of `sub` on its bookmark, saying
    why.
49. Only the current tab's name starts with a bullet. A lone tab is 150 wide (at
    100%); with more than fit at that width, all share one narrower width that
    ends at the bar's end; below 80, all are 80 and the bar shows its arrows.
    With three tabs, the current one has the toolbar's gray low inside it and its
    outline colour at its top, the next one the bar's gray (5.2).
50. A tab the control selects by itself (as assistive tools do) switches to its
    folder, like a click.
51. Windows' message for a monitor with different scaling (4/3, with the new
    place) rescales the font, the columns, the tabs, the notes' strip (as tall as
    the tab row, with the notes right below it) and the picked items' part of the
    status bar; the message for the old scaling restores them.
    With `NotesFont` naming Consolas the notes take it, as large as the window's
    font and `i` as wide as `W`; their text and the other fonts stay. A
    name that is no font's gives one with `i` as wide as `W` too, and an empty
    one the window's font again.
52. A file created in the 10,000-file folder while it's still being read, coming
    from This PC so no watch covers it yet, shows up by itself; a read of the
    folder shown that started before the folder's last change (simulated) is
    followed by another.
53. A word an input method types at once goes into the filter box whole. A
    folder that fails to open leaves the shown folder's filter, also one that
    fails after taking over from another one still loading.
54. With a broken `rundll32.exe` in the folder, typing `rundll32` runs Windows'
    own: no `Can't find`. A typed command is looked up and started on a worker:
    with the PATH's first folder on a server that never answers, the key press
    returns within 100 ms, and its `Can't find` comes later and leaves the focus
    where it went. A name ending like a program name and starting with `www.` is
    a web address, with `http://` added; without the `www.` it's not a program,
    and one that only starts with `home`, `ftp` or `www` is no web address. A
    notes line `www.name/sub` asks about `http://www.name/sub`; with a folder
    `www.name` here it opens `sub` in it.
    A name with a blank after its period is not a document's.
55. A tree folder with 10,000 subfolders shows them all, and the window never
    waits half a second; nor does a tree read that takes 1.5 s (simulated).
56. A high-contrast theme's colours (applied directly, the user's theme
    untouched) replace the white and gray in the window, list and tree, and the
    white comes back afterwards. Windows' message that its colours changed
    brings those of the theme in use. Ctrl+M in a window without notes says
    that the folder can't be written to.
57. With `Bookmarks\one` open in the tree (showing `deep`): after `one\new` is
    created, F5 leaves Bookmarks as it was, shows "deep", "new" under `one` and
    says "Refreshed". Opening the empty `new` removes its arrow; after
    `new\inside` is created, the Refresh button shows it under `new`.
58. Ctrl+Backspace in the address bar deletes the last word (5.3); Esc puts the
    path back and returns to the list.
59. The splitter dragged 1000 pixels past the window's right edge makes the tree
    as wide as the layout allows, never past the edge; dragged back, the old
    width. Ctrl+B in the tree hides it: the list is full width and focused, and
    Tab and Shift+Tab go between it and the filter box; pressed again, the tree
    is as wide as before. The notes (5.12): under the tree, 190 pixels high at
    100% with their strip, empty at start. The line above them dragged to the
    window's top leaves the tree its minimum height; dragged back, theirs. They
    have the tree's colour, a pale one-pixel line in each gap, and a slow drag
    redraws both the old and the new line. Typed text is in their file, UTF-8,
    two seconds after the last key, not before. Esc goes to the list; Tab goes
    from the tree to the notes and on. A file dragged onto them (also with
    Shift) leaves its path as a line and is answered with a copy; text is copied
    the same way; a right-button drop leaves the path with no menu; a name
    ending in a period keeps it; a drag whose source says its file list is
    another kind of medium than memory leaves nothing. What was dropped is
    saved, and another program can read the file but not write it. The notes'
    menu grays Cut, Copy and Delete with nothing selected; in notes that can
    only be read, Cut, Delete, Change note title and all that Lines has, not
    Run this line; in empty notes, Run this line and all that Lines has as
    well; and all that Table has where there is none, but never Lines and Table
    themselves. Its lines but Cut have a letter each that no other has, and
    those of Lines and Table the numbers 1 to 9 and 0, in order. Ctrl+M in the
    notes hides them (the tree takes their place, the list gets the focus); with
    the tree hidden too, Ctrl+M brings both back. Ctrl+Shift+M in the notes
    puts them across the bottom of the window, as high as before and with the
    focus, the tree and the list ending above their line. There the line,
    pressed under the list, sets their height up from the window's bottom and
    leaves the list its minimum; Ctrl+B hides the tree alone, and Ctrl+M the
    notes alone and shows them alone. With both hidden, Ctrl+Shift+M shows
    both, the notes under the tree, each where it was; with the tree hidden
    and the notes with it, it shows the notes at the bottom and leaves the tree
    hidden; once more, all is as it was. Ctrl+S saves at once, says so
    and creates no `Bookmarks\Tabs`. Two lines dropped on the address bar leave
    the first there, focused, answered with a copy; text that its source says is
    another kind of medium than memory isn't taken. Empty, the notes show their
    pale name; with a space in them, they don't. Ctrl+Enter on the second of
    three lines, `sub`'s path, opens `sub`; on a tab and quotes, nothing. The
    test's file pasted in leaves its path as a line, after text on a line of its
    own.
    WM_ENDSESSION saves the notes before it returns. Sort A to Z with nothing
    selected sorts all lines, numbers first and the blank one last, selects
    them, and one Undo takes it back; Sort Z to A with a selection across two
    lines sorts only those. Uppercase changes only the selected part of two
    lines, but for a locked text in it, leaves it selected, and one Undo takes
    it back; with nothing selected it changes nothing; Lowercase with all
    selected changes all. Delete first word with nothing selected takes each
    line's, and Delete last character only those of the two lines selected;
    Delete this column takes the caret's out of the table around it, and Delete
    other columns leaves those of two cells selected; one Undo takes each back.
    Where no column is meant, all that Table has is gray but Tabs to commas.
    The four of Sort by this column sort a table below other text by the
    caret's column, the first line staying on top or sorted too, and one Undo
    takes each back. Commas to tabs changes the CSV table around the caret,
    leaves it selected and is then called Tabs to commas, which changes it
    back. Move this column puts the caret's, or those of two cells selected,
    first or last, in a line too short as well, but not a title; the caret goes
    with it. Delete duplicate lines leaves the first of each and the blank
    ones, says how many went, and with lines selected looks only at those. Copy
    this column puts the caret's on the clipboard, with an empty line for the
    title, and those of two cells selected, also in notes that can only be
    read, and changes neither them nor the selection; with two lines selected
    it leaves the clipboard alone, and where another window holds that open,
    the status bar says so. Delete first character takes an emoji with the
    U+FE0F behind it and changes no other line; an emoji's colour alone, first
    in a table, costs no line end as its lines are sorted, nor a keycap's frame
    put first in a note another character. The line end in front of an emoji
    with the U+FE0F stays, from 80 places on the stack, 512 bytes apart: as the
    notes are shown, as a tool or a drop puts lines in, and as Undo and Redo
    put them back. A right-click near the end of an
    empty cell puts the caret in it. In a table of 300 lines the line clicked
    stays where it was in view, both when its column is deleted and when the
    table is sorted by it, with Word wrap off, scrolled sideways, and on, and
    one Undo puts the caret back there, in view; the line stays so too when it
    is a wrapped one clicked in its last row, and nothing flashes; a long line
    selected with Word wrap off shows its start, and what Delete other columns
    leaves is in view, as is a cell moved from the end to the beginning. With
    Word wrap off, a long line is one line, the bar along the bottom is there,
    the text, the selection and Undo are as before, and typing at the line's
    end scrolls to it; Shift and the wheel and a sideways wheel scroll to the
    longest line's end and no further; a short note has no bar; on again while
    a long note is scrolled sideways, its lines wrap from their start and the
    bar is gone. After typing, "+" shows a new empty note with nothing to undo;
    the strip reads 1, 2, + and the file holds the first note and a page break
    right away. The current note's tab is white down to the strip's bottom, the
    other gray. The wheel over the strip and
    Ctrl+PgUp/PgDn show the note before and after, each with its text;
    Ctrl+PgDn past the last shows a new one, and on that empty one makes none
    and writes nothing. A note left empty is removed when another is shown, and
    the next moves up. Change
    note title (sent the way the menu sends it) opens a box over the note's tab
    with the focus, the title, and room for 20 characters; Enter keeps "Shopping
    & more", which the tab shows instead of its number, the note's text
    unchanged and the file starting `title: Shopping & more`; Esc keeps the old
    title. The Enter that kept a title, held on, types no line in the notes;
    one pressed in them types one at each repeat, until they lose the focus and
    have it back. A key held on after a menu types nothing, in the notes or the
    list, until it is pressed anew (5.9). A click on another tab while the box
    is open keeps
    the typed title,
    and that note, emptied, stays; only blanks brings the number back, and a
    note's own first line `title: tea` stays text. Ctrl+S in the box keeps the
    title and says "Notes saved"; Ctrl+M there keeps it, hides the notes and
    gives the list the focus; Ctrl+Shift+M there leaves the box open with the
    focus, both ways; a sign-out (WM_ENDSESSION) keeps it in the file;
    so does another window coming to the front, after which the focus is to come
    back to the notes. A title with U+2028 and a bell is kept as the notes' box
    keeps them, and the notes read again stay writable; so do notes with a lone
    half of a surrogate pair, saved as "?". A note shown again has
    its caret and first visible line as before; without Word wrap its place
    sideways too, which another note with long lines doesn't take over, and
    which stays when the notes are read again with the focus in them, or goes to
    the lines' new end if another window made them shorter. Ctrl+Enter on a
    line of a second note goes there too. Picked items (5.13): files picked by
    Pick, one of them twice, make two, "2 items picked" at the right end of the
    status bar, the files where they were; in the narrowest window the messages
    still have a part of their own. A Move or Copy that Windows' copy engine
    gave up (its worker's reply, simulated) leaves them picked. Copy picked
    items here copies both, from two
    folders, into the folder shown, on a worker; then none are picked and the
    part goes away. Their menu's Copy here, opened on a folder no longer shown,
    copies nothing there. Move picked items here moves them. Through Windows'
    accessibility interface the notes' tabs read "1", "+" and the status bar "2
    items picked".
60. With `Bookmarks\one` shown in the list and open in the tree, `one\later`
    created by another program shows up under `one` by itself.
61. A shortcut to `sub` created in `one` the same way shows up too, after the
    subfolders, with its own icon and no arrow.
62. With the list elsewhere, `later` deleted and `one` re-read (as after a node
    menu's command): the tree shows `deep`, `new`, `sub`.
63. With a `subst` letter for `pack` and a shortcut made through it to
    `pack\target`: with the letter gone, the shortcut still opens `pack\target`.
64. "Bookmark this folder" on the test folder's tab writes
    `Bookmarks\<name>.lnk`, shown in the tree. A shortcut another program
    creates in Bookmarks while another folder is shown appears in the tree and
    goes when deleted. Two folders named `logs`, the first on a server that
    never answers, the second bookmarked a second later while the first still
    waits: each gets its own shortcut (`logs (2).lnk`); a bookmark that can't be
    written leaves no file and says so. A drag held over This PC in the tree is
    refused: only a folder takes a drop. A tree folder whose server says it
    isn't there refuses the drop and says so. A bookmark to a folder on a server
    that is off stands for that folder, and a drag over it is refused within
    100 ms.
65. The seven toolbar buttons and the filter box have the tooltips and
    accessible names of 5.1. The buttons and "+" are flat: their corners show
    the gray behind them. The "…" menu has its 12 lines in four groups, each
    with its key (Reopen closed tab, Ctrl+Shift+T), a check by Folder tree while
    the tree is shown and none by Hidden files; its Hidden files shows them as
    Ctrl+H does and then has a check, and a second time hides them; its Notes
    at the bottom puts the notes there as Ctrl+Shift+M does, with a check only
    then, and a second time back under the tree. Told by a
    draw notification that the mouse is over Back, the window draws it 239, 242,
    245 in a frame of 209, 217, 224, and pressed all 209, 217, 224; with
    neither, Back draws itself. The empty filter box shows its funnel and no
    word; with text, no funnel. The list has a line under each row except the
    selected one, none below the last, and the same line under its column
    header, which is GitHub's gray with no white left (5.2), drawn into a bitmap
    the way Windows prints them; a name's darkest pixel is near black, and none
    of a date's is darker than its gray. With focus frames hidden, the focused
    row keeps its line. Its rows are 5 pixels (at 100%) taller than Windows
    makes them, and the tree's nodes too (rounded down to an even height). Its
    rows drawn by Kokodir and by Windows (a switch makes Windows draw them, given
    its icons and so its own row height) are identical pixel for pixel: plain,
    selected, list unfocused, hovered, hovered and selected, framed, highlighted
    by a drag, and cut with "…" in columns 40 to 85 pixels wide; the same in a
    second list at 100% scaling (a window that isn't DPI aware).
66. Shown by a tab switch, This PC gets its own change watch and the folder
    shown before loses its: This PC loads once, and a file created in that
    folder reloads nothing. A drive arriving while This PC is read gets it read
    again; a switch that another move overtakes still moves the watch; going up
    keeps a refresh the old watch asked for.
    A switch that a failed move overtakes still shows its tab's folder, with the
    error, from its own read: at once if that read is back, otherwise the tab
    waits, and a refresh in the meantime reads nothing. A message shown in the
    meantime stays and the address bar is left alone; Enter there on a
    subfolder's name opens it once the folder is read (but not after Esc, nor
    once the focus moved to the notes); Ctrl+` then opens the terminal in that
    folder; a read that comes back with an error shows the tab unavailable at
    once (a chosen Home's at start too); a move that lands after the switch's
    read continues from that folder; a change that read already saw is not read
    again in the move's folder; a hint about the move waits for it when that
    read fails first. A tab made on a file whose read a move overtook goes where
    the move goes.
    A refresh that a failed move replaced is asked for again, keeping a newer
    request to select an item; one that a move replaced, or that a rename asks
    for while a move loads, isn't read again where the move lands. A rename box
    opened while a move is out is gone when it lands, and its typed name isn't
    given to the file; the same with the saved tabs coming in after Ctrl+O, a
    typed path that fails and brings its filter back, and New folder's reply
    clearing the filter (its new folder then gets the box); with no filter to
    bring back, a failed typed path leaves the box. A rename that waits for a
    read opens no box once the address bar has the focus, or once the user has
    opened one.
    Enter on 400 folders opens 400 background tabs within a second; a folder
    chosen with 16 files opens in a background tab when another tab came up
    while "Open 16 files?" was asking. A notice from the old watch reads
    nothing; one from the new watch reads the folder. A move to the folder shown
    keeps what's typed in the address bar in the meantime; a Back to it still
    updates Back and Forward. A This PC tab left while its list is emptied keeps
    its selection.
67. Open in new window would start this exe on the folder, one title bar down
    and right, the same size, not maximized; Ctrl+` would start Windows Terminal
    (or cmd) in the folder shown, and on This PC in the home folder (checked
    without starting them; the key itself by hand). Windows really starts a
    copy of this exe under another name, which shows no window and reports how
    it was started: Enter on it runs it in its own folder, and Enter on its
    bookmark in the tree starts it; Ctrl+`'s call passes on its arguments and
    folder, and starts no cmd in a network folder, saying why. Two shortcuts
    to it in `sub`, one with arguments (a %VAR% among
    them), a hotkey and Run minimized, one with a Start in of `%SystemRoot%`
    and an odd window state, start from Kokodir with the folder, command line,
    window state, hotkey, monitor, error mode, environment and shortcut Windows
    gives them. With the shortcut or the program marked as downloaded, or the
    shortcut set to run as administrator, Kokodir leaves it to Windows.
    Its name typed in quotes, or with a space or period after it, starts nothing
    from the folder shown; a two-word shortcut to it, typed with a space after,
    in quotes with blanks around, named `v1.2 probe.lnk` (also next to a folder
    `v1.2`), or as a `file:///` address with the blank, starts it. Such a
    folder, or a shortcut to it, is not handed to Windows by name, alone, with
    arguments, or as the program of a line with codes. A copy named
    `kokodir-probe.12.exe` is not started by `kokodir-probe.12`, typed alone,
    with arguments, or as the program of a line with codes, as Windows adds
    `.exe` to no name that has an ending; by its path it starts.
    Ctrl+Enter on a notes line that names the shortcut asks first: with No,
    nothing runs, the status bar says so, and a rename box opened in the
    meantime closes without its new name; with Yes it runs. A line over 500
    characters, or with U+202E, isn't run; a path that can't be read leaves no
    line in the address bar; a held Ctrl+Enter's repeat goes nowhere. A line
    that is the program's path asks before it's opened; Yes with "Don't ask
    again" opens it and the next line runs without asking, but not one with a
    character that doesn't show.
    With the test folder on the PATH: a copy in the test's tools folder isn't
    taken for the PATH's, which runs; an exe directly in Downloads or on the
    Desktop (the user's or the shared ones, in any case) gets no tools folder,
    one in a folder of its own there does, and a name found nowhere then says
    why; with the test folder off the PATH, the copy in the tools folder is
    taken and runs in the folder shown; counted as a console
    program, it ending with code 3 in a line with a code is told once it has
    ended, but not in a line without one, and for a line run for two items, in
    1 of 2 runs; its two runs of 300 ms go one after the other; the first of
    two ending with 0xC000013A, as one its user stopped, keeps the second from
    starting and says so, and so does a program gone before its second run;
    a close while a second run of 1.5 s is to start
    leaves the window open, once, saying why, and the line then ends as it
    would; not counted as one, it isn't told; cmd.exe and a .cmd file are
    console programs, Explorer and Kokodir are not; Ctrl+`'s terminal is
    Windows Terminal or System32's cmd, never a wt.exe or cmd.exe put in the
    tools folder, and a lookup that leaves the folder out doesn't find the copy
    there. A line for
    cmd, or for a .cmd file there
    by its name, isn't run in a network folder, nothing asked of the share; the
    copy's name followed by a word holding
    a folder runs the copy with that word, not a copy in a folder named after
    the line's first words, nor that one when the line is typed in quotes
    ("Can't find"); a word with a lone surrogate goes as typed; a PATH
    program that doesn't start opens no shortcut the whole line names; on This
    PC it runs in the home folder. When another tab comes up while a notes line
    asks, the line continues from where it was taken: the copy runs in the test
    folder, and a shortcut to a folder opens in a background tab.
    Codes, with 16 files created (a blank, a `-` and an `&` in their names): a
    notes line with `%f` and two selected runs the copy once with each path,
    after one question that says 2 times; typed, `%N --x` runs it once with both
    names in the folder shown, asking nothing; with a folder `v1.2` and a file
    selected, `%e %b` gives both runs `v1.2` first, and the folder's name
    whole; one that would run 16 times asks,
    typed too, and with No runs nothing and stays in the address bar, selected;
    typed with U+202E it isn't run, and the status bar doesn't mention the
    notes; with nothing selected, `%b` runs nothing and says why, and a notes
    line with `%{%Y-%m-%d}` runs once with the day, shown in its question;
    cmd isn't given the name with the `&`; `cmd /c kokodir-planted %n` runs
    nothing while a `kokodir-planted.bat` is in the folder shown, and says
    which; a copy whose name has a blank, typed in quotes (`"kokodir probe"
    %n`), runs. Run this line on the notes' menu goes to the folder on the
    caret's line.
    A copy that faults inside a DLL, in its window procedure, logs exception
    0xC0000005 outside the exe. A DLL loaded by name is never taken from next to
    the exe. Open in Explorer and Search in Explorer are checked by hand.
68. After a round that fills the caches, 25 rounds of opening `sub`, going back,
    and opening and closing a tab on `made` leave the process's handles within
    15, and its GDI and USER objects within 4, of where they started.
69. Notes changed in another window (its hold on their file, while it has a
    change to save, simulated by a handle the test keeps): a key typed then is
    undone at once, the caret staying, and the status bar says why; so is a
    title kept with Ctrl+S, which then doesn't say "Notes saved"; Delete this
    column takes nothing out then, the caret staying; a right-click, the caret
    out of view, gives them the focus and so shows a change written then, the
    lines in view staying and the caret in the line under the pointer; showing
    another note leaves the re-read two and a half seconds after the window
    came to the front, which shows a change written then; Ctrl+S with nothing
    to save reads them at once. Saved there again and let go, with no read in
    between, a key typed in the older notes is undone, the notes as saved there
    shown and the reason given; typed again, it is saved two seconds later and
    the file let go. Made read-only, the file isn't written: a key typed is
    undone, the
    notes then only to read, saying why, also when the focus comes back; made
    writable again, the focus lets them be changed. Saved as UTF-16, they can
    only be read once focused: the status bar
    says why, and so do Ctrl+S and "+", which makes no new note; the same with
    UTF-8 text holding characters the box would change (U+2028, a bell), the
    file unchanged and never held after an edit, a save and the focus leaving
    and coming back. Saved as UTF-8 again, the focus makes them writable. A byte
    order mark is not part of them; CR CR LF, CR and LF are each a line end. A
    file of three notes shows three; re-read with two while the third is shown,
    it shows the second. A title typed while another window takes the note
    before it away is undone as it is kept, though the notes are due to be read
    meanwhile, and goes to no other note. With four titled notes at the bottom,
    the fourth shown, its tab lies past where the strip ends under the tree:
    Ctrl+Shift+M while its title is typed leaves the tab in view in the
    narrower strip and the box over it, inside the strip; at the bottom again
    the box is over the tab there; with no box open the tab is in view under
    the tree as well. A note of long lines scrolled down, left for another
    while Ctrl+Shift+M gives the notes another width, comes back with the same
    text first in view. With 1000 notes, "+" makes no 1001st;
    a file of 1001 is read-only, its first 1000 shown; reading 1000 and "+" hold
    the window well under 2 s. Locked so it can't be read, the notes can only be
    read, saying why; locked so only after they were read, a key typed is
    undone, saying why. Swapped for one that can't be written, a save reopens it
    and writes, also over the start of its own text left over the old, but not
    over what was written there meanwhile, which stays and
    the status bar says so; held elsewhere too, so it can't be opened, a close
    leaves the window open and says the notes can't be saved, and so does the
    next one if something was typed since; a rename box
    open then closes without its name; a note's title being typed then is
    kept, and the notes get the focus. Deleted by another program, they stay
    in the box, only to read, saying why, and no empty file is made; put back,
    they are read again; a key typed when the file has just gone is undone.
70. A day's work, checked on disk: a file of 70,000 bytes and one named in
    other scripts (with an emoji), each with its own time. Ctrl+C and Ctrl+V in a
    second tab copies both with bytes and times, leaving the originals; Ctrl+X
    on the big copy and Ctrl+V in a third tab moves it with its bytes and time; a
    new name in other scripts with F2 and Enter renames it on disk, selected;
    Delete puts it in the Recycle Bin, whose record has its path, the delete's
    time and its size. Pastes are guarded as in 7.2's rules above. Picked items
    moved or copied keep their bytes and times too.
71. A drive letter for a test folder, made the way subst makes one, shown in a
    tab: a typed line whose `%d` works on all of that drive asks, even after
    "Don't ask again", and with No runs nothing; removed, with the notice subst
    /d sends, the tab stays on it, unavailable, and the folder keeps its file.
72. A folder whose name ends in a blank opens from the list as itself; Delete
    on a file whose name ends in one leaves it and says why (5.4). Typing `nul`
    starts nothing: the status bar says it can't be found.
73. A junction back to its own folder (as mklink /J makes) opens three levels
    deep as itself, and Enter there goes one deeper; one that leads to itself
    leaves the tab where it was, with the error and a beep; the window waits no
    longer than 100 ms. A path over 260 characters, typed or reached with Enter,
    opens where Windows lets this program use long paths, and elsewhere leaves
    the tab, naming the folder, with a beep (3, 4.3).
74. A program another program holds with no sharing, and a file under a
    byte-range lock, are listed with their sizes, the program's own icon read
    finishes, and F5 reads them again; the window waits no longer than 100 ms.
75. A file another thread writes every 10 ms for 3 s while its folder is shown
    gets the folder read 3 times or more in that time, at most once per 400 ms
    of writing (12 on a quiet PC); the selection stays, the window waits no
    longer than 100 ms, and the size shown at the end is the one on disk.
76. 100,000 files fed into a tab on an empty folder, the way a read hands them
    over, are taken in within 0.2 s; a filter finds every match and a sort with
    all selected keeps them selected, each within 1 s. The folder's own
    creation notice is let through first.
77. A status text of 70,000 characters reads back whole.
78. Locked texts (5.12), their boxes made but never shown, filled in and
    pressed by the test. Cancel at the master password's box locks nothing
    and says "Not locked". Lock a text on a selected word with the blank after
    it fills the box in with the word alone and its length; a master password
    of 5 characters, one typed differently the second time, and one with a
    blank at its beginning or its end are refused in the box's line; the
    locked text takes the word's place and leaves the blank. Saved, the file
    holds the locked text and nowhere the word; Ctrl+Z takes it back in one
    step. Copy this locked text, on the menu with the
    caret inside one, puts the word on the clipboard with the three marks
    that keep it out of the history, asking nothing. A right-click on
    another locked text than the one the selection is in puts the caret
    there, and the copy is of the one clicked; inside the selection it
    changes nothing. After the 10 minutes'
    timer the master password is asked for again: Cancel copies nothing; one
    with a blank at an end keeps the box open, which says so; and another
    master password copies nothing either, which the status bar says and the
    window does not hold. With Keep it ticked no timer runs, and the next
    copy asks nothing. A locked text with a letter missing is none, and
    nothing is asked; with one changed it is refused as another master
    password is, and the one held, kept until then, gets its timer as Keep it
    is unticked in that box. The form's worked example opens with its master
    password, in the exe's own build of the lock. One that holds a 0
    character, locked by the test as another program would, is given out as
    none. The text's box counts
    without the blanks at the ends, its OK gray for none and for 129
    characters; Cancel locks nothing; with several lines selected it starts
    empty and the locked text goes in before them, no master password asked
    for again. A line selected with its end, as three clicks select it,
    fills the box in as the line alone, and its end stays; the locked text
    selected so has its copy on the menu. Notes changed while the box was
    open take nothing in. Where the notes can only be read, Lock a text is
    grayed and does nothing, and the copy works.
79. A locked text in a line run from the notes: the question shows `***` and
    nowhere what was locked, and the program the test starts gets it as its
    argument. Typed in the address bar, a line with one that has a blank asks
    only for the master password, the window holding none, and the program
    gets it in quotes; Cancel there runs nothing. Through cmd, one with `&`
    in it runs nothing, and the message shows none of it. Neither does one
    with a quote in it, or five in a line. A no to the line's question, and
    a locked text with a letter missing, also after a whole one in its line,
    ask for no master password.
80. Words (5.14), in a folder of their own. A line with a colon in front
    that is no word (another spelling, capitals, something after the word)
    runs nothing and names the words, typed or from a note, which asks
    nothing; a typed one stays in the address bar, selected. With nothing
    selected, and on This PC, a word says to select files first; `:stop`
    with no run that nothing is running. `:base64` on the bytes 0 to 255
    makes the file Python's `base64.encodebytes` gives, with the file's date
    and no download mark, the file as it was and still selected, without a
    beep. `:unbase64` leaves a `.b64` file whose own name is taken; from one
    ending in `.B64`, with CR LF lines after a byte order mark, it gives the
    bytes back. Several files go in the list's order: a folder, a taken name
    and one whose unfinished file was left are skipped and counted, the
    first one's reason said; an empty file makes an empty one; 100,000 bytes
    come out in lines of 76 and come back whole. What is no `.b64` file by
    its name, a text with a wrong character after 2000 good lines (its line
    said) and one cut short make no file. From a note the word asks, a no
    makes nothing, a yes runs it with blanks at its ends, and the download
    mark goes to the new file, which still has the file's date; with Don't
    ask again it runs unasked. 16 files ask, typed too; with a yes, and the
    window busy until all are made, the run has left its end in the queue
    and of how far it is no more than one message for each 50 ms it took.
    During a run on a file of 4 GB no writer gets the file and the status
    bar says how far it is; another word is turned down, and what that said
    is still there 300 ms later; with its 3 seconds over (the test ends them)
    the run says again how far it is, and `:stop` ends it with no unfinished
    file left. With two files it says which of them it is at, and `:stop` on
    a notes line stops it unasked. A name taken while its file of 64 MB was
    being made is left as it is. A close during a run leaves the window open
    and says so; the next one, which the notes hold (made unsavable by the
    test), stops no run: 300 ms later it is still at work. A file another
    program writes to, one that can't be read to its end, and one whose
    download mark can't be read or is held are skipped in Windows' words and
    leave no file. A name ending in a period, and a `.b64` file whose new
    file would get one, are turned down.
81. The words that lock (5.14), in the same folder, their boxes filled in by
    the test. `:lock` with no master password held asks for one as Lock a text
    does, says what is wrong with one too short and one typed two ways, and
    holds it: the 65 bytes of `name.klock` begin with the mark and have the
    file's date, and the file is as it was, still selected. `:check` on it
    asks nothing and makes nothing; `:unlock` leaves it while its own name is
    taken. Several files are locked with nothing asked, a folder and a taken
    name skipped: an empty file's 54 bytes, and 38 and 16 for each piece more
    than the file's for 100,000 bytes, 65,536 and 200,000; the same bytes
    locked twice have other start values. Copies of them under other names,
    one ending in `.KLOCK`, are unlocked to the same bytes with the locked
    file's date, and so are the form's worked example and its empty file,
    which another program made. `:lockwith` asks in a box of another title,
    without the check box, refuses 13 characters and two spellings, and leaves
    the master password held as it was, and not kept longer for the hidden
    check box being ticked; the file's download mark goes to the locked file.
    Cancel there locks nothing, and the word stays in the address bar,
    selected. Of two files, one locked with each password, `:unlock` opens one
    with the master password held and asks once for the other: a wrong
    password leaves it and counts it, Cancel says it alone; with a name being
    typed in the list, or the window disabled as a box of its own leaves it,
    no box comes, the file is counted and the name typed is still in its box;
    nor does it come while the window holds the mouse, as one of its thread's
    windows does for a menu and for a drag out of the list, nor after a
    `:stop` typed when the run's end was already on its way; then its own
    password opens it, with the mark and the date, and is not held afterwards.
    With no master password held `:check` asks at once, once, and holds
    nothing; nor does `:lockwith` then. Cancel at the first box of `:lock`,
    `:unlock` and `:check` says so and does nothing, the last word left in the
    address bar. Of a file of three pieces and a part: a bit changed in the
    third piece, two pieces the other way round, a byte added, the last byte
    gone and half a head are told as changed or cut short, and so is a file
    another program made whose piece opens and whose own number is that of
    other bytes; a text, and a locked file whose name lacks the ending, as no
    locked file, another form's number as a newer Kokodir's, and a cut after
    the first piece as not opened by the password; `:unlock` makes no file of
    any, nor leaves a part of one. The run of a file whose one piece does not
    open comes back from the worker with neither half of its key in it: the
    key, and the sum of the file's number, which begins as the key's second
    half, are wiped when the file is through; nor has the run of one a typed
    password did not open any of that password, the worker's copy of it being
    wiped at the end of its go. A file that another program mapped a view of
    to write through is not locked, in Windows' words. During `:lock` on 4 GB
    the status bar says how far it is, another word that it is still locking,
    and `:stop` ends it with no unfinished file; on 256 MB that file comes
    when the worker has said between 25% and 75%, the first reading being the
    half; and `:stop` ends `:unlock` of 64 MB so. From a notes line
    the word asks as their lines do, and an unfinished locked file left there
    is not written over. A name ending in a period, and a `.klock` file whose
    new file would get one, are turned down. Windows signing out during a run
    finds no unfinished file left. In a folder that takes no new file `:base64`
    and `:lock` say so in Windows' words and leave nothing, and so does a file
    deleted before its turn. A folder that loads
    while `:lockwith` asks is the one in the address bar afterwards, and the
    file is locked in the folder the word was typed in.
82. Last, a window thread stuck for 7 s leaves a line in the crash log naming
    where it is, with a frame in the exe; on an ARM64 PC, with Windows' own code
    only.

### 7.3 Command-line checks
Run on a copy of the exe in a temp folder. A copy that doesn't close when asked
is ended and fails, as does one that exits with a code other than 0 or logs a
crash or hang (in the checks' own temp folder, never the user's crash log):
- `--tab=C:\Users\Public -t="c:\users\public"` opens one window, "Public", with
  one tab. Started without focus (`SW_SHOWNOACTIVATE`, as the checks start
  every window), it doesn't take any. After closing, `kokodir.ini` holds no
  tabs or paths, and `Bookmarks` exists next to the exe.
- No arguments: the home folder. A file opens its folder: `"%WINDIR%\win.ini"`
  gives "Windows".
- Output to a pipe: `--help` writes the help (version first, no line over 72
  columns), exit code 0; `-x` writes the error then the help, exit code 1. With
  no terminal (as from a shortcut), `-x` shows both in a box titled with the
  version, exit code 1. F1 (a key posted to the list) shows the keys help,
  pointing to `kokodir --help`. Printing in a terminal is checked by hand.
- The window shows within 2 s of starting, twice 4.7's 1 s (not on the copy's
  first start, which a virus scanner reads first).
- A damaged `kokodir.ini` (a position far off any screen, a column width below
  zero or of zero) gives the defaults for those; a width far wider than any
  screen, at a position only that width reaches a screen from, still opens on a
  monitor.
- Started with a position and size (as Open in new window starts one), it
  opens there, not at the saved place. Started without focus over
  `Maximized=1`, it keeps that when it closes.
- Closed with the tree shown, it saves `TreeShown=1`; with `TreeShown=0` it
  starts without the tree and saves that again. Closed with the notes under
  the tree, it saves `NotesBottom=0`. With three notes and
  `NotesPage=2` it starts on the second note and keeps `NotesPage=2`. It saves
  `AskNotes=1` at first and keeps `AskNotes=0`, and writes neither over one
  written while it was open. It saves `LockKeep=0` at first. With `IconView=1`
  the list starts with icons, and keeps `IconView=1` and the column widths it
  was given.
- Every setting comes back: in four states (details or icons, the tree and the
  notes shown or hidden, the notes under the tree or at the bottom, also with
  the tree hidden, `Maximized=1`, the second of two notes, hidden files
  shown, a Home chosen in a UTF-16 file, `LockKeep` 0 and 1, each sort
  column, the notes' lines wrapped or not) the window starts as the file says
  (position, tree, notes and how wide, view, rows, sort arrow, column widths,
  wrapped lines)
  and saves every value again on close, give or take a pixel of rounding, and
  Word wrap as its menu item switched it meanwhile.
- With no `kokodir.ini` or an empty one, and no notes file or an empty one, it
  starts with the defaults: details, the tree, the notes empty and writable,
  with their strip. An empty folder shows "0 items", `"This PC"` shows This PC.
  With Home on a server that never answers, it shows at once and answers, with
  no count yet, then shows the user folder instead and says why.
- Two windows open at once both have the notes to write (5.12). Brought to the
  front (by the message a window then gets: nothing takes the focus) before
  the first saved a change, the second shows it once saved and doesn't become
  the active window because of it. A change made in the second is saved too,
  and the first shows it once it comes to the front. Notes saved as UTF-16 are
  only shown, and the file is unchanged after an edit by message and the close.
  A change made just before closing is saved at once as it closes. Notes whose
  lines start with an emoji are shown as their file has them, to be changed, in
  each of eight windows.
- A command typed just before the window closes (posted once the list shows
  the folder) is still looked up: along a PATH whose first folder is on a
  server that never answers (one of `192.0.2.100` to `.254`, chosen at random,
  none that the self-test uses), the window goes at once and the process stays
  until the lookup is done, then exits with 0 (4.9).
- A close during a word's run (5.14), on a file of 4 GB: the window stays
  and, half a second later, still says why ("Still encoding big.bin: closing
  again stops it"); at the next close the window goes, the process ends by
  itself, and neither an unfinished file nor a `.b64` is left.
- From a folder it can't write to (like Program Files), it runs, closes with no
  error box and exit code 0, and writes nothing there.

Menus and questions, on a desktop of their own (`tests\menu-checks.ps1`): a copy
of the exe runs on a Windows desktop nobody sees, so its real menus come up and
nothing shows on the screen. Each choice is made as with the keyboard, and
judged by what it leaves:
- The empty space's menu has Kokodir's lines, then Windows' (5.8), and Open in
  new window opens the folder in a second window. A tree folder's menu is
  Windows' (5.5). The "…" menu hides the folder tree and shows it again (5.1).
- A file's menu: Rename opens the box in the list, Properties shows Windows'
  window, and a picked file is copied by Copy picked items here in another
  folder; the status bar's picked items, clicked, give their menu, with Move
  here and Copy here grayed out on This PC (5.13).
- Home's menu makes the folder shown Home, in `kokodir.ini` at once; one whose
  name ends in a blank or a period is opened by the next start (5.1).
- The notes' question (5.12): a held Enter doesn't answer it, Cancel runs
  nothing, Run runs the line, and Don't ask again is kept at once.
- The notes' menu by key (5.12): the menu key, T and 1 sort a table by the
  column of a cell selected, when Cut could take the T, and the 1 held on types
  nothing; where there is no table they type no 1 over what is selected; with
  the caret out of view they sort the table it is in. T and 8 after a click
  with the right button take the column clicked out, an empty one, too.
- What another window saves in the notes while their menu is up is read once
  the menu has closed: its lines go by the line that was clicked (5.12).
- Closing with four tabs asks: Cancel stays, Yes saves all four and closes (5.7).

No command that opens a console, or a file no program is set up for, is run
there: Windows shows those windows on the screen all the same.

### 7.4 Watching for popups
While the self-test runs, a script lists every new visible window from any
program, not just Kokodir, so a Windows error window caused by the app gets
noticed. Only the test's own main window (and Windows' copy progress from the
test's process) is expected. The script only reports: it never closes or
touches another program's window, because other programs keep running and
showing windows during the test. A dialog of the test's own is named when it
appears, and a run still going after 30 minutes (a step waiting on such a box
never ends) is ended and fails, so the report still comes.

### 7.5 Deeper checks
On every push, GitHub builds Kokodir and runs 7.1 to 7.4 on its newest Windows,
on Windows Server 2022 (Windows 10's line) and on Windows 11 on ARM (the x64
exe), with the GCC that builds the releases and with MSYS2's current GCC
(`docs/BUILDING.md`, section 6).

By hand, after a big change and before a release (`docs/BUILDING.md`, section
3):
- Coverage: a gcov build runs the unit tests, the command-line checks and the
  self-test; lines that never ran are read for a rule a test could check.
  2026-12-27: 94% of the shipped code ran; the rest was menus, dialogs, the
  mouse, other programs' windows (7.2 may not show them), the crash handlers and
  COM methods Windows requires.
- AddressSanitizer and UBSan: the unit tests, the command-line checks and the
  self-test built by clang with them. 2026-12-27: nothing found. Checks that
  fail there by design are listed in BUILDING.md, section 3.
- Warnings: 24 more of GCC's warnings and its static analyzer (-fanalyzer),
  2026-12-11: no bug; the 18 that gave no warning are on (CMakeLists.txt), and
  the analyzer's 14 findings were all library code it misreads.
- Repeated runs: every check 20 times in a row, the last five with half the
  cores kept busy. 2026-12-20: all 20 passed.
- Leak run: the self-test with `KOKODIR_SOAK_MINUTES=60` adds an hour of
  scenario 68's rounds (with the filter typed and cleared, every tenth round
  through System32), logging what the process holds each minute. From the fifth
  minute on, handles may grow by at most 50, GDI and USER objects by 20,
  private memory by 256 bytes for each move of those rounds. Windows itself
  keeps about 150 of them: its icon handler for `.msc` files leaves a heap of
  some 9 KB behind on every new thread that asks it for an icon, as each read
  of System32 does, one move in 60. A program that only starts such threads
  grows the same (Windows 11, build 26300).
  2026-12-20: handles and objects level; private memory 19 to 37 MB in 126,862
  moves, 8.7 KB for each read of System32. In a run that counted every new and
  delete, Kokodir's own heap stayed level and the process gained one heap for
  each of those reads. 2026-12-03: 14 to 21 MB in some 55,000 moves, Kokodir's
  heap level. 2026-12-27, half an hour: handles and objects level; 21 to 29 MB
  in 59,200 moves, 8.5 KB for each read of System32.
- The lock's library: at each new version of Monocypher, its release file
  against the SHA-512 it publishes and against GitHub's tag, and its own tests
  (`tests/test.c`) built with this compiler, Kokodir's runtime checks and the
  switch it is built with here (`BLAKE2_NO_UNROLLING`, Monocypher's own for
  smaller code). 2026-12-21, 4.0.3: both equal (the tag's file but for its
  version line), all tests pass. The lock is 11.5 KB of the exe: built as one
  piece with Monocypher, so that the compiler leaves out what the lock does
  not use (41 KB otherwise: the linker keeps every function its unwind data
  names), and with that switch (4 KB less; a key takes as long either way).
  With its boxes and menu items the exe went from 453,120 to 474,624 bytes,
  to 477,696 with locked texts in the lines that run, and to 478,720 with
  both master password boxes saying where a blank is.
  And the form's worked example made again without Monocypher
  (`tests\lock-example.py`: Argon2id, ChaCha20 and Poly1305 by OpenSSL,
  BLAKE2b by Python). 2026-12-23, OpenSSL 4.1.0 and Python 3.12: the same
  letters.
- The words' base64 (5.14) against other programs: files of 0, 1, 57, 58,
  65,493, 65,494, 100,001 and 3,000,000 bytes turned into `.b64` by
  kokodir.exe, started without the focus and given the word through its
  address bar. Each is read back to the same SHA-256 by `certutil -decode`,
  GNU `base64 -d` and Python, and is byte for byte what GNU `base64` writes
  for that file. The other way, `:unbase64` gives the bytes back from GNU
  base64's one line without a line end and from lines ended by CR LF, and
  refuses what `certutil -encode` writes, whose first and last lines are no
  base64. 2026-12-25, Windows 11 build 26300, GNU base64 9.0, Python 3.12:
  all the same, but that certutil reads no empty file. With these words the
  exe went from 479,232 to 488,960 bytes.
- The words' lock (5.14) against another program: `tests\klock-example.py`
  makes and opens a `.klock` file with none of Kokodir's code and without
  Monocypher (Argon2id, ChaCha20 and Poly1305 by OpenSSL, BLAKE2b by
  Python); run with no file it makes the form's worked example, an empty
  file's, and files of one whole piece, a piece and a byte, two whole pieces,
  and three and a part, and prints EQUAL when all are the bytes the unit
  tests hold `lock.c` to. Files of 0, 1, 11, 65,535,
  65,536, 65,537, 100,001, 131,072, 200,000 and 3,000,000 bytes are locked
  by kokodir.exe, with `:lockwith` and one with `:lock`, on a desktop of its
  own, where its password box is seen by nobody and filled in by the check;
  the script opens each to the same SHA-256, each has the length the form
  gives it, and `:unlock` gives the same bytes back. The script refuses a
  wrong password. 2026-12-25, OpenSSL 4.1.0 and Python 3.12: all the same.
  At each new Monocypher the script's example is made again, as the locked
  text's is. With these four words the exe went from 488,960 to 495,104
  bytes.
- The same script as the way into a locked file without Kokodir. It opens
  one piece by piece, so a big file takes little memory, and of a damaged
  file it gives nothing, as Kokodir gives nothing. With `rescue` after the
  new file's name it writes what the other pieces hold, with 0 bytes in
  place of each piece that does not open, and says which those are; where
  no piece opens it writes nothing. Run with no file it holds itself to
  this, on a file of four pieces: a changed piece, a changed first piece, a
  cut, another password, a number of its own that is not the bytes', an
  empty piece after a whole one. Seven rules of its reading, each taken out
  of a copy of the script, made that copy print DIFFERENT or stop. Tried
  2026-12-26: a file of 64 MB made by `lock.c` opened in 68 seconds with
  16 MB of memory; with one bit of it changed, all came back but that
  piece's 65,536 bytes, and so with a bit changed in two pieces of the
  3,000,000-byte file kokodir.exe had locked; the ten files above opened to
  the same SHA-256.
- The words and the notes when the disk or a server gives out, in a copy whose
  calls to Windows were made to fail. For `:base64`, `:unbase64`, `:lock`,
  `:unlock` and `:check`: a full disk at the first write, a later one, once,
  and when the file is put on the disk; a write that gives no reason; a share
  gone while reading, writing and at the end; the rename, the date and a seek
  refused. Each time a word met one, the status bar gave Windows' reason, the
  file read was as before and no part of a new one was left; after a write
  shorter than asked, the rest was written. Longer notes on a full disk left
  the old ones whole, and were saved once there was room; without asking for
  the room first, the file was damaged. Random input, with what must hold of
  the answers: 14.6 million texts into the readers of `lock.c` and 284,000
  typed lines, names and notes into `folder.cpp`, under clang's memory checks.
  No fault was found; a path no folder can have, such as one with three
  backslashes in front, can come out otherwise when put in order twice.
  2026-12-26, the exe 496,640 bytes.
- Release: the zip is the one the release workflow builds on GitHub from the
  version's tag (`scripts\release.ps1`) and attests; its SHA-256 goes in the
  release notes and a file next to it; Defender finds nothing in it.
- Breaking things on purpose: each rule of section 4, and what keeps data safe
  in 5.8, 5.12 and 5.13, broken in a copy by one small change (a worker's job
  moved to the window thread, a check or wait left out, a limit raised), with
  every check run on each. 2026-12-04: 99 of 120 caught; 18 of the rest then got
  checks of their own, each seen failing. Left: a speed step allows twice its
  target (a read slowed from 0.1 to 1.6 s passes); the tree's inserts done all
  at once (90 ms here, with no antivirus hooking them); picked items' Move or
  Copy on the window thread (its check would need Windows' box). Breaks that
  would open a menu or box on the desktop are in 7.6.
  2026-12-25, the words of 5.14: 17 rules of the letters by the unit tests,
  43 of the files by scenarios 46 and 80, and 3 of the close by the
  command-line checks, each caught. Not at first: a letter after the
  filled-up four (its line could never run, and went) and a typed word left
  selected in the address bar (now checked as in 5.3). Found by reading, and
  then given checks that failed: how often a run says how far it is, that
  this wiped what a held close had just said, that a close the notes held
  stopped the run, and a CR without its LF. One has no check, as no Windows
  disk lets a file grow while it is read: a short piece is the last one read.
  2026-12-25, the words that lock: 21 rules of the locked file by the unit
  tests and 56 of the app by scenario 81, each caught. Not at first: a locked
  file whose name lacks the ending (now checked). Found by a second reading of
  the code, and then given checks that failed: the box for the files left came
  over a name being typed in the list, and over another box; Cancel at a
  word's first box took the typed word from the address bar; a word's hidden
  check box could change whether the master password is kept; and a file whose
  pieces open, with a number of its own that is not its bytes', was opened.
  One more it found was put right before it had a check: the sum of a file's
  number, which begins as half the key, was not wiped where a file ended
  early. Its check came after: the run is looked through for the key as the
  worker hands it back, and fails with either wipe out, or with the sum wiped
  only where a file ended well. A third reading, by another reader, found that
  the wipe of the worker's copy of the password had no check: it has one now,
  of the same kind. It also found, and these got checks that failed before
  they were put right: the box for the files left came after a `:stop` that
  found the last file through; and, by reading alone, would have come over a
  menu or a drag out of the list, whose loops go on handing out the window's
  messages. The check holds the mouse as those do; a real menu and a real drag
  are for 7.6. Three have no check. What the worker does with a file that
  reads differently the second time: nothing on a Windows disk changes a file
  that is open shared for reading only (with a view mapped to write through,
  or a write in a transaction not yet committed, the open itself is refused),
  so a copy was built to read another first byte the second time, and every
  file but an empty one ended as "changed while it was read", with no locked
  file and no unfinished one left. That a wrong password makes not even the
  unfinished file for a moment: the folder looks the same afterwards. And that
  a locked piece which opens again to other bytes than went in is not kept: no
  test can make one.
- Daily use and hostile cases (7.2, 70 to 76): each step seen failing when what
  it guards is broken (2026-12-05: 25 of 26 by their own step). Real writes come
  as a few notices a second, so the simulated burst (10) is what catches a read
  at every notice.
- What is left to Windows, tried once by hand (2026-12-25, Windows 11, build
  26300), after a reading of all the code for security holes that found none.
  A name handed to Windows as a document's (5.3) that has an ending no program
  has, with no file of that name in the folder: beside an `x.12.exe`, an
  `x.12.com`, an `x.12.lnk` to a program or an `x.txt.exe`, Windows started
  nothing (file not found), also with arguments. A name with no ending started
  the `x.exe` beside it, which is why Kokodir hands none over. Scenario 67 has
  the first as a step, seen failing in a copy made to add `.exe` as Windows
  would. And the name of a module for the crash log (GetMappedFileName, 4.10):
  one of 259 letters ends inside the 260 it is given; for a longer one Windows
  writes nothing and says so, and that frame has an offset but no name.

### 7.6 By hand, before a release
What no test can do, because it needs the screen, the keyboard and people.
Write down what goes wrong, with the step:
1. People: three Explorer users, one at a time, without help, each doing five
   tasks in a demo folder: open a folder by typing its path; find a file among
   hundreds by typing part of its name; copy two files into another tab's
   folder; bookmark a folder and open it from the tree; save the tabs, close,
   start and open them again. A task two of the three get wrong is a finding.
2. Narrator (Ctrl+Win+Enter): Tab and Shift+Tab go through the address bar,
   the filter box, the tree, the notes and the list, each saying what it is;
   the buttons and the filter box are read with their keys ("Back
   (Alt+Left)"); in the list, the focused item's name.
3. High contrast (Left Alt+Left Shift+Print Screen), turned on while Kokodir
   runs: its colours replace the gray at once, and the selected row, the focus,
   the toolbar icons, the tab bars and their current tabs, and the lines all
   show. On Windows 11 the tabs leave the title bar, and come back when it's
   turned off.
4. 200% scaling set while it runs, then 100%: fonts, icons, rows and columns
   follow, nothing cut off or blurred.
5. Two monitors at 100% and 150%: dragged across and back, the window redraws
   sharp at each scale. Closed on the second and started again, it opens there;
   with that monitor gone, on one that is there.
6. Picked items (5.13): two files picked in two folders show "2 items picked";
   a click on it gives Move here, Copy here and Clear picked items, and Move here
   puts both into the folder shown and the part goes away. The folder's
   empty-space menu has Move, Copy and Clear picked items only while some are
   picked.
7. Focus coming back: with the focus in the filter box, click another window,
   then Kokodir's; the focus is in the filter box again (4.6).
8. 10,000 files: with all selected, the right-click menu, a drag and Delete
   each come within a few seconds (4.7). Shift+Delete on a few asks with
   Windows' box first (4.8).
9. Undo: a file renamed, copied and deleted in Kokodir; Ctrl+Z in Explorer
   undoes each, the last first (5.8).
10. A file dragged onto the notes with the right button leaves its path and
    opens no menu (5.12).
11. A file another program holds (a document open in Word): Delete and a new
    name bring Windows' "File In Use"; Cancel leaves it, and Kokodir answers the
    whole time (4.1, 4.8).
12. A file no program is set up for (`README`), with a `README.bat` beside it:
    Enter brings Windows' "How do you want to open this?" for `README` and does
    not run the other; Kokodir answers while it's up (4.1).
13. A deleted junction (`mklink /J`) goes to the Recycle Bin alone: its target
    keeps all its files (4.8).
14. The selection box (5.4): pressed below the last row, or on a row's date,
    type or size, and dragged, Windows' box picks what it touches, starting
    where pressed; Ctrl adds. Pressed in the space in front of a row and
    dragged, the box comes from the list's left edge and picks rows as soon as
    it touches them, also when dragged straight down inside that space, from
    its first pixel at the list's edge or its last beside the icon, and with
    the list scrolled sideways a little. A click on a date, type or size or in
    that space picks that row, Ctrl and Shift working as on a name; a
    double-click there opens it, and a right-click gives its menu at the
    pointer, also with a hand that is not quite still. A drag from a name or an
    icon drags the file.
15. Home (5.1): its menu has "Make this folder Home", grayed out on This PC,
    and "Reset Home to user folder", grayed out until another is chosen. A
    folder with a Chinese name made Home opens at the next start, and
    `kokodir.ini`, now UTF-16, keeps its other values; with that folder renamed,
    the next start opens the user folder and says why.
16. The notes' menu (5.12): Run this line, grayed out only on an empty note,
    does what Ctrl+Enter does. All that Lines has is grayed out there too, and
    in notes that can only be read; on a few lines picked with the mouse, Sort
    A to Z and Sort Z to A sort them and Ctrl+Z undoes it. Delete duplicate
    lines on a list with a line twice leaves one. Uppercase and Lowercase are
    grayed out with nothing selected; on a word picked with the mouse each
    changes it. Under Table, in a table copied from Excel, Sort by this column,
    A to Z, sorts it by the price clicked, its header on top; so do the menu
    key, T and 1 with the caret there, also while a Chinese input method is on.
    Copy this column, pasted in Excel, fills one column, the rows in step. Move
    this column to the end puts the column clicked last. Delete this column
    takes it out, an empty cell double-clicked as well, and what is left,
    copied, goes into Excel's cells again. Commas to tabs on a few lines of a
    CSV file, copied and pasted in Excel, fills its
    columns. Word wrap has its check mark; clicked, long lines run on, and the
    scroll bar at the bottom, Shift and the wheel, and two fingers sideways on
    a touchpad move them, and the next start keeps it so. Change note title
    opens the box over the tab, and typing a title there and pressing Enter
    shows it on the tab.
    Commands and codes opens its box, which the command-line checks open too.
17. The tabs in the title bar (Windows 11, 5.1): a drag on the row's empty part
    moves the window, a double-click maximizes and restores it, a right-click
    gives the window menu, the top edge and corners resize it. The caption
    buttons light up, maximize shows the snap layouts, and each one works.
    Maximized, the tabs are whole at the top of the screen and a hidden taskbar
    still comes up. On a monitor with other scaling the row is as tall as its
    caption buttons.
18. The "…" button opens its menu under it, and each line does what its key
    does. A click on the current tab's × closes the tab.
19. The notes at the bottom (5.12): with a long line in a note, Ctrl+Shift+M
    puts them across the window and the line reads in one piece; again, they
    are back under the tree. Nothing flickers or is left half drawn as they
    move. At the bottom the mouse shows the up-down arrow over the line above
    them along its whole length, and a drag from under the list sets their
    height.
20. Locked texts (5.12): Lock a text… on a password selected with a
    double-click opens the box with it filled in, without the blank after it,
    and its length. OK asks for the master password twice, shown as dots, with
    Windows' Caps Lock warning, and a Chinese input method is off there. The
    note then shows `%{lock:…}`, and Notepad shows the same in the file. Copy
    this locked text pastes the password into Notepad, and Win+V does not list
    it. A line with the locked text runs with the password in its place, the
    question showing `***`. Ten minutes later the master password is asked for
    again. On a second PC with the same notes file the same master password
    opens it.
21. Words (5.14): with a photo selected, `:base64` typed in the address bar
    makes `photo.jpg.b64` beside it, and `:unbase64` on that file, moved to
    another folder, gives a photo that opens. On a file of a few GB the status
    bar counts up, the window answers the whole time, and `:stop` leaves no
    `.part`. A program downloaded with a browser, turned into letters and
    back, still brings Windows' warning when it is started. On a USB stick
    formatted FAT32 or exFAT, where no file has a download mark, and on a
    share, both words work.
22. Words that lock (5.14): `:lockwith` on a photo asks twice for a password
    of 14 characters or more, shown as dots, in a box with no check box, and
    makes `photo.jpg.klock`; `:unlock` on that file in another folder asks
    once and gives a photo that opens, and a wrong password says that it
    does not open it and makes nothing. `:lock` asks for the master password
    only while the window holds none; a file locked so opens on a second PC
    with the same master password, and `:check` there says it is whole.
    `tests\klock-example.py` opens one of the files. On a file of a few GB
    the status bar counts up through both readings and `:stop` leaves no
    `.part`. A locked copy of a downloaded program, unlocked, still brings
    Windows' warning. With the master password held, `:unlock` on a big file
    of its own and a small one of another password: a menu left open, or a
    file held in a drag, when the run ends brings no password box, and the
    small file is counted as not opened. Security software on the PC lets a
    run through, or stops Kokodir with nothing lost.

## 8. Build order

Build and test in this order, each step passing its tests before the next:

1. Skeleton: the exe with its manifest, an empty main window, layout, DPI
   handling, loading and saving settings, command line and help. Unit tests for
   paths and the command line.
2. Reading folders and the list: background loading where the newest request
   wins, columns, icons, sorting, filtering, status bar. Unit tests for sorting
   and filtering.
3. Navigation: address bar, Back/Forward/Up, history, the "not available"
   state, keys, and the in-process self-test.
4. Shell: context menus, clipboard, paste, delete, rename, new folder,
   Properties, drag and drop, opening files and shortcuts.
5. Live updates: change notifications, drive changes, combined refreshes.
6. The tree, then tabs (with drops onto tabs and middle-click), then
   Bookmarks.
7. Speed: the 10,000-file scenarios; fix anything over target.
8. Finish: all self-test scenarios, the command-line checks, the popup watch,
   and a README (build steps, command line, keys, Bookmarks, which files it
   writes).

Done means every unit test and self-test step passes, the command-line checks
pass, the exe checks pass (one file under 1 MB, importing no DLL that a file
next to it could replace), no unexpected window appears during the self-test,
and the code is small and readable.
