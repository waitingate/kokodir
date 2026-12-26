# Makes a release from the last commit. It builds it in a clean copy, runs the unit tests, the exe checks and the CLI
# checks on the exe that ships, and the self-test (on kokodir-test.exe, the same compiled app plus the self-test). It
# leaves in release\ the zip to publish with its SHA-256 (printed, and in a .sha256 file to publish beside it), and a
# debug copy of the exe to keep: the shipped exe with its symbols, which turns crash-log offsets into source lines (see
# src/crashlog.cpp). Needs the build tools on the PATH, or where the build guide puts them (find-tools.ps1). The release
# workflow on GitHub runs it on a version's tag (docs/BUILDING.md, section 5).
#     powershell -File scripts\release.ps1
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)   # the repository
# The C++ flags name the build folder (release\work) in a list that is split at spaces.
if ($PWD.Path.Contains(' ')) {
    throw "Move the repository to a path without spaces first: the build flags name a folder in it, split at spaces."
}
# A build setting left in the environment would change the shipped exe where no check can see it: a compiler flag or
# launcher CMake reads, another toolchain, or a folder GCC searches. Refuse to build with any of them set.
foreach ($name in (Get-ChildItem Env:).Name) {
    if ($name -match '^CMAKE_\w+_(COMPILER|LINKER)_LAUNCHER$' -or
        $name -in 'CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'LDFLAGS', 'RC', 'RCFLAGS', 'CMAKE_TOOLCHAIN_FILE', 'CPATH',
            'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH', 'LIBRARY_PATH', 'GCC_EXEC_PREFIX', 'COMPILER_PATH') {
        throw "Unset $name first: it would change the shipped exe, and no check would catch it."
    }
}
. "$PSScriptRoot\find-tools.ps1"
if (git status --porcelain) { throw 'Commit your changes first: a release is built from the last commit.' }
$header = Get-Content src\version.h -Raw
$version = [regex]::Match($header, 'KOKODIR_VERSION "([^"]+)"').Groups[1].Value
# The two lines that hold the version must agree: the exe's Properties come from both, the help box and crash log
# from the first.
$numbers = [regex]::Match($header, 'KOKODIR_VERSION_NUMBERS (\d+), (\d+), (\d+)').Groups[1..3].Value -join '.'
if ($numbers -ne $version) { throw "The versions differ: version.h says $version and $numbers." }
$out = Join-Path $PWD 'release'
# Don't overwrite a version that was already built: raise the version first (a released one is tagged, or its files
# are still in release\). Rebuilding the same number would make a different exe carry it and replace the debug copy.
$zip = Join-Path $out "kokodir-$version.zip"
$tag = git tag --list "v$version"
if ((Test-Path -LiteralPath $zip) -or ($tag -and (git rev-parse "v$version^{commit}") -ne (git rev-parse HEAD))) {
    throw "Version $version already built: raise it first (it is in release\, or tagged on another commit)."
}
$work = Join-Path $out 'work'
if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }   # literal: [ ] are no wildcards
$tests = "$work\src\tests"
function Check([string]$step) { if ($LASTEXITCODE) { throw "$step failed" } }

git clone --quiet . "$work\src"; Check 'git clone'
# Release's -Os (two files keep -O2, CMakeLists.txt), plus -g for the debug copy. Paths in it start at the work folder,
# and GCC doesn't record its command line, so the debug copy names no folder on this PC.
$flags = "-Os -g -DNDEBUG -gno-record-gcc-switches -ffile-prefix-map=$($work -replace '\\', '/')=."
cmake -S "$work\src" -B "$work\build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=$flags" `
      "-DCMAKE_C_FLAGS_RELWITHDEBINFO=$flags"
Check 'cmake'
cmake --build "$work\build"; Check 'build'
& "$work\build\unit_tests.exe"; Check 'unit tests'
$exe = "$work\kokodir.exe"
strip -o $exe "$work\build\kokodir.exe"; Check 'strip'
RunScript "$tests\exe-checks.ps1" -Exe $exe; Check 'exe checks'
RunScript "$tests\cli-checks.ps1" -Exe $exe; Check 'CLI checks'
RunScript "$tests\menu-checks.ps1" -Exe $exe; Check 'menu checks'
RunScript "$tests\watch-windows.ps1" -Exe "$work\build\kokodir-test.exe"; Check 'self-test'

# The zip holds a kokodir folder, so that Kokodir gets a folder of its own wherever it is unpacked (none of its
# kokodir-tools is used directly in Downloads, 5.3): the exe, README, LICENSE, the notices for what else is in the exe,
# and docs\COMMANDS.md, in a docs folder as the README links to it.
$pack = New-Item -ItemType Directory -Force "$work\pack\kokodir"
$docs = New-Item -ItemType Directory -Force "$($pack.FullName)\docs"
Copy-Item -LiteralPath "$work\src\docs\COMMANDS.md" -Destination $docs.FullName
Copy-Item -LiteralPath "$work\src\README.md", "$work\src\LICENSE", $exe, "$work\src\THIRD-PARTY-NOTICES.txt" `
    -Destination $pack.FullName
# Names in a zip have / between folders. Compress-Archive, and .NET's CreateFromDirectory under Windows PowerShell 5.1,
# write \, which some unzip tools on Linux and macOS keep as part of a file's name: so each name is made here, and
# the finished zip is read back to check them.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
    foreach ($file in Get-ChildItem -LiteralPath $pack.FullName -Recurse -File) {
        $name = 'kokodir/' + $file.FullName.Substring($pack.FullName.Length + 1).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $name, 'Optimal')
    }
} finally { $archive.Dispose() }
$archive = [IO.Compression.ZipFile]::OpenRead($zip)
try { $bad = @($archive.Entries.FullName) -match '\\' } finally { $archive.Dispose() }
if ($bad) { Remove-Item -LiteralPath $zip; throw "Names in the zip with \ in them: $bad" }
Copy-Item -LiteralPath "$work\build\kokodir.exe" "$out\kokodir-$version-debug.exe" -Force
Remove-Item -LiteralPath $work -Recurse -Force
# The SHA-256 for the release notes, as Get-FileHash shows it, and in a file to publish beside the zip, as sha256sum
# reads it ("<hash>  <name>").
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
[IO.File]::WriteAllText("$zip.sha256", "$($hash.ToLower())  kokodir-$version.zip`n")
"$zip"; "SHA-256: $hash"
