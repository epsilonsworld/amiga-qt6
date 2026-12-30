# Qt 6 for AmigaOS — epsilonsworld branch

This branch is alfkil's [amiga-qt6](https://github.com/alfkil/amiga-qt6) (Qt 6.2.0 for AmigaOS 4)
with fixes made while porting [Phototonic](https://github.com/epsilonsworld/phototonic/tree/amigaos4)
to AmigaOS 4.1 Final Edition, by Steven "Epsilon" Jeffery
([epsilonsworld.com](https://epsilonsworld.com)). Qt is under the GNU LGPL version 3; these
changes are under the same licence.

## Changes to Qt

| File | Change |
|---|---|
| `src/plugins/platforms/amiga/qamigacommon.cpp/.h` | The screen size is read from the Workbench screen instead of a fixed 1920x1080, so windows open inside the screen on smaller displays; the area below the screen title bar is reported as the available geometry. |
| `src/plugins/platforms/amiga/qamigawindow.cpp` | Mouse wheel direction: AmigaOS reports a positive WheelY for wheel-down, Qt expects positive for wheel-up, so both axes are flipped. Windows are no longer limited to 1920x1080. Right mouse button is delivered to Qt (`WA_RMBTrap`) so context menus work. Windows that are transparent for input (the drag-and-drop picture) open without taking activation, so mouse moves keep going to the window being dragged from. |
| `src/plugins/platforms/amiga/qamigaclipboard.cpp/.h` (new) | Amiga clipboard: text to and from clipboard.device unit 0 as IFF FTXT/CHRS (Latin-1). Url lists are written as AmigaDOS paths, one per line. Other data (images) stays inside the program. |
| `src/plugins/platforms/amiga/qamigaintegration.cpp/.h` | Uses the clipboard above and Qt's `QSimpleDrag` for drag and drop inside Qt programs; both are destroyed before the screen and message port at exit. |
| `src/plugins/platforms/amiga/qamigaworkbench.cpp/.h` (new) | Workbench: Qt windows are AppWindows (icons dropped from Workbench become Qt drops of file urls); `QAmigaWbDrag` copies files dropped on Workbench drawer windows or drawer/disk icons (`WhichWorkbenchObjectA`, `UpdateWorkbench`). |
| `qamigaclipboard.cpp` (update) | Pictures: written as 24-bit IFF ILBM; read ILBM 1-8 planes, EHB, HAM6/8, 24/32-bit. Copied picture files go to the clipboard as the picture. |
| `qamigacommon.cpp` | `QCursor::pos()` returns the real pointer position (was always 10,10, so context menus opened in the corner). |
| `qamigawindow.cpp` (update) | Full screen (borderless window over the whole screen, reopened), `raise()`/`lower()`, `IDCMP_ACTIVEWINDOW` passed to Qt, a closing window's pending messages are removed from the shared port first. |
| `src/opengl/qplatformbackingstoreopenglsupport.cpp` | **Experimental.** On big-endian CPUs the window contents were uploaded to OpenGL with the colour bytes in the wrong order (blue cast). The image is now converted to RGBA byte order before upload. This corrected the colours on an X1000, but the OpenGL image viewer in Phototonic then drew black, so this change is still being worked on. |

## Compatibility: new AmigaOS behaviour is opt-in (20 Dec 2026)

Programs built against this branch behave exactly as they did with commit 353c9c31 unless they
ask for the new behaviour. That way a rebuilt program needs no retesting, and only the programs
that want the new behaviour (LibreOffice, Phototonic) switch it on.

| Feature | What it switches on | Off (the default) |
|---|---|---|
| `paths` | `Volume:` and `Assign:` paths are absolute; `SYS:` is a root; `SYS:C` has file name `C` and path `SYS:`; a name is joined to a drawer ending in `:` without a `/` (`QDir::filePath`, `absoluteFilePath`, search paths, `QTemporaryFile`, `QStandardPaths`); the application name drops the volume part | as before: only `/...` is absolute, `T:` + `x` gives `T:/x` |
| `dirs` | `QDir::homePath()` is the program's drawer, `QDir::tempPath()` is `T:` (`/T` with clib4 Unix paths on), `QDir::drives()` gives `Name:` (`/Name` with Unix paths on) | as before: home `/qt6-amiga`, temp empty, drives `/Name` |
| `fonts` | Qt also loads the fonts in `FONTS:_TrueType` | as before: `/Fonts/_TrueType` |
| `all` | all three | |

A program asks for them in one of its own source files:

```
extern "C" { const char *qt_amiga_features = "paths,dirs,fonts"; }   // or "all"
```

or with the environment variable `QT_AMIGA_FEATURES` (for example `setenv("QT_AMIGA_FEATURES",
"all", 1)` at the start of `main()`); the variable wins over the built-in string. Qt reads the
choice once, the first time it needs it. `QT_QPA_FONTDIR` and `QT_HOME` still work as before.

Always on, because they only fix crashes, hangs or broken input and change no API results:

- `src/3rdparty/harfbuzz-ng/src/hb-atomic.hh`: HarfBuzz's pointer compare-and-swap is the strong
  form. With the weak form, a lost reservation between `lwarx` and `stwcx.` (a TLB miss when the
  pair straddles a page, on the e500 in the A1222 and the 440 in the Sam460) made
  `hb_lazy_loader_t` throw away and rebuild a whole font-table accelerator and try again, which
  could miss again every time: the program hung in text shaping, at start-up or when quitting.
  Whether a build was hit depended only on where the linker put that code, so any Qt program
  could be affected. Found with Epsilons Music Manager.
- `src/plugins/platforms/amiga/qamigawindow.cpp`: typed text (below).

Tested in QEMU (sam460ex) with a test program built three ways: against 353c9c31, against this
branch with no features (identical output), and with `all` (both the variable and the built-in
string).

## Drawer listing with clib4 2.6 (31 Dec 2026, branch libreoffice-probe-fixes)

clib4 2.6 `stat()` makes up an inode number for files on a filesystem with no object IDs (CDs,
FAT), so the Amiga drawer reader in `src/corelib/io/qfilesystemiterator_unix.cpp` found that
`stat()` and `Lock()` "named different drawers" and fell back to `readdir()`, whose path then put
"/" after the volume ("SYS:/C", the drawer above SYS:). With clib4 2.6, QDir listed 4 of the 27
entries of SYS: on the 4.1 FE install CD and found no fonts. Now "Volume:dir" paths skip the check
when the filesystem has no object IDs, and the `readdir()` path joins names to "Volume:" without
a slash. The epsilonsworld branch has the same reader (unchanged there).

## Event loop wakes at once (31 Dec 2026, branch libreoffice-probe-fixes)

With no socket notifiers, Qt's Amiga event loop waits only for Exec signals (its wake-up signal
and the window port), through clib4's `waitpoll()`. clib4 2.5/2.6 look at those signals only once
a tick (`Delay(1)`, 20 ms), so every wake-up from another thread waited up to 20 ms (A1222:
17-20 ms). `qt_safe_poll()` (`src/corelib/kernel/qcore_unix.cpp`) now waits for the signals with
Exec `Wait()` and a timer.device request for timeouts when there are no descriptors. In QEMU the
LibreOffice Qt Probe's RunInMainThread test (T7.2) went from about 20 ms to 2.9 ms per call. Always
on, on this branch only.

## Renaming files without hard links (21 Dec 2026, branch libreoffice-probe-fixes)

`QFile::rename()` renamed a file by making a hard link to it and deleting the original (Qt's Unix
code, `src/corelib/io/qfilesystemengine_unix.cpp`). On AmigaOS `link()` is a DOS hard link
(`MakeLink`, `LINK_HARD`), and doing this in RAM: crashed `ram-handler.kmod` with a DSI on an X1000
and an A1222 (AmigaOS 4.1 FE), in the LibreOffice Qt Probe's file test; the machine could not
recover. In QEMU with the 4.1 FE install CD the same test passed, so it could not be reproduced
there. Hard links are now not used on AmigaOS: `rename()` instead. Always on (it is a crash fix;
`QFile::rename()` still refuses to overwrite an existing file). Programs built before keep the old
code until they are rebuilt; any that rename files with Qt (`QFile::rename`) should take it.

## Fixes from the LibreOffice Qt Probe (Dec 2026)

The path, folder and font changes below are now opt-in (see above); the typed-text fix is always on.

Found and tested in QEMU (sam460ex, AmigaOS 4.1 FE install CD) with the LibreOffice Qt Probe,
which checks the Qt features LibreOffice's Qt 6 GUI plugin needs.

| File | Change |
|---|---|
| `src/corelib/io/qfilesystementry.cpp` | Volume and assign paths (`SYS:`, `Work:Docs`) count as absolute: a colon before any slash. They counted as relative, so Qt put the current drawer in front (`Work:app/SYS:`), which broke the file dialog, font loading and every absolute path. `SYS:` is a root; the file name of `SYS:C` is `C` (was `SYS:C`) and its path is `SYS:`. |
| `src/gui/text/qplatformfontdatabase.cpp` | Font folder `FONTS:_TrueType` (was `/Fonts/_TrueType`, which found nothing, so Qt had no system fonts). |
| `src/plugins/platforms/amiga/qamigawindow.cpp` | Typed text: the keymap's ISO-8859-1 bytes were decoded as UTF-8 (accented letters became U+FFFD) and added once per byte; a keymap overflow (-1) wrote before the buffer. |
| `src/corelib/io/qfilesystemengine_unix.cpp` | Temporary folder `T:` (was empty, so `QTemporaryFile` failed); home folder the program's drawer when `QT_HOME` isn't set (was `/qt6-amiga`). Both follow the program's path mode, see below. |
| `src/corelib/io/qstandardpaths_unix.cpp` | Standard locations under a home ending in a colon (a program in a volume's root, `Work:`) are joined without the slash (`Work:.config`; `Work:/.config` meant the drawer above). |
| `src/corelib/io/qfsfileengine_unix.cpp` | `QDir::drives()` gives `RAM Disk:` (was `/RAM Disk`) for programs using Amiga paths, see below. |

`QTemporaryFile` (both path modes): the application name taken from the program's path kept the
volume (`SYS:Prog`), so default temporary names were `T:/SYS:Prog.XXXXXX`; it now starts after the
last `/` or `:`. A temporary folder ending in a colon is joined without a slash (`T:prog.XXXXXX`;
`T:/…` is the drawer above T:).

Programs that switch on clib4's Unix-style paths (`enableUnixPaths()`, as Phototonic does) keep the
Unix forms: `QDir::drives()` gives `/RAM Disk`, the temporary folder is `/T` and the home folder the
program's drawer as `/Work/Apps/Prog` (checked with `unixPathsEnabled()`). Programs using Amiga paths
get `RAM Disk:`, `T:` and `Work:Apps/Prog`. The home folder is the program's drawer as a real path,
not `PROGDIR:`, which only works in the program's own process (threads are separate processes). Both are tested: Phototonic's self-test checks the Unix forms.
- Joining a drawer and a name (`QDir::filePath`, `QDir::absoluteFilePath`, `QFileInfo(QDir, name)`, Qt
  search paths, the organisation/application part of standard locations) adds no `/` after a name ending
  in `:`. `QDir("T:").filePath("x")` is `T:x`; `T:/x` would mean the drawer above `T:`.

Rechecked on 20 Dec 2026 in QEMU with this branch up to cf69f863 (all the commits above): the
probe again passes 62 tests with 0 failures and the same 5 gaps (Amiga-path mode: home `GLTEST:app`,
temp `T:`, drives `RAM Disk:`, temporary file `T:QtProbe.XXXXXX`, file dialog on `SYS:` 27 entries).

**Known problem (not caused by these fixes):** a cross-thread wake-up sometimes doesn't arrive.
Running the probe's thread tests three times in a row (`QtProbe MINI=7`), the second round hung
waiting for queued calls to a `QThread` with its own event loop; another full run hung once in the
main-thread equivalent (posted event + condition variable). It happens with and without the
path-mode commits, so it is older; the cause (Qt's AmigaOS event dispatcher or clib4's
`waitselect()`) is not found yet. Programs that rely on worker threads waking an event loop can
stall now and then.

Programs with text in their windows need a bigger stack than a Shell's default (the first
window with text hung): add a stack cookie, for example `$STACK: 2097152`.

## Build files in this folder

- `configure-qt-epm.sh` — configures a slim static Qt (Core, Gui, Widgets, OpenGL,
  OpenGLWidgets, Concurrent; no network, SQL or D-Bus) for clib4.
- `configure-qt-spe.sh` — the same for the AmigaOne A1222 (e500/SPE) toolchain.
- `qt-amiga-toolchain.cmake`, `qt-amiga-toolchain-spe.cmake` — CMake toolchain files.
- `cmake-Platform-AmigaOS.cmake` — copy to CMake's `Modules/Platform/AmigaOS.cmake`
  (CMake 3.22 has no AmigaOS platform file).
- `cmake_automoc_parser-wrapper.sh` — the host Qt 6.2.4 `cmake_automoc_parser` needs
  `--timestamp-file-path`, which the Qt 6.2.0 build system doesn't pass. Rename the real
  parser to `cmake_automoc_parser.real` and put this wrapper in its place.

Set before running a configure script:

```
export AMIGA_CROSS=<cross-compiler prefix, containing bin/ppc-amigaos-gcc and ppc-amigaos/SDK>
export QT_SRC=<this repository>
export QT_PREFIX=<install folder>
```

## Requirements

- AmigaOS 4 cross-compiler and SDK: [AmigaLabs adtools](https://github.com/AmigaLabs/adtools)
  (GCC 11, clib4). For the A1222, a GCC 8.5 build for the e500/SPE target and clib4 built with
  `SPE=yes`.
- Host Qt tools of a close version (Qt 6.2.4 from Ubuntu 22.04 was used) in `/opt/qthost/usr`.
- CMake 3.22 and Ninja.
- The OpenGL ES 2 and Warp3D Nova headers from the Enhancer software SDK (not included here),
  with lower-case file names, in `ppc-amigaos/SDK/local/common/include`.
- In the AmigaOS SDK headers `interfaces/exec.h`, `clib/exec_protos.h` and
  `interfaces/filesysbox.h`, a parameter named `signals` clashes with Qt's `signals` macro;
  rename the parameter (for example to `sigs`).

## Fixes for EPM (Phototonic) and the `epm/` folder

- **Image scaling and conversion in one pass on AmigaOS** (`src/gui/painting/qimagescale.cpp`,
  `src/gui/image/qimage.cpp`, `src/gui/image/qimage_conversions.cpp`): Qt splits big resizes and
  conversions into jobs on its thread pool; on AmigaOS that crashed (DSI in a "pthread id" task,
  then "Parent process has tried to exit before all children have"). AmigaOS runs on one CPU
  core, so the threads gained nothing; under `__amigaos4__` the work is done in the calling thread.
- `epm/buildlibs.sh`: builds libwebp, libtiff, libde265 and libheif for clib4 (classic or SPE).
- `epm/libheif-1.17.6-epm.patch`: accepts photos from recent iPhones (gain-map and Exif items
  that refer to more than one image), and no libde265 worker threads on AmigaOS.
- `epm/clib4-epm.patch` (against AmigaLabs clib4 4083128): `lstat()` through `Lock()` and
  `ExamineObjectTags()` instead of a raw `ACTION_LOCATE_OBJECT` packet, which broke on FAT
  volumes ("invalid object lock"), and the library renamed to `clib4epm.library` so a program
  can carry its own copy in `PROGDIR:Libs`. The SPE copy uses the name `clib4epmspe.library`.
- `epm/epm.specs.example`: GCC specs that link a program against that copy's `crtbegin.o`
  (pass with `-specs=`).
