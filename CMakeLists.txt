cmake_minimum_required(VERSION 3.20)
# The app's name. (In the code it is kAppName in src/util.h.)
project(kokodir LANGUAGES C CXX RC)

# docs/BUILDING.md has a g++ command that builds kokodir.exe without CMake, from the same flags, files and libraries
# as below: change it with them.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# C for the lock alone (src/lock.c, and Monocypher under it), which another program can take as it is.
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
# -Os: the exe is a fifth smaller than with -O2 (390 KB, not 486), and as fast where Windows does the work. The two
# files whose own loops take the time, a folder's sorting and filtering and the drawing of its rows, keep -O2: with
# -Os, showing a folder and painting it were 3 to 4% slower. They are files of their own, split from folder.cpp and
# filelist.cpp, so the rest of those is -Os: 34 KB less, and as fast. scripts/release.ps1 and docs/BUILDING.md say -Os
# too.
set(CMAKE_CXX_FLAGS_RELEASE "-Os -DNDEBUG")
set(CMAKE_C_FLAGS_RELEASE "-Os -DNDEBUG")
set_source_files_properties(src/sorting.cpp src/rows.cpp PROPERTIES COMPILE_OPTIONS -O2)

add_compile_definitions(UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
# Any warning fails the build, here and in the build on GitHub alike. GCC builds Kokodir; clang builds it only to run
# the tests under AddressSanitizer (docs/BUILDING.md), without the checks GCC does not make for C++ either.
add_compile_options(-Wall -Wextra -Wshadow -Wconversion -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  add_compile_options(-Wduplicated-cond -Wduplicated-branches -Wlogical-op)
  # More that the code meets already, so new code is held to them too. Left out, as they only ask for casts around
  # Windows' own constants and macros: -Wsign-conversion, -Wcast-align, -Wold-style-cast, -Wuseless-cast,
  # -Wzero-as-null-pointer-constant, -Wnon-virtual-dtor (COM interfaces).
  add_compile_options(-Wpedantic -Wnull-dereference -Wcast-qual -Wmissing-declarations -Wdouble-promotion -Wformat=2
                      -Wredundant-decls -Wundef -Wfloat-equal -Wunused-macros -Wswitch-enum
                      -Wunused-const-variable=1)
  # C++'s own, which the C compiler takes for an error.
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-Wsuggest-override;-Woverloaded-virtual;-Wextra-semi;-Wdeprecated-copy-dtor;-Wmismatched-tags;-Wredundant-tags>")
else()
  add_compile_options(-Wno-sign-conversion -Wno-string-conversion -Wno-unused-lambda-capture
                      -Wno-microsoft-exception-spec)
endif()
# A bad index (or other misuse of the standard library) stops the program with a message
# instead of quietly reading the wrong memory.
add_compile_definitions(_GLIBCXX_ASSERTIONS)
# No C++ exceptions: nothing here throws, and where the library would, crashlog.cpp logs it and stops, as an
# exception nothing caught did. The exception runtime would be some 230 KB of the exe.
add_compile_options(-fno-exceptions)
# A signed integer overflow stops it too, instead of giving a wrong number. The crash log then
# shows exception 0xC000001D (an illegal instruction). In clang's test build only that check traps, so that UBSan's
# other checks say where they tripped (docs/BUILDING.md).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  add_compile_options(-fsanitize=signed-integer-overflow -fsanitize-undefined-trap-on-error)
else()
  add_compile_options(-fsanitize=signed-integer-overflow -fsanitize-trap=signed-integer-overflow)
endif()
# A buffer on the stack written past its end stops it as the function returns, before the return address it ran over
# is used: a guard value beside each array, as MSVC's /GS puts there by default. About 18 KB of the exe.
add_compile_options(-fstack-protector-strong)
add_link_options(-fstack-protector-strong)
# The runtime checks put the path of the failing header into the exe. Call the compiler's folder "mingw64" there,
# wherever it really is: the exe then holds no user name (it may live under C:\Users\<name>) and is the same from any PC.
get_filename_component(MINGW_ROOT "${CMAKE_CXX_COMPILER}" DIRECTORY)   # .../mingw64/bin
get_filename_component(MINGW_ROOT "${MINGW_ROOT}" DIRECTORY)            # .../mingw64
add_compile_options("-ffile-prefix-map=${MINGW_ROOT}=mingw64")
# One self-contained exe: no MinGW DLLs to ship alongside it. The linker drops the code and data
# nothing uses (most of libuuid's GUIDs, for one).
add_compile_options(-ffunction-sections -fdata-sections)
add_link_options(-static -Wl,--gc-sections $<$<CONFIG:Release>:-s>)

set(WIN_LIBS ole32 shell32 shlwapi comctl32 uuid)

# Path and folder logic, shared by the app and the tests.
add_library(core STATIC src/folder.cpp src/sorting.cpp)
target_link_libraries(core PUBLIC ${WIN_LIBS})

# The app, compiled once and linked twice: into kokodir.exe, what users get, and into kokodir-test.exe, the
# same plus the self-test. So the self-test checks the very code that ships.
# window.cpp is the main window's files compiled as one (app.cpp, tabs.cpp...).
# lockunit.c is the lock and Monocypher compiled as one, so that what the lock does not use is left out (GCC's
# -fwhole-program; 25 KB of the exe). Warnings are off there for Monocypher, the only code of others: lock.c meets
# them all in the tests' build below. BLAKE2_NO_UNROLLING is Monocypher's own switch for smaller code, its BLAKE2b's
# 12 rounds as a loop: 4 KB less, and a key takes as long (30 ms), since Argon2 spends its time elsewhere.
add_library(app OBJECT src/crashlog.cpp src/window.cpp src/filelist.cpp src/rows.cpp src/tree.cpp src/shell.cpp
            src/lockunit.c)
set_source_files_properties(src/lockunit.c PROPERTIES COMPILE_OPTIONS "-w;$<$<C_COMPILER_ID:GNU>:-fwhole-program>")
set_source_files_properties(src/lockunit.c src/monocypher.c PROPERTIES COMPILE_DEFINITIONS BLAKE2_NO_UNROLLING)
target_link_libraries(app PUBLIC core)

# windres reports no dependencies, so name what kokodir.rc pulls in: a new version, box, manifest or icon then rebuilds
# it.
set_source_files_properties(res/kokodir.rc PROPERTIES OBJECT_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/version.h;${CMAKE_CURRENT_SOURCE_DIR}/src/lockbox.h;${CMAKE_CURRENT_SOURCE_DIR}/res/kokodir.manifest;${CMAKE_CURRENT_SOURCE_DIR}/res/kokodir.ico")

add_executable(${PROJECT_NAME} WIN32 src/main.cpp res/kokodir.rc)
target_link_libraries(${PROJECT_NAME} PRIVATE app)
target_link_options(${PROJECT_NAME} PRIVATE -municode)

add_executable(${PROJECT_NAME}-test WIN32 src/main.cpp src/selftest.cpp res/kokodir.rc)
target_compile_definitions(${PROJECT_NAME}-test PRIVATE KOKODIR_SELFTEST)
target_link_libraries(${PROJECT_NAME}-test PRIVATE app oleacc oleaut32)
target_link_options(${PROJECT_NAME}-test PRIVATE -municode)

enable_testing()
add_executable(unit_tests tests/unit-tests.cpp src/crashlog.cpp src/lock.c src/monocypher.c)
set_source_files_properties(src/monocypher.c PROPERTIES COMPILE_OPTIONS -w)
target_link_libraries(unit_tests PRIVATE core)
target_include_directories(unit_tests PRIVATE src)
add_test(NAME unit_tests COMMAND unit_tests)
# Drives the real app in-process (opens its window for a few minutes; never sends global keystrokes).
add_test(NAME selftest COMMAND ${PROJECT_NAME}-test --selftest)
