# Running your own tools from Kokodir

Kokodir can run a command on the files you select. You write the command once,
with a few placeholders in it, and run it whenever you need it. That's handy
for the jobs you do again and again, like packing files into an archive,
converting videos or shrinking pictures.

## A first example

1. Download `7zr.exe` from [7-zip.org](https://www.7-zip.org/download.html)
   and put it in a folder called `kokodir-tools` next to `kokodir.exe`. Kokodir
   should be in a folder of its own for that, not directly in Downloads or on
   the Desktop (see [Where to put your tools](#where-to-put-your-tools)).
2. Write this line in the notes:

       7zr a %e.7z %N

3. Select a few files in the list, click on that line in the notes and press
   Ctrl+Enter.

Kokodir shows you the command it's about to run and asks first. Say yes, and
the files you selected go into one archive named after the first of them, so
`a-1.txt`, `a-2.txt` and `a-3.txt` end up in `a-1.7z`.

You can also type a command straight into the address bar and press Enter.
It runs in the folder you're looking at.

## The placeholders

`%e` and `%N` in that line are placeholders. Before the command runs, Kokodir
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
while `7zr a %e.7z %N` makes a single archive. Selected folders count too.
Put spaces around `%N` and `%F`.

If you've used a Linux file manager like Thunar or Nemo, these will look
familiar: they're borrowed from there.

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
aren't allowed, because a file name can't have them. One thing to watch:
`%d` on its own, outside the braces, is the folder, not the day.

## Passwords

Some commands need a password:

    net use S: \\nas\docs Sunflower88 /user:kim

Written like that, anyone who can read your notes file can read the password.
So lock it: select `Sunflower88` in the note, right-click, choose Lock a text,
and type a master password that only you know: 8 characters or more, with no
space at its beginning or end. The note now has a run of letters in its
place, 99 characters for this password (shortened here):

    net use S: \\nas\docs %{lock:AXk9c2...} /user:kim

Run the line as usual. Kokodir asks for the master password and gives the
program the real password. The question before the line runs shows `***`
where the password goes.

| Line | What it does |
|---|---|
| `net use S: \\nas\docs %{lock:...} /user:kim` | connect a network drive as kim |
| `7zr a -p%{lock:...} -mhe=on private.7z %N` | pack the selected files into an archive locked with that password |
| `curl -u kim:%{lock:...} -O https://nas.example/report.pdf` | download a file that needs a login |

To see a locked password again, right-click its letters and choose Copy
this locked text, then paste it where you need it. When a password
changes, lock the new one and delete the old letters. To take a lock off,
copy the password and paste it over the letters. The letters are the locked
password itself: move or copy them whole, and keep capital and small letters
as they are.

Kokodir remembers the master password for 10 minutes after you last used it,
or until you close the window if you tick "Keep it until Kokodir closes". It
is never written to a file. If you forget it, nobody can open what you
locked, so write it down and keep it somewhere safe.

What to know before you rely on it:

- It protects a password from someone who reads your notes file: on a shared
  folder, in a backup, in a copy that was synced somewhere. It doesn't
  protect against someone who can change the files next to `kokodir.exe`, or
  against a program running under your account.
- A longer password makes a longer run of letters, so whoever reads the file
  can tell how long each password is, though not what it is.
- The program gets the password on its command line, as if you had typed it
  there. While it runs, other programs on your PC can see that line, and so
  can monitoring software on a company PC. `net use`, 7zr and curl take a
  password no other way.
- A password that was in the note before you locked it may still be in older
  backups of the notes file.
- Start the program directly where you can (`net use ...`, not `cmd /c net
  use ...`). Through cmd or a batch file, a locked password can only have
  letters, digits, spaces and `\ . _ - :`. PowerShell also takes no spaces,
  and the password has to start with a letter there, because PowerShell would
  hand on `0123` as the number 123.
- A password with a `"` in it can't go into a line, and a line takes at most
  four locked texts.
- An older Kokodir doesn't know locked texts. It won't run such a line; it
  says the text "is not a date".

## Words Kokodir does itself

A few lines start with a colon and need no program at all. Kokodir does them
itself, on the files you select:

| Line | What it does |
|---|---|
| `:lock` | locks each selected file with your master password: `report.pdf` gives `report.pdf.klock` |
| `:lockwith` | the same with another password, which you type for these files only |
| `:unlock` | opens each selected `.klock` file: `report.pdf.klock` gives `report.pdf` |
| `:check` | tells whether each selected `.klock` file is whole and opens, and writes nothing |
| `:base64` | writes each selected file as base64 text next to it: `photo.jpg` gives `photo.jpg.b64` |
| `:unbase64` | turns each selected `.b64` file back: `photo.jpg.b64` gives `photo.jpg` |
| `:stop` | stops the one that's running |

Write the word on a line of its own in the notes and press Ctrl+Enter, or
type it in the address bar and press Enter. The status bar shows how far it
is, and at the end what it did.

A word never changes or deletes the file you gave it, and it never writes
over a file. If `photo.jpg.b64` is already there, that file is skipped and
the status bar says so. While a file is being made it's called
`photo.jpg.b64.part` (or `report.pdf.klock.part`), and it gets its real name
only once it's complete. So a file with the real name is always whole. If
the power goes out and a `.part` is left behind, delete it and run the word
again.

The new file gets the date of the one it came from. A file you downloaded
keeps Windows' download mark both ways, so Windows still warns you before a
downloaded program runs.

A `.b64` file is plain base64 in lines of 76 letters, the way the `base64`
command on Linux writes it. Other tools read it too: `base64 -d` on Linux or
a Mac, `certutil -decode` on Windows. And `:unbase64` reads what `base64`
writes. What `certutil -encode` writes has a line before and after the
base64 that isn't part of it: delete those two lines first.

A word takes nothing after it: `:base64 photo.jpg` isn't one, and Kokodir
says so. Folders are skipped. From the notes Kokodir asks first, as for any
line there (but not for `:stop`), and it always asks before a word works on more than 15 files.

### Locking files

`:lock` uses the master password of your locked texts (see Passwords above).
While Kokodir holds it, nothing is asked. Otherwise you type it twice, and
Kokodir holds it from then on, as after Lock a text.

A file locked with `:lock` is as safe as your master password, and no safer.
For a file that leaves your hands (a mail, a USB stick, a shared folder) use
`:lockwith`. It asks for a password for these files only: 14 characters or
more, typed twice. Kokodir uses it for this run and then forgets it.

`:unlock` first tries the master password, if Kokodir holds it. For the files
it doesn't open, Kokodir asks once for their password and tries that on them.
A file that no password opened is left alone, and the status bar counts it.
A wrong password never makes a file. With a big file that question can come
a while after you ran the word. It doesn't come while you're renaming a file,
another question or a menu is open, or a mouse button is held down in Kokodir,
as when you drag a file out of it: the file is then counted as not opened,
and you run `:unlock` on it again. After `:stop` it doesn't come either.

`:check` reads a `.klock` file the way `:unlock` does and writes nothing.
"Checked report.pdf.klock" means every piece of it opened. Run it on a locked
copy (a backup, a USB stick) before you rely on that copy.

The file you locked stays where it is. If you want it gone, delete it
yourself, after `:check`. A deleted file can often be brought back from the
Recycle Bin, the disk or a backup, so locking a copy doesn't hide a file that
was once there in plain.

What locking doesn't do:

- It doesn't hide a file's name, its size or its date.
- Nobody opens the file without the password, and that includes you. There's
  no way around a forgotten password.
- If a `.klock` file gets damaged, Kokodir opens none of it. Keep a second
  copy of anything that matters, and run `:check` on that copy.
- It can't tell when someone puts an older locked copy in place of a newer
  one.
- Only Kokodir opens a `.klock` file; 7-Zip and others don't. Whoever you
  send one to needs `kokodir.exe` (one small file, nothing to install) and
  the password, which you give them some other way than with the file. For a
  locked file that anyone can open with what they have, 7-Zip is still the
  way (see the examples below).
- Use plain letters, digits and signs in a password that has to work on
  another PC. A letter with an accent can be typed in two ways that look the
  same, and only the one you used opens the file.

The form of a `.klock` file is in `docs/SPEC.md` (5.14), and
`tests/klock-example.py` opens one with Python and OpenSSL, without Kokodir.
Of a damaged file it can still write out the pieces that are whole: its
first lines say how.

## Where to put your tools

Make a folder called `kokodir-tools` next to `kokodir.exe` and put your programs
in it. When a command names a program, Kokodir first looks where Windows
usually looks, then in that folder. The folder travels with Kokodir, so your
notes keep working when you run Kokodir from a USB stick, a network share or
another PC.

Programs you've installed (ffmpeg, Python, VS Code) work as well, as long as
Windows can find them by name. If one of them has the same name as a program
in `kokodir-tools`, the installed one runs, so give yours another name. This
way a file someone slips into `kokodir-tools` can add a program, but it can
never take the place of one you already have, like `cmd` or `git`.

Keep `kokodir.exe` in a folder of its own, because anything that can write next
to it can change what Kokodir runs. That's why Kokodir ignores `kokodir-tools`
while `kokodir.exe` sits directly in Downloads or on the Desktop, where
archives get unpacked. The status bar tells you when a program isn't found
because of that. A folder like `%LOCALAPPDATA%\Programs\Kokodir` is fine, and
so is a USB stick, or a folder of its own inside Downloads (Windows' Extract
All makes one).

Kokodir never runs a program from the folder you're looking at, so a file
someone left in your Downloads folder can't pretend to be one of your tools.
A shell like `cmd` is different: it looks in the folder you're in first. So
when a line with placeholders goes through cmd, or through a launcher like
`sudo` or `gsudo`, it doesn't run while that folder has a program named like
one of the line's words (a `certutil.bat` or `certutil.exe` for
`cmd /k certutil ...`). The status bar says which file it found. If you do
mean that one, write `.\certutil`.

cmd only looks on the PATH and in the folder you're in, not in
`kokodir-tools`. A batch file that a command starts (an npm tool like
`prettier.cmd`, or one of your own) finds the programs it calls the same way,
in the folder you're in first.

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

### Dates in file names

| Line | What it does |
|---|---|
| `cmd /c ren %n %{%Y-%m-%d}_%n` | put today's date in front of each selected name: `2026-12-15_photo.jpg` |
| `cmd /c ren %n %{%Y-%m-%d_%H%M%S}_%n` | the time as well, to the second: `2026-12-15_130705_photo.jpg` |
| `cmd /c copy %n %{%Y-%m-%d}_%n` | a dated copy of each file, keeping the old one |

`ren` and `copy` are part of cmd, which is why the line starts with `cmd /c`.
The date goes in front, because there's no placeholder for the extension: put
it after `%b` and the extension is gone. It's the time you run the line, the
same for every file, not the file's own date.

### Editors and scripts

| Line | What it does |
|---|---|
| `notepad %n` | open the selected files in Notepad |
| `code %F` | open them all in VS Code |
| `python %n` | run the selected Python scripts |
| `python C:\scripts\tidy.py %F` | run a script of your own on the selected files |

## Good to know

You don't need quotes. Kokodir adds them around names with spaces, or with
`'`, `[` or `{`, which Git's and other Unix-style programs read in their own
way. Don't put your own quotes around a placeholder in the middle of a word;
quotes around a whole word are fine. A name that starts with a sign, such as
`-`, is given as `.\-name`, so that no program takes it for an option.

Some programs work one file at a time. When a line runs once for each file,
programs that open a black console window (7zr, ffmpeg, Python, batch files)
run one after the other, each waiting for the one before to finish. Programs
with a normal window, like Notepad, all open at once.

The console window closes as soon as the program is done, so you don't see
what it printed. If it ended with an error, the status bar tells you, for
example "7zr.exe ended with code 2". To read everything a program printed, put
`cmd /k` in front of it: `cmd /k git log --oneline -5 -- %n` keeps the window
open until you close it.

To stop, press Ctrl+C in the program's window, or close it. The files it
hasn't got to yet are skipped. A `cmd /k` window is the exception: you close it
once you've read it, and then the next file goes on. If you close Kokodir in
the middle, it warns you first; close it again and the rest is skipped.

Shells need some care, because they read characters like `&` in a name as
part of a command:

- A shell only gets names made of letters, digits and `\ . _ - :`, with no
  spaces, since it would split a name at a space. The same goes for
  PowerShell and for the programs that run something as administrator
  (`sudo`, `gsudo`). So with them, `%f` and `%d` only work in folders whose
  path has no spaces. PowerShell gets a name that starts with a digit as
  `.\name`, because it would read `0x10` as the number 16.
- cmd and batch files get names with spaces as well, unless the line names
  another shell (`cmd /c powershell ...`, or even `cmd /k findstr /i bash
  ...`) or has quotes right after `cmd /k`. VS Code's `code` is a batch file
  too.
- bash, WSL and ssh don't get `\` either, so `%f` and `%d` never work with
  them, even when cmd or PowerShell starts them (`cmd /c wsl ...`). Use `%n`
  and the other plain names instead.

If a line would give a shell a name like that, it doesn't run, and the status
bar says why. Don't put a command with placeholders in quotes after `cmd /k`:
write `cmd /k certutil -hashfile %n SHA256`, not `cmd /k "certutil ..."`.
Write cmd's own options apart too: `cmd /d /c dir`, not `cmd /d/c dir` or
`cmd /cdir`.

Windows Terminal (`wt`), `psexec` and `runas` start in a folder of their own,
where the names would point to other files, so a line with placeholders can't
use them.

A command you type without placeholders, like `cmd` or `python`, just opens
the program and leaves the rest to you.

Windows variables such as `%USERPROFILE%` work as usual:
`7zr a "%USERPROFILE%\backup\%e.7z" %N`. Put quotes around such a word, as
here: Kokodir adds none for a space that comes from a Windows variable.

Typos stay as they are. A `%` followed by a letter that isn't a placeholder is
left alone, so `%B.7z` would make a file that's really called `%B.7z`.

A line from the notes can be at most 500 characters once the placeholders are
filled in, so that you can always see all of what runs. That's a handful of
full paths, or a few dozen short names. For more files, use `%N` instead of
`%F`, or select their folder. A line you type in the address bar can usually
be longer, up to Windows' own limit of 32,767 characters.

cmd, batch files and WSL don't run in a network folder, because there they
would quietly work in a different folder. Nor does any shell's line with
placeholders, since it might start cmd. Open the share through a drive letter
instead.

Kokodir always asks before a line that would run more than 15 times, or in
which a placeholder stands for a whole drive or your home folder, even if you
told it not to ask. It doesn't look at a drive you write in the line yourself,
as in `robocopy E:\ D:\copy /E`.
