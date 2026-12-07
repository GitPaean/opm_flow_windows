# Building OPM Flow (`flow_blackoil`) natively on Windows with MSVC

This document describes how to build a **pure native Windows** `flow_blackoil.exe`
(MSVC PE32+ binary, no WSL / Cygwin / MSYS) from the OPM sources plus the
DUNE core modules.

It assumes the Windows/MSVC source fixes have been merged into (or are present in)
`opm-common`, `opm-grid`, and `opm-simulators`. Everything else — toolchain,
third-party dependencies, the small POSIX compatibility shims, the build flags,
and the build order — is captured here and automated by `build-all.ps1`.

---

## 1. Overview

```
opm_flow\                     <- OPM_ROOT
  src\
    dune-common\  dune-geometry\  dune-grid\  dune-istl\   (DUNE 2.11.0)
    opm-common\   opm-grid\       opm-simulators\          (OPM, with Win/MSVC fixes)
  vcpkg\                      <- dependency manager (Boost, fmt, SuiteSparse, BLAS/LAPACK)
  compat\include\            <- small POSIX shims supplied by THIS build harness
  build\                     <- out-of-source build trees (one per module)
  install\                   <- shared install prefix (DUNE + opm-common + opm-grid land here)
  setup-env.ps1              <- loads MSVC (vcvars64) + vcpkg into a shell
  build-module.ps1           <- configure/build/install one module with the right flags
  build-all.ps1              <- end-to-end driver (this is the "workflow")
```

**Build order** (each step's output is consumed by the next):

```
DUNE: dune-common -> dune-geometry -> dune-istl -> dune-grid
OPM:  opm-common  -> opm-grid      -> opm-simulators (target: flow_blackoil)
```

**Standards / config:** OPM needs **C++20**, DUNE needs C++17. We build **Release**,
**static** OPM libraries, with MPI/OpenMP/Fortran **disabled** (serial,
single-threaded). See §8 for enabling those later.

---

## 2. Prerequisites

- Windows 10 or 11, x64.
- `git` and `winget` on PATH (both ship with current Windows).
- ~15 GB free disk (toolchain + vcpkg buildtrees + build output).
- Internet access (downloads the toolchain, vcpkg packages, and DUNE/OPM sources).

---

## 3. Install the toolchain (MSVC + CMake + Ninja)

One `winget` command installs the VS 2022 Build Tools with the C++ workload,
the Windows SDK, and the bundled CMake + Ninja. **It triggers a UAC prompt — approve it.**

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools -e `
  --accept-package-agreements --accept-source-agreements `
  --override "--quiet --wait --norestart `
    --add Microsoft.VisualStudio.Workload.VCTools `
    --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    --add Microsoft.VisualStudio.Component.Windows11SDK.22621 `
    --add Microsoft.VisualStudio.Component.VC.CMake.Project `
    --includeRecommended"
```

This provides:
- `cl.exe` / `link.exe` — MSVC 14.4x (VS 17.14), full C++20 support
- the Windows 11 SDK
- CMake (>= 3.31) and Ninja, under the VS install

> The full Visual Studio IDE works too; only the C++ x64 toolset + Windows SDK
> + CMake + Ninja are required. `setup-env.ps1` locates whichever install via `vswhere`.

---

## 4. Lay out the tree and fetch sources

```powershell
$Root = "C:\Users\<you>\Desktop\opm_flow"   # pick any path without spaces
New-Item -ItemType Directory -Force -Path $Root\src | Out-Null
Set-Location $Root

# The commits this harness pins - vcpkg, the OPM modules, Trilinos - as
# build-all.ps1 checks them out
$lock = Get-Content -Raw opm-sources.json | ConvertFrom-Json

# vcpkg at the pinned commit: its ports decide every dependency's version. One
# commit is all classic-mode vcpkg needs.
git init vcpkg
git -C vcpkg remote add origin https://github.com/microsoft/vcpkg.git
git -C vcpkg fetch --depth 1 origin $lock.vcpkg.commit
git -C vcpkg checkout --detach FETCH_HEAD

# DUNE core modules, pinned to the 2.11.0 release
# (https://github.com/dune-project/$m.git mirrors them if the GitLab is down)
foreach ($m in 'dune-common','dune-geometry','dune-grid','dune-istl') {
  git clone -c core.autocrlf=false https://gitlab.dune-project.org/core/$m.git src\$m
  git -C src\$m checkout v2.11.0
}
# and their patches (build-all.ps1 applies them too; §14 lists them)
git -C src\dune-common apply "$PWD\patches\dune-common-windows.patch"
git -C src\dune-grid   apply "$PWD\patches\dune-grid-windows.patch"

# OPM modules: the 'windows' branch of the forks carrying the Windows fixes on
# top of OPM master - upstream does not build with MSVC on its own - checked out
# at the commits opm-sources.json pins, a set verified to build together
foreach ($m in 'opm-common','opm-grid','opm-simulators') {
  $pin = $lock.modules.$m.commit
  git clone -c core.autocrlf=false --branch windows https://github.com/GitPaean/$m.git src\$m
  git -C src\$m fetch origin $pin     # a later rebase may have taken it off the branch
  git -C src\$m checkout --detach $pin
}
```

> `core.autocrlf=false` keeps the checkout byte-exact: git for Windows otherwise
> rewrites text files to CRLF, and OPM's position-sensitive Eclipse test files
> (e.g. `tests/ECLFILE.FINIT`) reject the inserted `\r`.

> DUNE 2.11.0 satisfies OPM's `>= 2.9` requirement. 2.10.0 builds too
> (`build-all.ps1 -DuneVersion v2.10.0`, which takes its own dune-grid patch from
> `patches\v2.10.0\`). Avoid DUNE `master`, which can drift ahead of what OPM
> master tracks.

---

## 5. Build the third-party dependencies with vcpkg

```powershell
Set-Location $Root\vcpkg
.\bootstrap-vcpkg.bat -disableMetrics

.\vcpkg.exe install --triplet x64-windows `
  suitesparse-umfpack fmt lapack `
  boost-test boost-date-time boost-property-tree boost-mpl `
  boost-range boost-spirit boost-filesystem boost-system `
  boost-iostreams
```

What this gives OPM:
- **`lapack`** → reference LAPACK over **OpenBLAS**'s BLAS, and makes
  `find_package(BLAS)`/`find_package(LAPACK)` work. Reference LAPACK is
  Fortran: vcpkg compiles it with a MinGW gfortran it downloads itself, so no
  Fortran compiler needs installing (the gfortran runtime DLLs then ship beside
  `flow.exe`). A vcpkg from before July 2026 (microsoft/vcpkg#52938) takes any
  Fortran compiler it finds instead - on Visual Studio 2026 with the C++ Clang
  tools, as GitHub's windows-latest runners have it, the `flang.exe` those
  include, which stops on `Cannot parse module file for module
  'iso_fortran_env'`. The harness pins a vcpkg newer than that.
- **`suitesparse-umfpack`** → UMFPACK (+ its AMD/CHOLMOD deps). We deliberately
  use `suitesparse-umfpack`, **not** the full `suitesparse` metapackage, to skip
  GraphBLAS/SPEX (heavy, need GMP/MPFR, unused by OPM).
- **`fmt`**, and the **Boost** components OPM actually uses.
- **`boost-iostreams`** → needed by opm-upscaling (`-Upscaling`): its
  `CMakeLists_files.cmake` adds `benchmarks/upscale_relperm_benchmark.cpp` to the
  build whenever `Boost_VERSION > 1.66`, without checking that the
  `Boost::iostreams` target exists, so the compile fails on a missing
  `boost/iostreams/copy.hpp` if the package is absent.

cJSON is **not** installed via vcpkg — opm-common downloads and builds it itself
at configure time (works offline only if previously cached).

> First run compiles OpenBLAS and SuiteSparse and can take 20–40 min. vcpkg
> caches results, so re-runs are fast.

---

## 6. The POSIX compatibility shims (`compat\include\`)

Windows/MSVC lacks a handful of POSIX headers/functions that OPM uses, and it
has no Fortran compiler to generate the BLAS name-mangling header. Rather than
patch every `#include`, we put small shim headers on the include path. These are
part of **this build harness** (not the OPM repos) and are generated by
`build-all.ps1`. The files are:

| File | Purpose |
|------|---------|
| `compat\include\unistd.h` | maps POSIX I/O to MSVC `<io.h>`/`<process.h>`; adds `STD*_FILENO`, `R_OK/W_OK/F_OK/X_OK`, `sleep`/`usleep` |
| `compat\include\sys\ioctl.h` | empty stub (no `TIOCGWINSZ`) so terminal-width code uses its default branch |
| `compat\include\sys\utsname.h` | `struct utsname` + `uname()` from `COMPUTERNAME`/`PROCESSOR_ARCHITECTURE` |
| `compat\include\getopt.h` | minimal `getopt()`, and `getopt_long()` for `networkgraph`'s `--input-skip-mode`, for the optional CLI tools |
| `compat\include\FCMacros.h` | Fortran name-mangling (`FC_GLOBAL(name,NAME) = name##_`, the gfortran/OpenBLAS ABI) — normally generated by CMake's FortranCInterface |

`build-module.ps1` adds `-I compat\include` to **both** `CMAKE_CXX_FLAGS` and
`CMAKE_C_FLAGS` (the C flag matters: `opm-grid/.../trans_tpfa.c` needs `FCMacros.h`).

---

## 7. Compile flags and configure options

`build-module.ps1` applies these to every module:

**`CMAKE_CXX_FLAGS`:**
```
/permissive- /Zc:__cplusplus /Zc:preprocessor /bigobj /EHsc /wd4068
-D_USE_MATH_DEFINES /DWIN32 /D_WINDOWS /I <OPM_ROOT>\compat\include
```
- `/permissive-` — accept the alternative tokens `and`/`or`/`not` DUNE uses, and conform generally.
- `/Zc:__cplusplus` — report the real `__cplusplus` value (MSVC otherwise lies).
- `/Zc:preprocessor` — conformant preprocessor.
- `/bigobj` — OPM/DUNE template-heavy TUs exceed the default object-section limit.
- `/wd4068` — ignore unknown `#pragma GCC ...`.
- `-D_USE_MATH_DEFINES` — expose `M_PI` etc.
- `/DWIN32 /D_WINDOWS` — CMake's default Windows defines (must be restored because
  setting `CMAKE_CXX_FLAGS` overrides `CMAKE_CXX_FLAGS_INIT`).

**`CMAKE_C_FLAGS`:** `/wd4068 -D_USE_MATH_DEFINES /DWIN32 /D_WINDOWS /I <OPM_ROOT>\compat\include`

**Configure options (per module):**
```
-DCMAKE_BUILD_TYPE=Release
-DCMAKE_INSTALL_PREFIX=<OPM_ROOT>\install
-DCMAKE_PREFIX_PATH=<OPM_ROOT>\install
-DCMAKE_TOOLCHAIN_FILE=<OPM_ROOT>\vcpkg\scripts\buildsystems\vcpkg.cmake
-DVCPKG_TARGET_TRIPLET=x64-windows
-DBUILD_TESTING=OFF
-DBUILD_EXAMPLES=OFF          # skip optional CLI tools (path/getopt issues)
-DWITH_NATIVE=OFF             # drop -mtune=native (a GCC flag)
-DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE      # default off; enabled by build-all.ps1 -Mpi
-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE   # default off (MSVC OpenMP 2.0 rejects size_t
                                           # loop counters); enabled by build-all.ps1 -OpenMP
-G Ninja
```

---

## 8. Build, in order

With the env loaded (`. .\setup-env.ps1`), `build-module.ps1 <module> [-Target <t>] [-Jobs N]`
configures + builds + installs one module (`-Jobs` defaults to 4). The full sequence:

```powershell
. .\setup-env.ps1
.\build-module.ps1 dune-common
.\build-module.ps1 dune-geometry
.\build-module.ps1 dune-istl
.\build-module.ps1 dune-grid
.\build-module.ps1 opm-common          # installs opmcommon.lib + headers + cmake config
.\build-module.ps1 opm-grid            # installs opmgrid.lib
.\build-module.ps1 opm-simulators -Target flow_blackoil
```

The result: `build\opm-simulators\bin\flow_blackoil.exe` (plus the vcpkg DLLs
`fmt.dll`, `umfpack.dll` copied next to it).

> **Target `flow_blackoil`, not `flow`.** The full `flow` target links every
> simulator variant (black-oil, gas-water, CO2, energy, …) and needs far more
> RAM and link time. `flow_blackoil` is the black-oil-only simulator.

---

## 9. Run / verify

```powershell
.\build\opm-simulators\bin\flow_blackoil.exe <deck>.DATA --output-dir=<dir>
```

A clean black-oil deck (e.g. SPE1, with `WELLDIMS` consistent with its well count)
runs to completion and writes `EGRID / INIT / UNRST / SMSPEC / UNSMRY / PRT`.

Verify it is a native binary (no POSIX emulation):

```powershell
dumpbin /headers .\build\opm-simulators\bin\flow_blackoil.exe | findstr /C:"machine" /C:"magic"
dumpbin /dependents .\build\opm-simulators\bin\flow_blackoil.exe
```
Expect `PE32+`, `x64`, and dependencies only on `KERNEL32`/`USER32`, the MSVC
runtime (`MSVCP140*`, `VCRUNTIME140*`), the Universal CRT (`api-ms-win-crt-*`),
and `fmt.dll`/`umfpack.dll` — **no** `cygwin1.dll` or `msys-2.0.dll`.

### Windows power throttling ("EcoQoS") — performance and benchmarking

Windows 11 runs **background** processes at reduced clock speed on modern
laptops (per-process "EcoQoS" power throttling; foreground GUI apps are
exempt). The effect on a compute-bound simulator is dramatic — the *same*
serial Norne binary, identical iteration counts, on an AMD Ryzen AI MAX
laptop:

| launched from                        | simulation time |
|--------------------------------------|-----------------|
| a foreground GUI (flow-gui)          | 297 s           |
| a background shell, throttling **off** | 357 s         |
| an unfocused interactive PowerShell  | 477 s           |
| a hidden/background script (default) | 579 s           |

(For reference: the identical run under Linux on the same dual-booted
laptop is 281 s — the MSVC build itself is within a few percent of GCC.)

Consequences:
- The `windows` branch of opm-simulators makes `flow` **opt out of power
  throttling at startup** (`SetProcessInformation(...ProcessPowerThrottling...)`
  in `Main.cpp`, see PATCHES.md), and flow-gui applies the same exemption to
  the simulators it spawns — so normal use gets the ~357 s row or better
  automatically. The last ~20 % (357 → 297 s) is a foreground-only boost the
  OS reserves for the focused window; running from the GUI, or flipping the
  Windows power slider to *Best performance*, closes it.
- **Never benchmark from a background/hidden shell** with binaries that lack
  the opt-out — you would be measuring the Windows scheduler, not the code
  (this cost us a day of false "MSVC is 2x slower" leads).

### Windows vs Linux performance (same dual-booted laptop)

Norne (`NORNE_ATW2013`), identical sources (MSVC vs GCC release), *Best
performance* power mode, idle machine, `Simulation time:` from the PRT
(iteration counts match within a few % in every configuration):

| ranks x threads | Linux | Windows | Win/Linux |
|-----------------|-------|---------|-----------|
| 1x1             | 289.7 | 312.7   | 1.08      |
| 1x2             | 219.7 | 229.7   | 1.05      |
| 2x1             | 173.9 | 203.5   | 1.17      |
| 2x2             | 160.1 | 167.9   | 1.05      |
| 4x1             | 130.3 | 160.0   | 1.23      |
| 4x2             | 118.0 | 153.6   | 1.30      |
| 6x2             | 102.5 | 135.2   | 1.32      |

Per-phase (Win/Linux): **assembly is 8-26 % faster on Windows in every
configuration** — MSVC has no compute regression. The gap is concentrated
in (a) the *pre/post step* phase (well/group management, timestep
bookkeeping; allocation/string-heavy CRT code): 1.48x serial, up to 1.9x
at 4-6 ranks; (b) the parallel *output write* (rank-0 gather): ~3x in
every MPI run (a few seconds); (c) linear-solve communication at 4+ ranks
(1.2x). The deficit grows with **rank count, not thread count** — OpenMP
threads are "free" on Windows (2x1 -> 2x2 gains 35 s vs 14 s on Linux).

**Recommendation for Windows runs: prefer hybrid layouts** (fewer MPI
ranks x more `--threads-per-process`); serial and 2-rank hybrid runs are
at effective parity (1.05x), and the worst case measured (6x2) is a
bounded 1.32x. SPE9-sized toy cases: serial Windows is ~10 % *faster*
than Linux; small models stop scaling at 2-4 ranks on both OSes because
the CPR/AMG setup does not scale — this is case size, not the port.

---

## 10. One-shot automation

`build-all.ps1` runs §4–§8 unattended (it generates the compat shims, bootstraps
vcpkg, installs deps, checks out DUNE, and builds every module in order):

```powershell
# after §3 (toolchain) is installed:
.\build-all.ps1                 # full SERIAL build from scratch
.\build-all.ps1 -Mpi            # full PARALLEL (MPI) build (see §13)
.\build-all.ps1 -OpenMP         # SERIAL + OpenMP threading (see §11)
.\build-all.ps1 -Mpi -OpenMP    # hybrid MPI + OpenMP (see §13)
.\build-all.ps1 -SkipClone      # sources already present
.\build-all.ps1 -SkipDeps       # vcpkg packages already installed (see note below)
.\build-all.ps1 -SimTarget all  # build every flow_* variant, not just flow_blackoil
.\build-all.ps1 -Upscaling      # also clone + build opm-upscaling (upscale_*/cpchop tools)
.\build-all.ps1 -Jobs 6         # parallel compile jobs per module (default 4; raise on a high-RAM machine)
```

The OPM modules are cloned from the `windows` branch of the GitPaean forks,
which carry the Windows fixes on OPM master; `-OpmOrg` / `-OpmBranch` point it
elsewhere. A new clone is checked out at the commit `opm-sources.json` pins,
not at the branch head: the pins are a set verified to build and run together,
where the heads move with every rebase (`-OpmLatest` takes the heads). Existing
checkouts are left as they are, with a warning when one is not at its pin;
`update-opm-pins.ps1` records a new set (README, "Pinned OPM sources"). The
release packages ship `-Mpi -OpenMP -SimTarget flow`: `flow` is the one
executable that carries every model variant.

`-OpenMP` and `-Mpi` are independent switches and compose freely; both apply to
the OPM modules only (DUNE is always built without them). `-Upscaling` adds
opm-upscaling (library + the `upscale_*` / `cpchop` tools, built with
`BUILD_EXAMPLES=ON`); it composes with `-Mpi`/`-OpenMP` too. A fully complete
build is `.\build-all.ps1 -Mpi -OpenMP -SimTarget all -Upscaling`.

`-Jobs N` sets the parallel compile jobs forwarded to every module (default 4).
OPM's template-heavy TUs are RAM-hungry, so 4 suits a smaller machine; a
≥ 32 GB box handles `-Jobs 6`–`8` comfortably. `build-module.ps1` takes the same
`-Jobs N` when building a single module by hand.

`-SkipDeps` skips the vcpkg install step, but **still checks** that every package
in the dependency list is present and installs any that are not (it reports
either *"all N packages present"* or a warning naming the missing ones). This
matters when the list grows: a tree populated before a package was added would
otherwise build for an hour and then fail deep inside an unrelated module — a
missing `boost-iostreams`, for example, breaks opm-upscaling on
`boost/iostreams/copy.hpp`. The check is a directory test per package, so it
costs nothing.

---

## 11. Distribution & next steps

- **Redistributable:** the `api-ms-win-crt-*` deps are the Universal CRT (ships
  with Windows 10/11). `MSVCP140/VCRUNTIME140` come from the VC++ Redistributable.
  For a self-contained `.exe`, build dependencies with the `x64-windows-static`
  triplet and add `-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` to static-link the CRT.
- **OpenMP (threading):** enabled with `build-all.ps1 -OpenMP`. MSVC's default
  `/openmp` is OpenMP 2.0 and rejects OPM's unsigned/`size_t` parallel-for counters
  (C3016), and OPM's `ElementChunks` idiom uses OpenMP-5.0 range-based-for (which
  MSVC does not support at all); the switch uses `/openmp:llvm` (OpenMP 3.1+) and
  the OPM modules carry index-based loop equivalents. Runtime: `libomp140.x86_64.dll`
  (ships with MSVC under `VC\Redist\...\Microsoft.VC14x.OpenMP.LLVM\`: VC143 in VS 2022,
  VC145 in VS 2026) must sit next
  to the `.exe` or be on `PATH`. Set threads with `--threads-per-process=N`.
- **MPI:** enabled with `build-all.ps1 -Mpi` (install MS-MPI first; see §13).
- **Optional CLI tools**: the examples satellite (`opmpack`, `rst_deck`,
  `opmhash`, `make_ext_smry`, …) builds fine with `-DBUILD_EXAMPLES=ON` (the
  `path`→`string` / `getopt`-shim fixes are on the windows branch). The
  `additionals` satellite (`compareECL`, `convertECL`, `summary`, …) is gated
  off on Windows in `OpmLibMain.cmake` (depends on POSIX `<getopt.h>`, which
  the repo itself cannot assume).

---

## 12. CI (GitHub Actions)

A full, ready-to-adapt workflow is provided in [`ci/windows.yml`](ci/windows.yml).
Intended location: `opm-simulators/.github/workflows/windows.yml`, with the build
harness (`setup-env.ps1`, `build-module.ps1`, `build-all.ps1`) committed under
`opm-simulators/windows/`.

Key points it implements:
- `runs-on: windows-2022` — the runner already has MSVC + CMake + Ninja, so §3 is skipped.
- Checks out `opm-simulators` (this repo) plus `opm-common` and `opm-grid` as
  siblings, and clones DUNE at `v2.11.0`, into a single layout root.
- Copies the harness scripts to that root so `build-all.ps1`'s `$Root` resolves
  to it, then runs `build-all.ps1 -SkipClone`.
- Uses vcpkg's **GitHub Actions binary cache** (`VCPKG_BINARY_SOURCES=clear;x-gha,readwrite`)
  so OpenBLAS/SuiteSparse/Boost are rebuilt only when versions change.
- Smoke-tests `flow_blackoil.exe --help` and uploads the exe (+ DLLs) as an artifact.

---

## 13. Parallel (MPI) build

This produces a **parallel** `flow_blackoil.exe` that runs across MPI ranks with
Zoltan domain decomposition — a true native Windows binary (links `msmpi.dll`).
It is built into **separate** `build-mpi\` / `install-mpi\` trees, so it does not
disturb the serial build.

### One command

```powershell
.\build-all.ps1 -Mpi
```

This: ensures MS-MPI is installed, fetches Trilinos at the commit
`opm-sources.json` pins (just that commit; `-TrilinosRef` names another) and
builds the **Zoltan package only** (against MS-MPI), then builds DUNE +
opm-common/grid/simulators with MPI enabled. Output:
`build-mpi\opm-simulators\bin\flow_blackoil.exe`.

### Prerequisites (one-time)

Install **Microsoft MPI** — both the runtime and the SDK (UAC prompts):
```powershell
winget install --id Microsoft.msmpi -e        # runtime: msmpi.dll, mpiexec
winget install --id Microsoft.msmpisdk -e     # SDK: mpi.h, msmpi.lib
```
The SDK sets machine-level `MSMPI_INC` / `MSMPI_LIB64`; `setup-env.ps1` imports
them into the build shell (already-open shells won't see them otherwise).

### Why Zoltan, and how it's built

opm-grid couples MPI to **Zoltan** (its parallel-partitioning code is under
`#if HAVE_MPI`). Zoltan isn't in vcpkg, so `build-all.ps1 -Mpi` builds the Zoltan
package from a Trilinos clone, against MS-MPI, into `install-mpi`:
```
-DTrilinos_ENABLE_ALL_PACKAGES=OFF -DTrilinos_ENABLE_Zoltan=ON
-DTrilinos_ENABLE_Fortran=OFF
-DTPL_ENABLE_MPI=ON -DMPI_USE_COMPILER_WRAPPERS=OFF
-DTPL_MPI_INCLUDE_DIRS="$MSMPI_INC" -DTPL_MPI_LIBRARIES="$MSMPI_LIB64\msmpi.lib"
-DTPL_ENABLE_DLlib=OFF -DTPL_ENABLE_Pthread=OFF        # no libdl/pthread on Windows
```
Zoltan's built-in PHG/GRAPH partitioner (what OPM uses) needs no external
partitioner TPLs (no ParMETIS/Scotch). Its C code compiles unmodified with MSVC.

### Manual build (equivalent to -Mpi)

```powershell
. .\setup-env.ps1
.\build-module.ps1 dune-common   -Mpi
.\build-module.ps1 dune-geometry -Mpi
.\build-module.ps1 dune-istl     -Mpi
.\build-module.ps1 dune-grid     -Mpi
#  ... build Zoltan into install-mpi (see args above) ...
.\build-module.ps1 opm-common    -Mpi
.\build-module.ps1 opm-grid      -Mpi
.\build-module.ps1 opm-simulators -Mpi -Target flow_blackoil
```
`-Mpi` selects the `build-mpi\` / `install-mpi\` trees and enables `USE_MPI=ON`.

### Run in parallel

```powershell
mpiexec -n 2 .\build-mpi\opm-simulators\bin\flow_blackoil.exe <deck>.DATA --output-dir=<dir>
```
Expect `Using 2 MPI processes`, `ZOLTAN Load balancing method = ... (GRAPH)`, and
a per-rank owned/overlap cell breakdown. `mpiexec` comes from the MS-MPI runtime
(`setup-env.ps1` adds it to PATH).

> **Windows Firewall:** each built exe triggers a firewall prompt on its first
> MPI socket (and a silent Block rule if the prompt is cancelled). Run
> `allow-firewall.ps1` once from an elevated PowerShell to pre-authorize every
> exe in the build trees (inbound, LocalSubnet-scoped, rule group
> "OPM Flow MPI" — removable wholesale with
> `Get-NetFirewallRule -Group "OPM Flow MPI" | Remove-NetFirewallRule`).

### Hybrid MPI + OpenMP

MPI and OpenMP are independent and compose. Add `-OpenMP` to the MPI build:

```powershell
.\build-all.ps1 -Mpi -OpenMP -SkipClone -SkipDeps -SimTarget all
# then: N ranks x M threads each
mpiexec -n 2 .\build-mpi\opm-simulators\bin\flow_blackoil.exe <deck>.DATA --threads-per-process=3 --output-dir=<dir>
```
Expect `Using 2 MPI processes with 3 OMP threads on each`. The binary links both
`msmpi.dll` and `libomp140.x86_64.dll` (copy the latter next to the `.exe`; see §11).
Pick `ranks x threads` ~ physical cores.

### Notes / limits

- MS-MPI is MPI-2-level (CMake reports v2.0). DUNE's `MPI 3.0` requirement and its
  `MPI_CXX_*_COMPLEX` traits were patched out; black-oil doesn't need them.
- **Reservoir coupling does not work under MS-MPI.** MS-MPI never implemented
  MPI's *dynamic process management* (`MPI_Comm_spawn`,
  `MPI_Comm_connect`/`accept`, `MPI_Open_port`) and, being in maintenance mode,
  never will. The symbols exist in `msmpi.dll`, so coupled-run code compiles
  and links — but a master deck using the `SLAVES` keyword fails at runtime
  when spawning slaves, with a clean, attributable error (the MPI error
  strings are logged, then `ReservoirCouplingSpawnSlaves.cpp` throws
  `"Failed to spawn slave process"`). Everything a normal domain-decomposed
  `mpiexec -n N flow <deck>` run needs — point-to-point, collectives,
  communicators — is fully supported; users who never touch reservoir
  coupling are unaffected. If coupled runs on Windows are ever required,
  **Intel MPI may bridge the gap**: it ships natively for Windows (free, part
  of the oneAPI HPC toolkit), implements dynamic process management including
  `MPI_Comm_spawn` (its Hydra service must be running), and should slot into
  this harness via the plain `find_package(MPI)` path by rebuilding the MPI
  tree against it instead of MS-MPI — promising but **unverified with OPM**;
  spawn is a lightly-exercised corner of every MPI implementation, so test
  before relying on it. The fully portable alternative is an upstream
  MPMD-style redesign of the coupling (`mpiexec -n X flow MASTER : -n Y flow
  SLAVE` + communicator splitting) that avoids `MPI_Comm_spawn` entirely.
- Distribution of an MPI binary also needs the MS-MPI **runtime** (`msmpi.dll`,
  in `System32`) on the target machine.

---

## 14. Patches to dependencies (outside the OPM modules)

The OPM source fixes live in the opm-common/opm-grid/opm-simulators commits.
Beyond those, the **only dependency source patches are in DUNE** — Trilinos/Zoltan
and every vcpkg package build unmodified. The DUNE patches are shipped as
`patches\*.patch` and applied automatically by `build-all.ps1` right after the
DUNE checkout (idempotently). They are for the pinned DUNE 2.11.0; a release
whose sources differ has its own under `patches\<tag>\`, which `-DuneVersion`
picks.

| Package | File | Why | Needed for |
|---------|------|-----|------------|
| dune-grid | `dune/grid/yaspgrid.hh` | the YGrid insertion cursors were `std::array<...>::iterator`, passed where a raw pointer is taken; MSVC's array iterator is a class, not a pointer, so they are `.data()` pointers now | **serial + MPI** |
| dune-common | `cmake/modules/DuneCommonMacros.cmake` | drop `find_package(MPI 3.0)` gate (CMake sees MS-MPI as v2.0) | MPI only |
| dune-common | `dune/common/parallel/mpitraits.hh` | guard `MPI_CXX_*_COMPLEX` (MPI-3 types absent in MS-MPI) | MPI only |
| dune-common | `dune/common/poolallocator.hh` | `PoolAllocator::max_size()` returned 1; MSVC's `std::set`/`std::map` throw `length_error("map/set too long")` once `size()` reaches the allocator's `max_size()`, so dune-istl's AMG aggregation (used by the `amg`/`cpr`/`cprw` linear solvers, incl. flow's default) aborted on the first solve | **serial + MPI** |

dune-geometry and dune-istl need **no** patches.

DUNE 2.10.0 (`-DuneVersion v2.10.0`) takes `patches\v2.10.0\dune-grid-windows.patch`
instead, which also maps `gmshreader.hh`'s POSIX `ftello`/`fseeko` to
`_ftelli64`/`_fseeki64` and makes yaspgrid's `size()` count loop use `auto`
(2.11.0 has neither problem). With 2.11.0, flow_comp needs one change in
opm-common instead, as an OPM source fix: see PATCHES.md, "DUNE 2.11.0".

**Zoltan / Trilinos:** zero source patches — only CMake configure flags
(Zoltan-only, MS-MPI without wrappers, `-DTPL_ENABLE_DLlib=OFF -DTPL_ENABLE_Pthread=OFF`); see §13.

**vcpkg packages** (Boost, fmt, SuiteSparse, OpenBLAS, LAPACK, MS-MPI): zero patches — used as built by vcpkg / the installer.

**Not patches, but supplied substitute headers** in `compat\include\` (generated by
`build-all.ps1`): `getopt.h`, `unistd.h`, `sys/ioctl.h`, `sys/utsname.h` (POSIX
shims) and `FCMacros.h` (Fortran name-mangling normally generated by
FortranCInterface). These stand in for headers MSVC/Windows lacks — needed for
the **serial** build already.

> To refresh a DUNE patch after editing the source:
> `git -C src\dune-common diff > patches\dune-common-windows.patch` (write it as
> ASCII/UTF-8, not PowerShell's default UTF-16 — e.g. via `cmd /c "... > ..."`).
