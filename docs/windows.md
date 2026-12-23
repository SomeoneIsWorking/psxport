# Windows release

Owns the x86-64 Windows archive of every title: the cross toolchain, the target libraries, the package
and its audits. Rules it meets are the `release` skill's; `docs/appimage.md` is the Linux counterpart and
shares its title identity, version and content audit (`tools/port/release_package.py`). A title with updates has no version
in the archive's name (`docs/updates.md`).

| piece | role |
|---|---|
| `vendor/target-platform` (shared `target-platform` repo) | the llvm-mingw 20260922 (UCRT) toolchain file, `-static`, so the C++ runtime and winpthreads are linked in; zlib, SDL3 (fork), SDL3_image and FreeType from pinned, checksummed sources (`libraries.json`), each built once per pin; the AppImage build provisions the same pins |
| `tools/port/release_platform.py` | its provisioning under psxport's dependency root (shared with `docs/macos.md`), plus `PSXPORT_TARGET_DEPENDENCY_PREFIX` |
| `tools/port/consumer_build.py --platform windows` | the title's build in `build/windows`, with the title's icon compiled in as a resource (`app_icon.py`, `psxport_add_product`) |
| `tools/port/windows_package.py` | `<Name>-<version>-windows-x86_64.zip`: `<Name>/<Name>.exe` (stripped), `assets/`, the licence, and the title's `recomplauncher.json` when it has one |
| `.github/workflows/title-release.yml` `windows` | the same build and package on the Ubuntu runner, uploaded to the title's release |

## Inputs and outputs
In: a clean title commit, its desktop entry `Name=` and licence. Out:
`build/package/windows/out/<Name>-<version>-windows-x86_64.zip`.

## Invariants
- No game content: the shared content audit refuses disc images, PS-X EXEs and manifest-named files.
- Every imported DLL ships with Windows 10 or later (system DLLs and the Universal CRT); anything else is
  refused.
- An executable beside `assets/` is a package: it defaults to a window, reads those assets and keeps its
  data in `%APPDATA%\<executable name>` (`psx::config::Config`, `docs/title-host.md`).
- Host-only mechanisms have Windows owners: the watchdog's timer and fault hooks (`watchdog_win32.cpp`),
  backtraces (`host_backtrace.cpp`), diagnostic text capture (`text_capture.cpp`).

## Check
From a title root: `uv run --frozen python external/psxport/tools/port/consumer_build.py --platform windows
--target <product>`, then `windows_package.py --binary build/windows/bin/<product>.exe`. The run prints the
import and content audits. Under Wine a hidden window gets no surface, so frames come from a visible window on
a container's own Xvfb (Fedora 44, `wine-core`, `mesa-vulkan-drivers`), the archive's `<Name>.exe` started
with the disc and `PSXPORT_PRESENT_SHOT_AT`. Tomba 2 (2026-11-15): `PSXPORT_AUTO_SKIP=true` reaches free roam
at frame 764 and present 1000 shows Tomba outside his house, 0 faults. That run predates the interpreter;
it was on the recompiler.

## Problems met and their fixes
| problem | cause | fix |
|---|---|---|
| POSIX-only diagnostics | `execinfo.h`, `open_memstream`, `SIGALRM`/`sigaction`, `localtime_r`, `usleep` | per-platform owners named above; `SIGUSR1` snapshot trigger only where the signal exists |
| A wide path to libchdr | `std::filesystem::path::c_str()` is `wchar_t` | `Disc::openImage` takes a path and converts once |
| Hidden-window runs never present under Wine | Wine creates no surface for a hidden window, with either display driver | the container check above |

## Open
- Unsigned: SmartScreen warns on first run.
- Not yet run on a Windows kernel; Wine 11 is the evidence.
