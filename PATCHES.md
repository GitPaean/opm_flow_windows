# Windows / MSVC port patches

Patches applied to the source trees to build OPM-flow natively on Windows with
MSVC. Kept here so they can be upstreamed as PRs.

## The series as it stands (2026-12-10, on OPM master of that day)

The sections below are the working record, in the order things were found.
What is on the branches is the folded result: one commit per topic, each
message saying what it changes and why, with no fix-up commits. The trees
are exactly what the record below describes. The commits the harness builds
are pinned in [opm-sources.json](opm-sources.json). The table is the `windows`
branch as of 2026-12-10, rebased onto the OPM master of that day. The rebase of
2026-11-27, onto the master with OPM/opm-simulators#7756, dropped the
DebugFlags commit; that of 2026-11-30 changed no commit. The master of
2026-12-03 needed opm-simulators' "Give the early-bird type tag the disabled
tracer model" and that of 2026-12-04 "Default FlashRateVector's copy
constructor" (see the sections on each below); both went upstream as
OPM/opm-simulators#7784 and #7785, and the rebase of 2026-12-07 dropped them.
The move to DUNE 2.11.0 on 2026-12-06 added opm-common's "Compute the
saturation-pressure damping without a branch" (see "DUNE 2.11.0" below). The
master of 2026-12-09 split `SaturationPressure.hpp` into a trial solver, an
envelope tracer and a pressure search under `saturationpressure/`, where that
commit no longer applied - windows-weekly's rebase of the branch heads stopped
on it on 2026-12-10 - and the rebase of that day moved it to
`saturationpressure/StationaryTrial.hpp`; no other commit changed.

| repository (`windows` branch of GitPaean/...) | commits |
|---|---|
| opm-common | Portability and cross-platform fixes exposed by a Windows build · Pin LF line endings for Eclipse test data · Windows/MSVC enablement · Link MPI directly when the DUNE modules do not propagate it · Share the FCMacros.h fallback through opm-common · Compute the saturation-pressure damping without a branch |
| opm-grid | Enable Fortran only when a compiler exists, and fall back for FCMacros.h · Pin LF line endings for Eclipse test data |
| opm-simulators | Portability fixes and bugs exposed by a Windows build · Provide Windows equivalents for the POSIX interfaces used · Exempt the simulator from Windows power throttling · Pin LF line endings for Eclipse test data · Harden reservoir coupling slave spawning for process-manager launch contexts |
| opm-upscaling | Build on MSVC: Fortran only when a compiler exists, fall back for FCMacros.h · Pin LF line endings for the Eclipse test data |

`windows-minimal` as of 2026-12-07, on the OPM master of that day: opm-common
is that master itself; opm-grid and opm-upscaling carry "Enable Fortran only
when a compiler exists"; opm-simulators carries only "Provide Windows
equivalents for the POSIX interfaces used" (the `_WIN32` parts only:
`_isatty()` in `isTty()`, no `access()` check of the output directory, a PRT
header without the `uname()`/`sysconf()` lines and the user from `USERNAME`,
`<io.h>` in `Main.cpp`). A clean build from a prefix holding only DUNE, Zoltan
and the vcpkg libraries builds opm-common with its test_util programs,
opm-grid, flow and the 25 opm-upscaling tools, and runs SPE1 and Norne 4x1
(1648/1296/2496; 2492 linear iterations on the master of 2026-12-07) - clean
on the master of 2026-11-26, rebuilt on those of 2026-11-27, 2026-11-30 and
2026-12-07 (the last against its prefix's DUNE 2.10.0). The `windows` of
2026-11-30 passed the same runs
plus opm-common's EclIO, ERst, constants, msim_ACTIONX, hysteresis, opmflash,
ParseContextTests, ParseContext_EXIT1, MultisegmentWellTests and UDQTests and
opm-simulators' outputdir and tasklets_failure. On the master of 2026-12-04
`windows-minimal` needed the early-bird commit too, or flow did not build, and
flow_comp the FlashRateVector one; both are upstream since 2026-12-07.
flow_comp with DUNE 2.11.0 needs opm-common's saturation-pressure commit as
well, which only `windows` carries. The `windows` of 2026-12-04 builds
flow and flow_comp against MS-MPI and Intel MPI and runs SPE1 (32/22/18),
Norne 4x1 (1648/1296/2492: four linear iterations fewer than on the master of
2026-11-30) and opm-tests' 1D_COMP (serially and on 2 ranks). The `windows`
of 2026-12-07, built with DUNE 2.11.0 against MS-MPI (with OpenMP) and Intel
MPI, gives the same iteration counts, and restart and summary files of SPE1,
1D_COMP (serially, on 2 ranks, with tuning) and Norne (4x1; 2x2 with Intel
MPI) identical to those of the 2026-12-04 build (compareECL, tolerances 0 0).
The `windows` of 2026-12-10, built against MS-MPI with OpenMP (44 min at
`-Jobs 6`), gives the iteration counts of 2026-12-07 again, and restart and
summary files of SPE1 and Norne 4x1 identical to that build's. 1D_COMP's
differ at round-off only (3e-9 in the restart file, one float ulp in the
summary; serial against 2 ranks differs by 5.7e-9): upstream changed PTFlash,
the saturation-pressure solver and CompWell in between. The Intel MPI tree was
not rebuilt that day.

### VS 2026 and VS 2022 branches (since 2026-11-24)

`windows` and `windows-minimal` carry only what Visual Studio 2026 (MSVC
19.52, the compiler of the packages and of the nightly runners) needs.
Every compiler workaround on them was checked by building without it on
19.52, and the ones it compiles correctly went:

- opm-common "Keep the hysteresis snapshot loops out of line on MSVC" (both
  branches): 19.52 compiles the snapshot correctly; Norne 4x1 and serial ran
  with the same iteration counts without it. Only 19.51 miscompiled it (see
  the hysteresis section below).
- opm-common "Windows/MSVC enablement": the split of the raw string
  literals over 16380 characters in `MultisegmentWellTests.cpp` and
  `udq.data`. 19.52 takes them whole (19.44 does not, C2026).
- opm-simulators "Work around MSVC front-end limitations": moving
  `SatfuncConsistencyChecks`' `ViolationSample` out to `Detail::`. The C2079
  was the missing `<array>`, which upstream includes since 2026-11-22
  (OPM/opm-simulators#7720); 19.44 and 19.52 both compile the nested type
  with it.

The series as it was before, which VS 2022 (19.44) also builds with its
tests, is kept as `windows-2022` and `windows-minimal-2022`. With VS 2022,
`windows` still builds flow, but not opm-common's tests MultisegmentWellTests
and UDQTests. The master-2026-11-24 packages were built from the tips of the
`-2022` branches (the harness fetches a pinned commit by its id, so that
harness commit still builds them); master-2026-11-24.1 is the first package
built from the new `windows`.

Review vehicles: GitPaean/opm-common#7, opm-grid#2, opm-simulators#4,
opm-upscaling#1 - each `windows` against `master` in the fork; `master`
mirrors upstream, so they are not meant to be merged there.

Gone upstream, so no longer on the branches: opm-common's "Write the time
conversions with the C++20 <chrono> calendar types", merged in reworked form as
OPM/opm-common#5467 on 2026-10-13; opm-common's "Keep the dates before 1970
that MSVC's C runtime refuses" and opm-simulators' "Date the economic-limit
messages without fmt::gmtime()", superseded on 2026-10-14 by
OPM/opm-common#5342 and OPM/opm-simulators#7556, which keep OPM's times as
`<chrono>` time points (see "dates before 1970" below). The global MPI fixture
that opm-simulators' "Portability fixes" commit gave
`tests/test_networkpressure.cpp` went on 2026-11-08: OPM/opm-simulators#7656
(2026-11-06) initialises MPI in that test itself. On 2026-11-21
OPM/opm-grid#1104 took opm-grid's "Use unsigned rather than the POSIX uint
typedef in tests", the `std::size_t{1}` in `createThreadIterators` and, in
another form, the `getIndex` fix; OPM/opm-grid#1103 replaced the
`DefaultGeometryPolicy` fix. "Make cpgrid compile with MSVC" and "Index-based
chunk access" keep the rest (see the opm-grid sections below). On 2026-11-20
OPM/opm-common#5585 took opm-common's missing includes, the whole of "Add the
<stdexcept> that std::invalid_argument needs" among them. On 2026-11-22
OPM/opm-simulators#7720 took opm-simulators' missing includes. On 2026-11-23
OPM/opm-common#5589 took the `PiecewiseLinearTwoPhaseMaterialParams` forward
declaration, the `EclipseIO` scope in `test_msim_ACTIONX`, the
`test_EclipseIO_LGR` capture, the `isPower2` test literal and `WorkArea::org_path`
(removed), and made `FileDeck`'s input directory, `NNModel::loadModel()` and
`networkgraph`'s restart helpers take `std::filesystem::path`, so their
`.string()` calls went too. opm-common's "Portability and cross-platform fixes"
keeps the binary-mode Eclipse file I/O and the `rst_deck` fixes. Also on
2026-11-23, OPM/opm-simulators#7725 took the `std::filesystem` check of the
output directory, `std::this_thread::sleep_for` for `sleep()`/`usleep()`, the
unused POSIX includes in `parametersystem.cpp` and `writeNlddFile()`'s
`std::filesystem::path` parameter; #7726 took the `std::countr_zero` in
`PvsPrimaryVariables::lowestPresentPhaseIdx()` with its check for no phase
present; #7723 took the explicit exit-status check in `test_tasklets_failure`'s
POSIX branch. opm-simulators' "Portability fixes" now keeps
`tests/test_outputdir.cpp`, the `path::string()` conversions, the `DebugFlags`
renaming and the OpenMP index loops. "Provide Windows equivalents" keeps the
`_WIN32` parts: `isTty()` and the signal guards in `terminal.cpp`, the POSIX-only
writability check in `simulatorOutputDir()` and the `_spawnl` child in
`test_tasklets_failure`. OPM/opm-simulators#7722 adds the model tests only when
the examples are built. On 2026-11-24 OPM/opm-common#5597 took the
`if(MATH_LIBRARY)` guard in `FindSuiteSparse.cmake`, and #5596 took the
`<cstdlib>` in `ParseContext_EXIT1` and made its POSIX child leave with status
0 when `exit1()` does not exit; "Windows/MSVC enablement" keeps that test's
`_spawnl` child. The same day OPM/opm-simulators#7736 took the three items
"Work around MSVC front-end limitations" had for `parametersystem.hpp`,
`ConvergenceOutputConfiguration.cpp` and `DILU.hpp`: finding the
`Opm::Parameters::` qualifier in `getParamName()`, the `string_view::data()`
iterators and the `<` test in `DILU::parallelUpdate()`. Also on 2026-11-24
OPM/opm-common#5592 took the half of "Keep the hysteresis snapshot loops out of
line on MSVC" that has the cell parameters go through the capture and restore
helpers; the commit keeps the `__declspec(noinline)` on them. Also on 2026-11-24
OPM/opm-grid#1106 took the whole of opm-grid's "Index-based chunk access so
OpenMP loops build on MSVC", so the opm-grid series is down to three commits.

On 2026-11-25 and 2026-11-26 the generic PRs cut from these commits were
merged, and the rebase of 2026-11-27 dropped what they took.
OPM/opm-common#5607 copies the cJSON header with `configure_file()` and passes
`-Wno-shadow` only where `CXX_COMPAT_GCC` is set; #5608 converts rst_deck's
paths explicitly. "Windows/MSVC enablement" keeps `opm_add_test()`'s run-only
test rule, the Constants/iapws changes and the test fixes; "Portability and
cross-platform fixes" keeps the binary-mode Eclipse file I/O and rst_deck's
drive-letter and `same_mount()` fixes. OPM/opm-grid#1109 took the whole of
"Make cpgrid compile with MSVC". OPM/opm-simulators#7746 (`path::string()`)
and #7737 (index-based OpenMP loops) leave "Portability fixes" with
`tests/test_outputdir.cpp` only; #7748 took the whole of "Work around MSVC
front-end limitations"; #7745 (aligned `operator new`) and #7747
(`Opm::isTty()`, the signal guards) leave "Provide Windows equivalents" with
the `_WIN32` code. OPM/opm-upscaling#475 took "Disambiguate FieldMatrix
operator*= for MSVC". The DebugFlags renaming moved out of "Portability fixes"
into a neutrally worded commit of its own, which OPM/opm-simulators#7756 took
on 2026-11-27, so neither branch carries it any more: Boost.WinAPI, which
Boost.DateTime includes on Windows, defines `STRICT` as a macro, and the
preprocessor rewrites the enumerator even inside the `enum class`.

What still relies on this harness's `compat/include` shims: opm-common's
`examples/` and `test_util/` tools (`getopt.h`) and `EclipseGridTests.cpp`
(`unistd.h`); opm-upscaling's `examples/` and `benchmarks/` (`sys/utsname.h`,
`unistd.h`). The libraries, opm-grid and opm-simulators build without them.

## Global build flags (not a source patch)
Configured via `build-module.ps1` `CMAKE_CXX_FLAGS`:
`/permissive- /Zc:__cplusplus /Zc:preprocessor /bigobj /EHsc /wd4068 -D_USE_MATH_DEFINES`
- `/permissive-` — enable alternative tokens (`and`/`or`/`not`) DUNE/OPM use as keywords.
- `/Zc:__cplusplus` — report the real `__cplusplus` value.
- `/Zc:preprocessor` — conformant preprocessor.
- `/bigobj` — template-heavy TUs exceed the default object section cap.
- `-D_USE_MATH_DEFINES` — expose `M_PI` etc. from `<cmath>`.

## dune-grid
- `dune/grid/yaspgrid.hh` (building a YGridLevel): the insertion cursors were
  `std::array<...>::iterator`, then passed to `setBegin()`/`finalize()`, which
  take a raw pointer - the same type on libstdc++, a distinct class on MSVC.
  They are `.data()` pointers now. `patches/dune-grid-windows.patch`, for
  2.11.0, is this alone.
- DUNE 2.10.0 only (`patches/v2.10.0/dune-grid-windows.patch`, which also
  carries the change above):
  - `dune/grid/io/file/gmshreader.hh`: MSVC lacks POSIX `ftello`/`fseeko`/`off_t`.
    Added an `#if defined(_MSC_VER)` shim mapping them to `_ftelli64`/`_fseeki64`
    (off_t is already provided by MSVC `<sys/types.h>`, so not redefined).
    2.11.0's Gmsh reader no longer calls them.
  - yaspgrid's `size()` count loop (see "Full build" below); 2.11.0 uses
    `auto` there already.

## Build flags note
- Setting `CMAKE_CXX_FLAGS` overrides `CMAKE_CXX_FLAGS_INIT`, dropping CMake's
  default `/DWIN32 /D_WINDOWS`. Restored them in `build-module.ps1` because some
  vendored code (ResInsight LibCore `cvfAtomicCounter.h`) checks `#ifdef WIN32`.

## opm-common (master)
- `cmake/Modules/DownloadCjson.cmake`: `create_symlink` for the downloaded cJSON
  sources fails on Windows without admin/Developer Mode. Use `copy_directory` on
  `WIN32` instead so `<cjson/cJSON.h>` resolves.
- `opm/input/eclipse/Generator/KeywordGenerator.cpp`: `write_file()` took
  `const std::string& file` but callers pass `std::filesystem::path`. path→string
  is implicit only on POSIX (on Windows path→wstring), so changed the parameter
  to `const std::filesystem::path&` and use `.string()` internally.
- `opm/input/eclipse/Deck/FileDeck.cpp:181`: `input_directory` (std::string) was
  initialised directly from a `fs::path` result; added `.string()`. Replaced on
  2026-11-23 by OPM/opm-common#5589: `input_directory` is a
  `std::filesystem::path` now.
- `opm/input/eclipse/EclipseState/Grid/Fault.cpp`: added `#include <algorithm>`
  for `std::ranges::equal` (MSVC stdlib needs the explicit include).
- `opm/input/eclipse/Schedule/Well/NameOrder.cpp` and `PAvgCalculator.cpp`:
  added `#include <iterator>` for `std::back_inserter`. These includes are
  upstream since 2026-11-20 (OPM/opm-common#5585).
- `opm/material/fluidmatrixinteractions/PiecewiseLinearTwoPhaseMaterialParams.hpp`:
  forward-declaration of the class was at global scope while the class lives in
  `namespace Opm`; under MSVC `/permissive-` the namespace-qualified friend
  `Opm::gpuistl::make_view` couldn't match. Moved the forward declaration into
  `namespace Opm` and dropped its duplicate default template argument.
  Upstream since 2026-11-23 (OPM/opm-common#5589).
- `CMakeLists.txt`: guard the unconditional `set_source_files_properties(... -Wno-shadow)`
  on Python.cpp with `if(NOT MSVC)` (MSVC rejects `/Wno-shadow` as `D8021`).

## opm-common (master) — building library only (BUILD_EXAMPLES=OFF)
The optional CLI tools (examples/ and test_util/ via the additionals satellite)
have many `std::filesystem::path` -> `std::string` mismatches on Windows and need
POSIX `getopt.h`. We build them OFF via `-DBUILD_EXAMPLES=OFF`, which required
fixing latent CMake assumptions that the tool targets always exist:
- `CMakeLists.txt`: guard `target_sources(compareECL ...)` with `if(TARGET compareECL)`.
- `CMakeLists.txt`: guard `list(APPEND opm-common_EXTRA_TARGETS compareECL rst_deck)`
  with `if(TARGET compareECL AND TARGET rst_deck)`.
- `cmake/Modules/OpmLibMain.cmake`: gate the `additionals` satellite on `BUILD_EXAMPLES`.
A Windows `getopt.h` shim exists at `compat/include/getopt.h` (added to the include
path via build-module.ps1) for when the tools are eventually built. It has
`getopt_long()` as well since 2026-10-14: `networkgraph` takes
`--input-skip-mode` since upstream 1c844c02b (2026-09-29), and did not compile
on Windows without it.
`examples/wellgraph.cpp`: `.stem()` -> `.stem().string()`.
The tools' `.string()` calls are needed only where a path goes into a
`std::string`; on Windows a path converts implicitly to `std::wstring` only.
Upstream's EclIO readers (`ERst`, `EclFile`, `ESmry`, `ExtESmry`),
`EclIO::fileExists()` and `FileDeck::dump_stdout()` take
`std::filesystem::path` now, so on 2026-10-14 the series dropped its
`.string()` at the 7 calls into them, in `make_ext_smry`, `networkgraph`,
`arraylist`, `summary` and `rst_deck`. MSVC compiles all 7 without it.

## opm-grid (master)
- `CMakeLists.txt`: `project(opm-grid C CXX Fortran)` -> `project(opm-grid C CXX)`
  and gate the FortranCInterface `language_hook` on `CMAKE_Fortran_COMPILER`
  (MSVC has no Fortran compiler; FCMacros.h is provided via compat/, see below).
- `opm/grid/cpgrid/refinement/trilinear/GeometryRefinement.hpp`, where
  `Geometry<3,cdim>::refineCellifiedPatch` is defined since upstream moved it
  out of Geometry.hpp: `typename` added to dependent type
  `Geometry<3,cdim>::ctype`, and the hard-coded `cpgrid::Geometry<3,3>` of
  `refined_cells` -> dependent `cpgrid::Geometry<3,cdim>`.
- `opm/grid/cpgrid/DefaultGeometryPolicy.hpp`: **key fix** - forward-declare the
  partial specializations `Geometry<0,dim>`/`Geometry<2,dim>`/`Geometry<3,dim>`
  next to the primary. This header instantiates `Geometry<3,3>` before Geometry.hpp
  defines the specializations; without the forward declarations MSVC binds
  `Geometry<3,3>` to the empty *primary* template and caches it, after which the
  partial specialization is never selected (symptom: "volume/center/ctype is not a
  member of Dune::cpgrid::Geometry<3,3>", note points at the primary). GCC defers
  the instantiation so it is unaffected. Replaced on 2026-11-21 by
  OPM/opm-grid#1103, which defines the constructors - the code that creates the
  geometry containers - in `DefaultGeometryPolicy.cpp`, after Geometry.hpp, so
  the series no longer forward-declares the specializations or moves the
  `geomVector()` getters.
- `FCMacros.h`: opm-common `blas_lapack.h` needs Fortran name-mangling macros
  (only `FC_GLOBAL`). Provided hand-written at `compat/include/FCMacros.h`
  (gfortran/OpenBLAS ABI: lowercase + trailing underscore). C files need it too,
  so build-module.ps1 adds the compat include to BOTH CMAKE_CXX_FLAGS and CMAKE_C_FLAGS.
Result: `opmgrid.lib` + cmake config installed.

## opm-simulators (master) — configure stage
- vcpkg: installed `lapack` (in addition to openblas) so `find_package(LAPACK)`
  succeeds (opm-simulators requires BLAS+LAPACK).
- opm-common `cmake/Modules/FindSuiteSparse.cmake`: `MATH_LIBRARY` (`find_library(m)`)
  is NOTFOUND on MSVC (no separate libm) and was added unconditionally to the
  UMFPACK try_compile link line, failing configure. Only append it `if(MATH_LIBRARY)`.
  Upstream since 2026-11-24 (OPM/opm-common#5597).
- opm-common `cmake/Modules/OpmLibMain.cmake`: only call `${project}_tests_hook`
  when `BUILD_TESTING` is ON **on Windows** (`AND (BUILD_TESTING OR NOT WIN32)`,
  so other platforms keep the historical always-call behaviour). With testing
  off, opm-simulators' modelTests.cmake hook still registered tests that
  `add_dependencies(test-suite <example-target>)` on example targets that were
  never created -> configure error.
  (opm-simulators reads opm-common's CMake modules from the source tree.)
  Since 2026-11-23 opm-simulators itself includes modelTests.cmake only when
  `BUILD_EXAMPLES` is on (OPM/opm-simulators#7722).

## opm-simulators (master) — compile stage (flow_blackoil)
POSIX compatibility shims added under `compat/include/` (on the include path):
- `unistd.h` — wraps MSVC `<io.h>`/`<process.h>` (isatty/read/write/close/dup2/...),
  adds STDIN/OUT/ERR_FILENO and sleep()/usleep() (via Win32 Sleep). Covers the many
  files including opm-models `newtonmethod.hh`/`start.hh`/`simulatorutils.cpp`/etc.
- `sys/ioctl.h` — intentionally empty (no TIOCGWINSZ) so terminal-width code falls
  back to its default branch.
- `sys/utsname.h` — struct utsname + uname() filled from COMPUTERNAME / PROCESSOR_ARCHITECTURE.

Source fixes:
- opm-simulators `opm/models/utils/alignedallocator.hh`: `posix_memalign`/`free`
  -> `_aligned_malloc`/`_aligned_free` (+`<malloc.h>`) under `_MSC_VER`.
- opm-grid `opm/grid/utility/createThreadIterators.hpp`: `std::max(.., 1ul)` ->
  `std::max(.., std::size_t{1})` (LLP64: `unsigned long` is 32-bit on Windows, so
  the two std::max args had different types). Upstream since 2026-11-21
  (OPM/opm-grid#1104).
More compat shims: `compat/include/sys/stat.h` not needed (S_ISDIR defined inline).
Additional source fixes:
- Missing includes: `<numeric>` in RegionPhasePVAverage.cpp, GasLiftStage2.cpp,
  WellInterfaceFluidSystem.cpp; `<stdexcept>` in KeywordValidation.hpp. All
  upstream by 2026-11-22, the last through OPM/opm-simulators#7720.
- `simulatorutils.cpp`: define `S_ISDIR` for MSVC (`(mode & _S_IFMT) == _S_IFDIR`).
  Superseded by `std::filesystem::status()`, upstream since 2026-11-23
  (OPM/opm-simulators#7725).
- `terminal.cpp`: guard `{SIGKILL,...}` map entry with `#ifdef SIGKILL`.
- `Banners.cpp`: replace `sysconf(_SC_PHYS_PAGES)` with `GlobalMemoryStatusEx`
  on `_WIN32` (include <windows.h> with WIN32_LEAN_AND_MEAN+NOMINMAX).
- `NonlinearSystemBlackOilReservoir.hpp`: renamed the `enum class DebugFlags`
  enumerators `STRICT/RELAXED/TUNINGDP` -> `Strict/Relaxed/TuningDP`
  (windows.h leaks `#define STRICT 1` -> "1 = 0"; renaming sidesteps the macro
  without any `#undef`). Boost.WinAPI's `basic_types.hpp`, which Boost.DateTime
  includes, has the same `#define`. Upstream since 2026-11-27
  (OPM/opm-simulators#7756).
- path->string: `SimulatorSerializer.cpp` (loadFile_ = path.string()),
  `ParallelFileMerger.cpp` (.native() -> .string(), native() is wstring on Win).
- `ConvergenceOutputConfiguration.cpp`: construct vector<string> from the
  cregex_token_iterator range explicitly (braced {first,last} was read as an
  initializer_list).
- `SatfuncConsistencyChecks.hpp/.cpp`: moved nested `ViolationSample` out to
  `Detail::SatfuncConsistencyViolationSample<Scalar>` (MSVC C2079: nested type
  used as std::array element of the same class template treated as incomplete).
  Off `windows` since 2026-11-24, kept on `windows-2022`: the C2079 came from
  the missing `<array>` (next batch), not from the nesting.
- `GenericOutputBlackoilModule.cpp`: moved local `enum class EntryPhaseType` out
  of `doAllocBuffers` to namespace scope (MSVC treated the function-local enum as
  a distinct type per template instantiation, breaking the default member init).

Batch 3/4 (down to last files):
- `compat/include/unistd.h`: add POSIX access() mode bits F_OK/R_OK/W_OK/X_OK.
- `terminal.cpp`: guard `SIGHUP`/`SIGPIPE` signal() calls with `#ifdef` (absent on Windows).
- `Banners.cpp`: `getlogin()` -> `getenv("USERNAME")` on `_WIN32`.
- `SatfuncConsistencyChecks.hpp`: `ViolationCollection` stays a `std::array`
  (with an explicit `<array>` include, upstream since 2026-11-22 through
  OPM/opm-simulators#7720). With that include MSVC compiles the nested
  element type, so the move to `Detail::` (previous item) is not needed.
- `vtkmultiwriter.hh`: `fullPath.filename()` -> `.filename().string()`.
- `ConvergenceOutputConfiguration.cpp`: pass `options.data()`/`data()+size()`
  (const char*) to cregex_token_iterator — MSVC's string_view::begin() is a
  checked-iterator class, not const char*. Upstream since 2026-11-24
  (OPM/opm-simulators#7736).

## opm-simulators (master) — runtime fix (parameter names)
flow_blackoil.exe built & linked but aborted at runtime: every CLI parameter
name was mangled (e.g. `--ecl-deck-file-name` shown as `-eters::-ecl-deck-file-name`),
so the deck and all options were rejected as "unknown parameters".
- Root cause: `opm/models/utils/parametersystem.hpp` `getParamName()` did
  `paramName.replace(0, strlen("Opm::Parameters::"), "")`, assuming the
  Dune::className string *starts* with "Opm::Parameters::". On MSVC the string is
  "struct Opm::Parameters::Xxx" (leading "struct "/"class "), so a fixed 17-char
  erase from position 0 cut "struct Opm::Para", leaving "eters::Xxx".
- Fix: `find("Opm::Parameters::")` and erase up to past it (handles the prefix).
  This corrects ALL parameter names on MSVC. Upstream since 2026-11-24
  (OPM/opm-simulators#7736).

## opm-simulators — Windows power-throttling ("EcoQoS") opt-out
Windows 11 clocks **background** processes down on modern laptops; the same
serial Norne binary measured 297 s launched from a foreground GUI vs 579 s
from a hidden shell (identical iteration counts — pure scheduling). MPI ranks
are spawned by the smpd service, so they always count as background.
- Fix: `opm/simulators/flow/Main.cpp` — on `_WIN32`, `Main::initMPI()` calls
  `SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, ...)`
  with `PROCESS_POWER_THROTTLING_EXECUTION_SPEED` cleared, i.e. "never
  throttle this process". Process *priority* is deliberately left untouched.
  Recovers the background penalty (579 -> ~357 s); the remaining gap to
  297 s is a foreground-only boost the OS grants the focused window.
  See BUILD_WINDOWS.md §9 for the measurements.

## opm-common — MSVC 19.51 miscompiles the hysteresis snapshot (VS 2026)
The `windows-latest` runners build with MSVC 19.51 (Build Tools 14.51); this
harness's VS 2022 has 19.44, which compiles the same code correctly.
- `opm/material/fluidmatrixinteractions/EclMaterialLawManager.hpp`: 19.51
  compiled `Manager::captureBeginTimeStepState()` so that its three-phase path
  returned without restoring the caller's `rbx` and `rsi`, and without taking
  the directional snapshot. The caller,
  `FlowProblemBlackoil::captureBeginTimeStepState_()`, then went on with the
  cell count where its `this` had been, and every rank of Norne died at the
  first time step. The snapshot only runs since OPM/opm-simulators#7495 turned
  the state rollback on by default, which is when the weekly build started
  failing (GitPaean/opm_flow_windows#7).
- Fix: the cell-parameter loops in capture and restore were copies of the
  directional helpers, so both now call those helpers, renamed
  `captureHysteresisState_()` / `restoreHysteresisState_()` and kept out of line
  on MSVC with `__declspec(noinline)`. No behavioural change on any compiler.
  Re-ported on 2026-10-12 onto upstream's compact rollback storage (OPM/opm-common
  a9c14b9f0, "Reduce size of hysteresis rollback storage"). Keep it until a
  fixed MSVC reaches the runners.
  Since 2026-11-24 the sharing of the helpers, with their renaming, is upstream
  (OPM/opm-common#5592); the commit now only keeps the two helpers out of line
  on MSVC.
- Off `windows` and `windows-minimal` since 2026-11-24, kept on the `-2022`
  branches: MSVC 19.52, which the nightly runners have (19.52.37029 on
  2026-11-24), compiles the snapshot correctly. flow built without the `noinline` ran Norne 4x1
  (1648/1296/2496) and serial cleanly. 19.44 never needed it.

## opm-common, opm-simulators — dates before 1970 (MSVC's `difftime`, `gmtime_s`)
Found 2026-10-13: the Windows build ran SPE10 (opm-tests `spe10/`, `START 1 JAN
1967`) from 1970-01-01, every date three years late, in the summary's
`STARTDAT` too. Present in every Windows package up to master-2026-10-12.
- MSVC's `std::difftime()` returns 0 (and sets `errno` to `EINVAL`) when either
  argument is negative; glibc's just subtracts. `TimeService::from_time_t()`
  went through it, so every `time_t` before 1970 became the epoch. A `DATES`
  entry before 1970 was then taken as not later than the step before it. The
  other `difftime()` calls (ActionX's wait between runs, the WTEST close time
  from a restart, the restart start-time drift) had the same blind spot. All
  now subtract: OPM already takes `time_t` as seconds in `to_time_t()`.
- `fmt::gmtime()` calls `gmtime_s()` on MSVC, which takes only 1969-12-31
  12:00:00 to 3001-01-19 21:59:59 UTC (measured; documented as 1970 to 3000),
  and fmt then throws `time_t value out of range` - which is where that
  `DATES` error ended. `Schedule::formatDate()` formats every schedule log date
  this way since OPM/opm-common#5463 (2026-10-13), so on that master a deck
  starting in 3010 stopped at the parse, where master-2026-10-12 ran it. These
  calls, and opm-simulators' economic-limit (WECON/CECON/GECON) message, now
  format the `std::tm` of the new `Opm::asTm(TimeStampUTC)`, which works on
  the `<chrono>` calendar types as `TimeStampUTC` does.
- Upstream since 2026-10-14, and so off the branches: OPM/opm-common#5342
  carries OPM's times as `<chrono>` time points instead of `time_t`, drops the
  `difftime()` and `fmt::gmtime()` calls and formats dates through its own
  `asTm()`; OPM/opm-simulators#7556 moves the economic-limit message onto it.

## opm-simulators — the early-bird type tag and the TPFA-only tracer model
- Since 2026-12-01 ("Element-context-free tracer model", 73081763c) `TracerModel`
  assembles from the `TpfaLinearizer`'s `getNeighborInfo()`, `getVelocityInfo()`
  and `getBoundaryInfo()`; type tags with the element-context `FvBaseLinearizer`
  get `DisabledTracerModel` instead. `FlowEarlyBird` in `Main.hpp`, which only
  parses parameters, kept `TracerModel`.
- MSVC instantiates a class template's virtual member functions along with the
  class. `Main::initialize_` names `FlowProblemBlackoil<FlowEarlyBird>` for its
  static members, so the virtual `FlowProblem::endTimeStep()` pulled in
  `TracerModel::assembleTracerEquations_()` against `FvBaseLinearizer`: C2039
  `getNeighborInfo` / `getBoundaryInfo` in `flow_blackoil.cpp` and `Main.cpp`.
  GCC instantiates them only where the vtable is emitted, which the early bird
  never needs; made to instantiate `FlowProblem<FlowEarlyBird>::endTimeStep()`
  explicitly, it gives the same error.
- Fix ("Give the early-bird type tag the disabled tracer model"):
  `TracerModel<TypeTag, TTag::FlowEarlyBird>` is `DisabledTracerModel<TypeTag>`.
- Upstream since 2026-12-07 (OPM/opm-simulators#7784); the rebase of that day
  dropped the commit.

## opm-simulators — FlashRateVector's copy constructor (2026-12-04)
- `flow_comp`'s `main()` sets its parameters up with `FlowCompProblem<0, true>`,
  which has one equation. There `FlashRateVector`'s hand-written copy
  constructor's `ParentType(value)` takes `Dune::FieldVector<K, 1>`'s
  constructor from any `T` that `K` can be made from - an exact match, which
  beats the derived-to-base copy - and `DenseAd::Evaluation` claims to be
  constructible from anything, so on the master of 2026-12-04 `flow_comp.cpp`
  ended in C2440. As with the early bird, MSVC compiles the copy because it
  instantiates the problem's virtual members along with the class; GCC never
  compiles it for that type tag.
- Fix ("Default FlashRateVector's copy constructor"): the copy constructor is
  defaulted, as `NcpRateVector`'s and the boundary rate vectors' already are.
- DUNE 2.11.0 has no `FieldVector<K, 1>` specialization; its constructor from
  a scalar takes number types only, so there the hand-written copy compiles.
- Upstream since 2026-12-07 as OPM/opm-simulators#7785, which defaults
  `ImmiscibleRateVector`'s and `RichardsRateVector`'s copies too; the rebase
  of that day dropped the commit.

## DUNE 2.11.0 (2026-12-06)
The harness builds DUNE 2.11.0; `-DuneVersion v2.10.0` still builds 2.10.0.
- dune-common: `patches/dune-common-windows.patch` applies to both releases
  unchanged and is still needed (MPI 3.0 gate, MPI-3 complex types,
  `PoolAllocator::max_size()`).
- dune-grid: only the yaspgrid cursor change is left (see "dune-grid" above).
- `build-all.ps1` takes a release's own patch from `patches/<tag>/` where it
  has one, and moves an existing checkout to `-DuneVersion` after taking its
  previous release's patch back out - git does not move a checkout whose
  patched files differ in the release it moves to.
- A DUNE checkout cloned before `build-all.ps1` passed `core.autocrlf=false` has
  CRLF files, which the LF patches do not match as they are (found moving this
  machine's own 2.10.0 checkouts, 2026-12-07). `build-all.ps1` runs `git apply`
  with `core.autocrlf=input`, which reads CRLF as LF and writes LF, and checks
  the files a patch touched out anew after taking it out: the index still holds
  their CRLF sizes, and git takes a file whose size changed for modified
  without reading it. Tested on LF and CRLF clones, 2.10.0 to 2.11.0 and back.
- opm-common `opm/material/constraintsolvers/SaturationPressure.hpp` (since
  the master of 2026-12-09, `saturationpressure/StationaryTrial.hpp`): 2.11 made
  `DenseVector::infinity_norm()` constexpr. `flow_comp`'s `main()` sets its
  parameters up through `FlowCompProblem<0, true>`, whose
  `readEquilInitialCondition_()` instantiates the saturation-pressure solver
  for zero components; there the Newton step is a `FieldVector<double, 0>`,
  its norm folds to the constant 0, and MSVC rejects `Scalar{2} / stepNorm` in
  the branch that never runs (C2124, divide or mod by zero).
- Fix ("Compute the saturation-pressure damping without a branch"): the
  damping is `std::min(Scalar{1}, Scalar{2} / std::max(stepNorm, Scalar{2}))`,
  the same factor as before for every step norm, zero and NaN included.
- Checked with `build-all.ps1 -Mpi -OpenMP -SimTarget flow,flow_comp` from
  scratch in a new root (54 min at `-Jobs 6`): SPE1, opm-tests' 1D_COMP
  (serially, on 2 ranks, with tuning on 2 threads) and Norne 4x1 give the
  iteration counts of the 2.10.0 build, and restart and summary files that
  compareECL finds identical at tolerances 0 0; Norne 4x1 takes the same
  time (199 s against 200 s). `build-intelmpi.ps1 -SimTarget flow,flow_comp`
  then built the Intel MPI tree in that root (52 min): SPE1, 1D_COMP and
  Norne on 2 ranks of 2 threads give the counts of the 2.10.0 Intel MPI
  build and identical restart and summary files (Norne 232 s against 226 s).
- The master of 2026-12-09 split `SaturationPressure.hpp`; the damping line,
  unchanged, is now in `StationaryTrial::dampedNewtonStep_()`, which the solver
  still goes through. The commit no longer applied, so windows-weekly's rebase
  of the branch heads stopped on it on 2026-12-10 (harness issue #12), and the
  rebase of that day moved it there. Whether `flow_comp` still needs it was not
  tried.

## MPI support — MS-MPI on Windows  (RESOLVED — see "Zoltan for Windows" + "MPI RESULT" below)
MS-MPI installed; DUNE (all 4) + opm-common build with MPI. opm-grid couples MPI
=> Zoltan, and Zoltan is not in vcpkg — resolved by building the Zoltan package
from a Trilinos clone against MS-MPI (see below), not by decoupling.

MPI builds use separate `build-mpi/` + `install-mpi/` trees (build-module.ps1 -Mpi).
Patches made so far:
- dune-common `cmake/modules/DuneCommonMacros.cmake`: `find_package(MPI 3.0 ...)`
  -> `find_package(MPI ...)`. CMake detects MS-MPI as v2.0, so the 3.0 gate
  rejected it. (MS-MPI implements most MPI-3 features but is labelled 2.0.)
- dune-common `dune/common/parallel/mpitraits.hh`: guard the
  `MPI_CXX_{DOUBLE,LONG_DOUBLE,FLOAT}_COMPLEX` traits with
  `#ifdef MPI_CXX_DOUBLE_COMPLEX` (these MPI-3 datatypes are absent in MS-MPI).
- opm-common `cmake/Modules/UseMPI.cmake`: new option `OPM_LINK_MPI_DIRECTLY`
  (default ON on Windows, OFF elsewhere, overridable). When ON and the target
  does not already get MPI transitively, `mpi_checks()` runs
  `find_package(MPI COMPONENTS C)` and links `MPI::MPI_C` directly. A consumer
  of the installed package must therefore have enabled C - which the
  OpenMP-enabled package this harness builds already demands through
  `OpenMP::OpenMP_C` in the same exported interface (upstream's
  `UseOpenMP.cmake`), so a CXX-only project could not consume it before this
  either (`probes/cxx-consumer/` shows both). The exported `c_std_11` compile
  feature is not such a requirement on its own. Needed
  because DUNE does not export MPI on its installed targets (MPI lives only in
  DUNE build-time ALL_PKG_FLAGS) and this build consumes installed modules
  rather than using dunecontrol. This makes mpi_checks() define HAVE_MPI=1 for
  every OPM module (parallel EclipseState etc.); no per-module CMake hack.
  Not needed with the OPM master of 2026-11-26: since 2026-03 opm-grid and
  opm-simulators link `MPI::MPI_C`/`MPI::MPI_CXX` themselves when MPI is found,
  so upstream's mpi_checks() gives them HAVE_MPI=1 (opm-common uses none).
  `windows-minimal` goes without the option since 2026-11-26 (Norne 4x1
  unchanged); `windows` still carries it.

Why Zoltan is required: opm-grid `GraphOfGridWrappers.{hpp,cpp}`,
`ZoltanGraphFunctions`, etc. reference Zoltan types (ZOLTAN_ID_PTR, ZOLTAN_FATAL)
under `#if HAVE_MPI` with no `HAVE_ZOLTAN` guard, and opm-grid's CMake hard-requires
Zoltan when MPI is on (REQUIRE_ZOLTAN). Rather than decouple MPI from Zoltan
(guarding with HAVE_ZOLTAN + using (Par)METIS — a large source change), we build
Zoltan itself for Windows (next section).

## Zoltan for Windows (built via Trilinos, against MS-MPI)
Zoltan is required by opm-grid when MPI is on. It is not in vcpkg. Built the
Zoltan package only from a shallow Trilinos clone (deps/Trilinos), installed to
install-mpi (zoltan.h + zoltan.lib). Key configure args:
  -DTrilinos_ENABLE_ALL_PACKAGES=OFF -DTrilinos_ENABLE_Zoltan=ON
  -DTrilinos_ENABLE_Fortran=OFF -DZoltan_ENABLE_TESTS=OFF
  -DTPL_ENABLE_MPI=ON -DMPI_USE_COMPILER_WRAPPERS=OFF
  -DTPL_MPI_INCLUDE_DIRS="$MSMPI_INC" -DTPL_MPI_LIBRARIES="$MSMPI_LIB64\msmpi.lib"
  -DTPL_ENABLE_DLlib=OFF -DTPL_ENABLE_Pthread=OFF   (no libdl/pthread on Windows)
Zoltan's built-in PHG partitioner (what OPM uses) needs no external TPLs.
Zoltan's C code compiled cleanly with MSVC + MS-MPI (no source patches).
opm's FindZOLTAN finds it in install-mpi (accepts lib name "zoltan").

## opm-grid (MPI build) source fix
- `opm/grid/cpgrid/CpGridData.cpp` getIndex(T): MSVC's std::array<int,N> iterator
  is a wrapper class (not raw const int* as in libstdc++), so the template
  overload was chosen and `i->index()` failed. Added `if constexpr
  (is_integral pointee) return *i; else return i->index();`. Replaced on
  2026-11-21 by OPM/opm-grid#1104: `getIndex` is overloaded on the table entry
  (`int`, `EntityRep<1>`) and called on `*f`, so the iterator type no longer
  matters.

## opm-simulators (MPI build) source fix
- `opm/simulators/flow/rescoup/ReservoirCouplingSpawnSlaves.{cpp,hpp}`:
  getSlaveArgv_ took `const std::filesystem::path& data_file` and did
  `const_cast<char*>(data_file.c_str())`, but path::c_str() is `wchar_t*` on
  Windows while the argv array is `char*`. Changed the parameter to
  `const std::string&` and the caller passes `full_path.string()` (kept alive
  through MPI_Comm_spawn). Cross-platform.

## MPI RESULT
flow_blackoil.exe (MPI) at build-mpi/opm-simulators/bin/ runs in TRUE PARALLEL on
native Windows: `mpiexec -n 2 flow_blackoil SPE1.DATA` -> "Using 2 MPI processes",
"ZOLTAN Load balancing method = 9 (GRAPH)", grid split rank0=153 / rank1=147 owned
cells, 123 timesteps, exit 0, full ECLIPSE output. Links msmpi.dll; Zoltan static.

## Full build — all flow variants (serial, GPU off)
Building the default `all` target produced **all 39 production flow_* variants**
(incl. the `flow` omnibus). Only the experimental compositional solvers
(flowexperimental/comp/*) and a couple of examples (lens_*) failed. Fixes for those:

- dune-grid `dune/grid/yaspgrid.hh` (size() count loop): `std::array<...>::iterator`
  typedef -> `auto`. dataBegin()/dataEnd() return raw pointers, which are the
  array iterator on libstdc++ but a distinct wrapper class on MSVC. (DUNE
  2.10.0 only: 2.11.0 has `auto` there.)
- opm-common `opm/material/Constants.hpp`: `kb = R/Na` and
  `hRed = h/(2*std::numbers::pi_v<Scalar>)` fail when Scalar is the compositional
  autodiff type (its arithmetic isn't constexpr, and `pi_v<Scalar>` instantiates
  the ill-formed primary template). Compute both in `double` and cast to Scalar.

(Parallel jobs default to 4 — OPM's template-heavy TUs are RAM-hungry — but both
`build-all.ps1` and `build-module.ps1` take `-Jobs N`; a ≥ 32 GB machine handles
`-Jobs 6`–`8` comfortably.)

## Configure options used for opm-common (MSVC)
`-DWITH_NATIVE=OFF` (drop `-mtune=native`). OpenMP is off by default
(`-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE`); enable it with `build-all.ps1 -OpenMP`
(see below). Result: `opmi.exe` parses SPE1CASE1.DATA end-to-end (exit 0).

## OpenMP support (build-all.ps1 -OpenMP)  (RESOLVED)
MSVC's default `/openmp` is OpenMP 2.0 and rejects OPM's unsigned/`size_t`
parallel-for counters (C3016); OPM's `ElementChunks` idiom also uses OpenMP-5.0
range-based-for after `#pragma omp parallel for`, which MSVC does not support at
all. Enabled via MSVC's **`/openmp:llvm`** (OpenMP 3.1+) plus source changes:
- opm-grid `ElementChunks.hpp`: added a random-access `operator[]`. Upstream since
  2026-11-24 (OPM/opm-grid#1106), with the docs, `griditer` and
  `test_elementchunks` switched to the index-based loop.
- opm-simulators (FIBlackoilModel, TracerModel, FacePropertiesTPSA_impl,
  Transmissibility_impl, getQuasiImpesWeights, tpsamodel) + opm-grid griditer
  example: converted the range-based `omp parallel for` loops to index-based
  (`for (size_t ci=0; ci<chunks.size(); ++ci) { auto chunk = chunks[ci]; ... }`).
  The opm-simulators loops are proposed upstream as OPM/opm-simulators#7737.
- opm-simulators `DILU.hpp`: MSVC C1001 ICE on `row != A_.N()` under omp; hoist
  the bound and use `<`. Upstream since 2026-11-24 (OPM/opm-simulators#7736).
All index-based/`operator[]` forms are equivalent on GCC (Linux-safe).
`find_package(OpenMP)` is pre-seeded to `/openmp:llvm` + libomp in build-module.ps1.
Runtime dep: `libomp140.x86_64.dll` (ships with MSVC). Threads via
`--threads-per-process=N`; composes with MPI for hybrid runs. VERIFIED:
`flow_blackoil` runs serial-threaded and `mpiexec -n 2 ... --threads-per-process=3`
("Using 2 MPI processes with 3 OMP threads on each").

## opm-upscaling (master) — MSVC build (build-all.ps1 -Upscaling)
Builds the opmupscaling library plus the upscale_* / cpchop tools, which live in
examples/ (so this uses BUILD_EXAMPLES=ON). Depends only on opm-common + opm-grid
+ DUNE (not opm-simulators). Fixes:
- `CMakeLists.txt`: `project(opm-upscaling C CXX Fortran)` made host-conditional
  (`C CXX` on a Windows host) and the FortranCInterface language_hook gated on
  `CMAKE_Fortran_COMPILER`. Unlike opm-grid (whose FCMacros.h is never included),
  opm-upscaling's `blas_lapack.hpp` hard-requires `<FCMacros.h>`, so without a
  Fortran compiler the hook now writes a fallback FCMacros.h (lowercase +
  trailing underscore, the gfortran/OpenBLAS ABI) into the build dir — the
  module builds standalone, without relying on the harness compat shim. (The
  compat `FCMacros.h` is still needed for opm-common's `blas_lapack.h`.)
- `opm/porsol/mimetic/IncompFlowSolverHybrid.hpp`: `S_[0][0] *= 2` on a
  `Dune::FieldMatrix<double,1,1>` is an MSVC C2666 overload ambiguity (int vs the
  scalar/matrix operator*=); use a double literal `*= 2.0` (4 solver-variant sites).
- compat `unistd.h`: added a `gethostname()` shim (MSVC only provides it via
  winsock); upscale_elasticity.cpp uses it for a log banner.
Result: opmupscaling.lib + 25 tools build clean (serial / MPI / OpenMP / hybrid).
Optional deps cJSON / QuadMath / PTScotch are not required. **boost-iostreams IS
required** (it is in `build-all.ps1`'s vcpkg list): `CMakeLists_files.cmake` adds
`benchmarks/upscale_relperm_benchmark.cpp` to the build whenever
`Boost_VERSION VERSION_GREATER 1.66`, *without* the `TARGET Boost::iostreams`
guard that `CMakeLists.txt` uses for the target itself — so without the package
the build fails on a missing `boost/iostreams/copy.hpp` rather than skipping the
benchmark. (Upstream inconsistency; worth reporting. Note `-SkipDeps` on an older
vcpkg tree will reproduce this.)

## dune-common PoolAllocator::max_size() — AMG/CPR crash at runtime (MSVC STL)
Symptom: any AMG-based linear solver (`amg`, `cpr`, `cprw` — flow's default)
aborts on the very first solve with
`Error rethrown as CriticalError at [...ISTLSolver.hpp:391]` /
`Original error: map/set too long`, serial and MPI alike (reproduced on Norne).
One-level solvers (`ilu0`, `dilu`) are unaffected. The "faulty linear solver
JSON" hint printed with it is a red herring (generic catch-site text).

Root cause: `dune/common/poolallocator.hh` had a placeholder
`max_size() const { return 1; }` (comment: "Not correctly implemented, yet!").
MSVC's `std::_Tree` (std::set/std::map) checks `size() == allocator max_size()`
on *every* insert and throws `length_error("map/set too long")` when equal —
so the second insert into any PoolAllocator-backed set throws. libstdc++ never
performs this per-insert check, which is why Linux builds are unaffected.
dune-istl's AMG aggregation (`paamg/aggregates.hh`) uses
`std::set<Vertex,std::less<Vertex>,PoolAllocator<Vertex,100>>`, so every AMG
hierarchy build died immediately.

Fix (in `patches/dune-common-windows.patch`, applies to serial + MPI):
`max_size()` now returns `std::numeric_limits<std::size_t>::max() / sizeof(T)`
— the standard meaning (largest request), matching repeated single-node
allocations by node-based containers. Upstream-relevant for any MSVC user of
dune-istl AMG. VERIFIED: Norne (`NORNE_ATW2013.DATA`) runs with the default
`cprw` solver, serial and `mpiexec -n 4 ... --threads-per-process=2`.

## Unit-test suite on Windows — findings from running full ctest (all 4 modules)
Prereq: sources must be checked out **byte-exact** — git-for-Windows' default
`core.autocrlf=true` injects `\r` into the formatted Eclipse test data
(e.g. `tests/ECLFILE.FINIT`), whose fixed-format readers then reject it
(EclIO / EclipseGridTests failures). `build-all.ps1` now clones everything
with `-c core.autocrlf=false`; existing clones can be repaired with
`git -C src\<mod> config core.autocrlf false` + re-checkout of `tests/`.

Source fixes committed on the `windows` branches:
- opm-common `Parser.cpp`: absolute-path test was `dataFileName[0] == '/'`
  (never true for `C:/...`), so absolute deck paths were relativized by the
  `proximate()` branch → cwd-relative IOConfig output dirs (EclipseStateTests).
  Now `std::filesystem::path::is_absolute()`.
- opm-common `TimeService.cpp`: `*std::gmtime(&t)` without a null check; the
  Windows CRT returns nullptr past year ~3000 (test_timer's deck reaches ~7014)
  → access violation. Both conversions (`portable_timegm`, and the new
  `portable_gmtime` that replaces `std::gmtime`) are now written on the C++20
  `<chrono>` calendar types, as upstream's reviewer asked for on
  OPM/opm-common#5271; accepted years are `std::chrono::year`'s ±32767.
  Upstream since OPM/opm-common#5467 (2026-10-13).
- opm-simulators `test_outputdir.cpp`: fixture removed its own cwd while
  OpmLog held files in it open → throw in noexcept dtor → 0xC0000409.
  chdir out + drop log backends + non-throwing remove_all.

Remaining, not code bugs:
- ~85 tests are shell-script driven (`run-vtu-test.sh`, `run-compareUpscaling.sh`)
  and cannot run under Windows ctest (needs a bash launcher upstream).
- Windows "Smart App Control" (if enforced) blocks freshly built unsigned test
  exes with BAD_COMMAND; it has no exclusion mechanism — disable it on build
  machines (Windows Security > App & browser control), or accept blocked tests.

## A second, smaller series: the `windows_clang` branches
The four forks also carry `windows_clang`: the same port built with clang-cl
rather than MSVC, together with moving what the harness can supply out of the
repositories. Measured from the same base, 104 files and 1571 added lines
become 83 and 1138, and 19 commits become 9. Two thirds of that reduction
needs no compiler change at all - the line-ending files, the FCMacros
fallbacks, the reservoir-coupling hardening, a smaller MPI change - and could
be applied to the MSVC branch as it stands. The remaining third is what clang
buys, chiefly the index-based chunk access, since MSVC's
`/openmp:llvm` is OpenMP 2.0 and cannot take a range-based `for` in a parallel
region while clang-cl compiles OpenMP 5.0 - plus a handful of front-end
workarounds. What stays is everything the *platform* needs, and everything
that comes from Microsoft's standard library, which clang-cl uses too.

Three things clang adds rather than removes: `<windows.h>` included inside a
namespace in a vendored ResInsight file (MSVC accepts it, clang does not - now
fixed on both branches); a clang-cl crash on `FlowGenericProblem.cpp` whenever
OpenMP is on, worked around per-file; and OPM's AVX2 probe, which clang passes
and MSVC fails, pulling in `bslv.c` and its `aligned_alloc()` that the
Microsoft CRT lacks (disabled in `build-clang.ps1` for now).

Build it with `build-clang.ps1`; the full comparison, with the numbers and
what was and was not verified, is in
`src/review-windows-20260903/SMALLER-BRANCHES.md`. The MSVC `windows`
branches remain the ones the packages are built from.

## Reservoir coupling (MPI_Comm_spawn) under MS-MPI: untested, not unsupported
An earlier version of this section said MS-MPI lacks MPI dynamic process
management. That is not so: MS-MPI 10.1 documents `MPI_Comm_spawn`, and a
parent/child probe (`probes/mpi-spawn.c`) started with
`mpiexec -n 1` spawns its child, which reaches `MPI_Init`, and both finalize
cleanly. What the spawn needs is the launch context: `MPI_Comm_spawn` is
carried out by the MPI process manager, so the master must itself have been
started through `mpiexec` (a program started directly has no process manager
and the spawn fails), and the command must be reachable from that manager.
The spawn-failure message in `ReservoirCouplingSpawnSlaves.cpp` reports the
MPI error string and that context. A complete coupled master/slave run (a
master deck with the `SLAVES` keyword) has not been exercised on Windows under
either MS-MPI or Intel MPI; until it has, reservoir coupling is untested here,
not known to work and not known to fail.
