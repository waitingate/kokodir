# Running your own tools from Qoqdir

Qoqdir can run a command on the files you select. You write the command once,
with a few placeholders in it, and run it whenever you need it. It's handy for
the things you do again and again: packing files into an archive, converting
videos, shrinking pictures.

## A first example

1. Download `7zr.exe` from [7-zip.org](https://www.7-zip.org/download.html)
   and put it in a folder called `qoqdir-tools` next to `qoqdir.exe`.
2. Write this line in the notes:

       7zr a %e.7z %N

3. Select a few files in the list, click on that line in the notes and press
   Ctrl+Enter.

Qoqdir shows you the command it's about to run and asks first. Say yes, and
the files you selected go into one archive named after the first of them:
`a-1.txt`, `a-2.txt` and `a-3.txt` become `a-1.7z`.

You can also type a command straight into the address bar and press Enter.
It runs in the folder you're looking at.

## The placeholders

`%e` and `%N` in that line are placeholders. Before the command runs, Qoqdir
puts in the names of the files you selected:

| Write | You get | Runs |
|---|---|---|
| `%n` | the file's name | once for each selected file |
| `%f` | the file's full path | once for each selected file |
| `%b` | the name without its extension (`photo` for `photo.jpg`) | once for each selected file |
| `%N` | all the names | once |
| `%F` | all the full paths | once |
| `%e` | the first file's name, without its extension | once |
| `%d` | the folder you're in, as a full path | once |
| `%p` | the folder's name (`photos`) | once |
| `%%` | a plain `%` sign | |

So `ffmpeg -i %n %b.mp4` converts every selected video, one after the other,
while `7zr a %e.7z %N` makes a single archive. Folders you select count too.
Write `%N` and `%F` with spaces around them.

If you've used Linux file managers like Thunar or Nemo, these are the same
placeholders.

## Adding the date

Put the date between `%{` and `}`, the way the Linux `date` command writes it:

    7zr a backup_%{%Y-%m-%d}.7z %N       makes  backup_2026-12-15.7z
    7zr a backup_%{%Y%m%d-%H%M}.7z %N    makes  backup_20261215-1307.7z

| Inside `%{ }` | You get |
|---|---|
| `%Y` | year, 2026 |
| `%y` | short year, 26 |
| `%m` | month, 01 to 12 |
| `%d` | day, 01 to 31 |
| `%H` | hour, 00 to 23 |
| `%M` | minute |
| `%S` | second |
| `%F` | the whole date, 2026-12-15 |

You can put `-`, `_` or `.` between them. Other characters, like `/` or `:`,
aren't allowed there, because a file name can't have them. And remember: `%d`
on its own, outside the braces, is the folder, not the day.

## Where to put your tools

Make a folder called `qoqdir-tools` next to `qoqdir.exe` and put your programs
in it. When a command names a program, Qoqdir looks there first, then in the
usual places Windows looks. Since the folder travels with Qoqdir, your notes
keep working when you run Qoqdir from a USB stick, a network share or another
PC.

Programs you've installed (ffmpeg, Python, VS Code) work as well, as long as
Windows can find them by name.

Qoqdir never runs a program from the folder you're looking at, so a file
someone left in your Downloads folder can't pretend to be one of your tools.
A shell like `cmd` would: it looks in the folder you're in first. So a line
with placeholders that goes through cmd, or through a launcher like `sudo` or
`wt`, doesn't run while a program named like one of its words sits in that
folder (a `certutil.bat` or `certutil.exe` for `cmd /k certutil ...`), and
the status bar says which. Write `.\certutil` if you do mean that one. cmd
only looks on the PATH and in the folder you're in, not in `qoqdir-tools`.

## Examples to copy

### 7-Zip

`7zr.exe` is the small 7-Zip and only knows `.7z`. For `.zip` files, use
`7za.exe` from the 7-Zip "Extra" download, or 7-Zip itself if it's installed.

| Line | What it does |
|---|---|
| `7zr a %e.7z %N` | all selected files into one archive, named after the first |
| `7zr a %p.7z %N` | all selected files into one archive named after the folder |
| `7zr a %d.7z %N` | the same, but the archive goes next to the folder (not on a drive's top folder, where it would be called `.7z`) |
| `7zr a backup_%{%Y-%m-%d}.7z %N` | a dated archive |
| `7zr a %b.7z %n` | every selected file into an archive of its own |
| `7zr x %n -o%b` | unpack every selected archive into a folder of the same name |
| `7zr t %n` | check that the selected archives are all right |
| `7za a %e.zip %N` | a zip file instead |

If the archive is already there, 7-Zip adds the files to it.

### Zip files with Windows' own tar

Windows 10 and 11 come with `tar`, so this works without installing anything.
(If Git's own tools come before Windows' on your PATH, `tar` is Git's, which
can't make zip files; 7-Zip can.)

| Line | What it does |
|---|---|
| `tar -a -cf %e.zip %N` | a zip of the selected files, named after the first |
| `tar -xf %n` | unpack the selected `.zip`, `.tar` or `.tar.gz` files here |

Careful: tar replaces a zip that's already there. A date in the name avoids
that.

### Videos with ffmpeg

| Line | What it does |
|---|---|
| `ffmpeg -i %n %b.mp4` | every selected video as MP4 |
| `ffmpeg -i %n -vn -q:a 2 %b.mp3` | just the sound, as MP3 |
| `ffmpeg -i %n -vf scale=-2:720 %b_720p.mp4` | every video at 720p |

Give the new file a different name from the one it comes from (like
`%b_720p.mp4`): ffmpeg can't write over the file it's reading.

### Pictures with ImageMagick

| Line | What it does |
|---|---|
| `magick %n -resize 50%% %b_half.jpg` | every picture at half size |
| `magick %n %b.webp` | every picture as WebP |
| `magick %N %e.pdf` | all selected pictures in one PDF |

`50%%` is how you write `50%`, since a single `%` starts a placeholder.

### Copying and checking

| Line | What it does |
|---|---|
| `robocopy %d D:\backup\%p /E` | copy the folder you're in, with everything in it, to `D:\backup` |
| `attrib +r %f` | make each selected file read-only (attrib takes one file at a time) |
| `cmd /k certutil -hashfile %n SHA256` | show each file's SHA-256 checksum |

robocopy reports "1" when it copied files, so the status bar will say
"robocopy.exe ended with code 1". That's fine: anything up to 7 means it
worked.

### Editors and scripts

| Line | What it does |
|---|---|
| `notepad %n` | open the selected files in Notepad |
| `code %F` | open them all in VS Code |
| `python %n` | run the selected Python scripts |
| `python C:\scripts\tidy.py %F` | run a script of your own on the selected files |

## Good to know

You don't need quotes. Qoqdir adds them around names with spaces. Don't put
your own quotes around a placeholder in the middle of a word; quotes around a
whole word are fine.

Some programs work one file at a time. When a line runs once for each file,
programs that open a black console window (7zr, ffmpeg, Python, batch files)
run one after the other, each waiting for the one before to finish. Programs
with a normal window, like Notepad, all open at once.

If something goes wrong, you'll hear about it. The console window closes as
soon as the program is done, so you don't see its messages, but if it ended
with an error the status bar tells you, for example "7zr.exe ended with code 2".
To read everything a program printed, put `cmd /k` in front of it: `cmd /k git
log --oneline -5 -- %n` keeps the window open until you close it.

To stop, press Ctrl+C in the program's window, or close it. The files it
hasn't got to yet are skipped. A `cmd /k` window is the exception: you close it
once you've read it, so the next file goes on. If you close Qoqdir in the
middle, it warns you first; close it once more and the rest is skipped.

Shells are treated with care, because they'd read characters like `&` in a
name as part of a command:

- cmd and batch files only get names made of letters, digits, spaces and
  `\ . _ - :`. VS Code's `code` is a batch file too.
- PowerShell, Windows Terminal (`wt`) and the programs that run something as
  administrator (`sudo`, `gsudo`, `runas`, `psexec`) get the same without
  spaces, as the name would be split there. So `%f` and `%d` only work with
  them in folders whose path has no space. A PowerShell script started with
  `-File` gets names with spaces fine. A name that starts with a digit goes to
  PowerShell as `.\name`, as it would read `0x10` as the number 16.
- bash, WSL and ssh get no `\` or spaces either, so `%f` and `%d` never work
  with them: use `%n` and the other plain names.

The same goes for a shell started from the line: when a line that goes
through a shell or a launcher (cmd, PowerShell, bash, wt, sudo) names another
shell anywhere (`cmd /c powershell ...`, even `cmd /k findstr /i bash ...`),
its names get that shell's limits, and the status bar names the word. A cmd
started that way, or a command in quotes after `cmd /k`, gets no spaces.
A line that would give a shell such a name doesn't run, and the status bar
says why. Windows Terminal starts in a folder of its own, so write
`wt -d . ...` to run something in it in the folder shown; the same goes for
`psexec -w` with the folder and `runas /env`.

A command you type without placeholders, like `cmd` or `python`, simply opens
the program and leaves it to you.

Windows variables such as `%USERPROFILE%` work as usual:
`7zr a %USERPROFILE%\backup\%e.7z %N`.

Typing mistakes stay as they are: a `%` followed by a letter that isn't a
placeholder is left alone, so `%B.7z` would make a file really called `%B.7z`.

Windows only takes a command up to 32,767 characters long, which is a few
hundred full paths. If you select more than that, select their folder instead.

cmd, batch files and WSL don't run in a network folder, because they would
quietly work in a different folder there.

Qoqdir asks before a line that would run more than 15 times, or that would
work on a whole drive or your home folder, even if you've told it not to ask.
