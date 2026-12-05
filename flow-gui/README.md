# flow-gui

A cross-platform (Windows / Linux / macOS) **Qt 6** graphical workbench for
[OPM Flow](https://opm-project.org): run and monitor simulations, plot summary
results, animate them in 3D, and edit decks — all in one window.

| Run queue | Results & case comparison |
|---|---|
| ![Run tab](../docs/screenshots/run-tab.png) | ![Results tab](../docs/screenshots/results-compare.png) |
| **3D viewer** | **Deck editor** |
| ![3D View](../docs/screenshots/viewer-3d.png) | ![Deck editor](../docs/screenshots/deck-editor.png) |

## Features
- **Projects** — the *Project* menu saves/loads a `.opmproj` file (readable
  JSON) holding the whole working setup, so a study is one *Open* away
  (Ctrl+O/Ctrl+S; missing decks/cases are skipped with a note in the log):
  - the **deck queue**, including where each finished job wrote and how it
    ended, so *Open folder* and *View PRT* still reach its output;
  - the **run options** — MPI ranks / OMP threads, output policy and
    directory, TUNING, extra simulator arguments, the simulator choice;
  - the **Summary Plots** tab — the cases with their checked state and which
    one is active, the category/type/item/wildcard filters, what each subplot
    shows, and how it is drawn (subplot layout, legend placement including a
    dragged one, line width, marker size and interval, date axis);
  - the **3D view**'s case, property and vertical exaggeration, the **deck
    editor**'s open files, and which tab was in front.
- **Sessions** — closing the GUI stores that same state (plus the window
  geometry), so starting it again simply continues where the last session
  stopped, project file or not. Loading it is lazy where it costs: the 3D
  grid is only read once that tab is looked at.
- **Job queue table** of `*.DATA` input decks (add / remove / clear,
  multi-select, **drag & drop** onto the window) with per-job **status,
  progress bar, elapsed time and ETA** parsed live from flow's
  `Report step X/N at day Y/Z` output, with **View/Edit deck** right below
  *Add deck*. Grouped separately below, for after the run finishes:
  **View PRT**, **View DBG**, and **Open result folder**. **Run selected**
  runs only the highlighted rows (Ctrl/Shift-click for several), leaving the
  rest of the queue untouched — handy to re-run one case of a study after
  editing its deck; *Run queue* runs everything.
- **Summary Plots tab** (when built with summary support): plot summary vectors
  (FOPR, WBHP, ...) straight from a run's `SMSPEC`/`UNSMRY` via opm-common's
  `EclIO::ESmry`. The **vector picker is grouped and filtered** — using
  opm-common's own `SummaryNode` classification it offers **Category**
  (Field / Well / Group / Region / Block / ... — only those present),
  **Type** (Rate / Total / Ratio / Pressure / ...), an **Item** dropdown
  (the wells / groups / region numbers that exist; block and connection cells
  are shown as grid `I,J,K` indices) and a text search, then a
  tree grouped by quantity with human-readable names (WOPR → "Oil Production
  Rate", ~130 mnemonics). Multi-select plots several curves, with a second
  Y axis when units differ (e.g. rate vs. pressure) — a vector with no unit
  at all, such as WMCTL's control-mode code, counts as its own unit and
  takes an axis titled *value*, rather than being dropped. Where **both**
  axes cross zero their grids are made to match, so there is one zero
  line rather than two at different heights: each axis keeps its own
  tick step and whichever has fewer ticks on one side of zero is
  extended, which lines up every gridline and cuts off no data. A Y axis
  spans at least 0.1% of its values' size, so a nearly constant curve (a
  rate held by its control, wobbling in float32's last digits) is drawn
  flat instead of as noise filling the plot; 10 s auto-refresh
  updates the plot while a simulation is still writing, and the Summary Plots and
  3D tabs re-check their files when a job finishes and when the tab is
  shown (a case is registered as soon as its job starts, before flow has
  written anything). A refresh first compares the size and timestamp of
  the files it would read, and does nothing when none has changed, so
  leaving auto-refresh on while looking at finished runs costs a few
  `stat` calls rather than re-reading and re-parsing every summary in the
  plot every 10 seconds. The search box also accepts comma-separated
  **wildcard filters** qsummary-style — `WBHP:B*, WOPR*` narrows the tree
  to the matching `KEYWORD:ITEM` keys (plain text still matches anywhere).
  Opening the tab on a restored session **opens the groups holding what
  is plotted** and scrolls to them, so the tree says what the chart is
  already showing rather than a list of closed keywords; a group you
  collapse yourself stays collapsed across refreshes.
  **Subplots** — the *Layout* button opens a grid picker: hover the cells
  to choose **rows × columns**, up to **6 × 8**. A shape rather than a list,
  because a wide screen wants 2×5 or 3×6 and a preset list long enough to
  hold those is a list nobody reads. Each subplot keeps its own selection: click one to focus it — the focused
  one gets a blue frame — and the vector tree then shows and edits that
  subplot's curves; subplots are equally sized, and shrinking the layout
  keeps the focused one. **Ctrl+drag a subplot onto another to swap them**,
  which moves the vectors, the zoom, the y range and the legend position together — the
  order of a figure is a presentation decision. Charts are built as a
  layout asks for them, so a session that stays on one chart pays for one.
  How dense a grid is *useful* is a matter of screen: 2×2 is comfortable
  anywhere, 3×3 wants about 1920 px across, and 4×4 and beyond want a 4K
  panel or a wide one — on an ultrawide, few rows and many columns
  (2×6, 3×6) is usually the shape that fits — the axes thin their tick
  count to whatever the subplot can label rather than shrinking the labels
  or eliding them, so a dense grid stays readable as far as it can. Drag to
  zoom — a zoomed view survives refreshes until *Reset zoom*, which clears
  every subplot, or just the focused one from the arrow beside it — and
  refreshes also keep the tree's expansion and scroll position.
  **Y range...** fixes the focused subplot's y axis: a min and a max for
  each axis it has, either left empty to follow the data. A range is kept
  with the unit its axis showed, so plotting a quantity in another unit in
  that subplot lets the axis scale itself again (and coming back brings the
  range back); a zoom still works on top, and *Reset zoom* returns to it.
  The arrow beside the button puts every subplot back to automatic.
  Ranges are saved with the session and the project. Calendar
  dates on the X axis by default (untick *date axis* for days).
  The **legend** can be docked to any edge, floated in a corner *inside* the
  plot (on a translucent plate, above the curves), or hidden — and a
  floating legend can be **dragged** anywhere with the mouse, keeping its
  spot across refreshes and resizes (picking a placement again re-parks it).
  Curves are styled for print from a colourblind-safe palette, with round
  axis ticks. **Colour keys one dimension and the dash pattern with the
  marker shape the other**, so no two curves share every channel and a
  comparison survives greyscale. The *Colour* box says which: *auto* keys
  the **case** when one vector is compared across runs and the **vector**
  when several are plotted; *by case* gives each run one colour, which is
  what you want when the pair being read against each other is two runs of
  the same quantity — with *by vector* those two are one colour and only
  the dash separates them, which is hard to follow where they run close.
  *Save figure...* writes a **vector PDF**
  sized to the figure (7 in wide, no margins — drop it straight into
  `\includegraphics`) or a **300 dpi PNG** rendered at 3×, not grabbed off
  the screen; *Save CSV* exports the plotted curves of every checked case.
  The arrow beside *Save figure* offers **Every listed vector (PDF)**: one
  PDF holding every vector the tree currently lists — so after the
  category, item and search filters and *hide all-zero* — each in its own
  subplot with every checked case drawn in it, paged in the current
  *Layout* grid (1 chart = one vector a page, 2×2 = four). Pages are drawn
  at the size the grid has on screen, so they read like *Save figure*'s.
  Any external `SMSPEC` can be opened too.
- **3D View tab** (when built with opm-common): the corner-point grid
  rendered with a self-contained OpenGL widget (no external engine) —
  colored by any selectable static (INIT) or dynamic (UNRST) cell property,
  well trajectories from the restart well/connection arrays, report-step
  animation with play button and date display — **drag the step bar, or click
  anywhere on it, to jump straight to that report step** (the date is shown
  next to it and on the view; scrubbing switches to the dynamic property, so
  the bar always shows what it says it does) — vertical exaggeration,
  orbit/pan/zoom camera, and a color legend. **Region arrays** — the INIT
  file's integer cell arrays: SATNUM, PVTNUM, EQLNUM, FIPNUM, EOSNUM when the
  deck sets it, MPI_RANK — are in the static list, drawn a flat colour per
  region number with a legend giving each region's cell count; a number keeps
  its colour from one array to the next. The *regions* filter draws only the
  cells of chosen regions of any of those arrays (`2`, or `1, 3-5`), whatever
  property is shown, and the colour scale is then taken over those cells
  alone — the gas saturation in one equilibration region, say. The colour
  bar refits every report step unless *fix range* is ticked: it then holds at
  the property's min and max over the whole simulation (over the cells
  drawn), and either end can be typed instead — an empty box keeps the
  whole-run value, shown greyed in it, and each property keeps its own ends.
  The default view frames the
  model with its long horizontal axis across the screen (from a principal-
  axis analysis of the grid), seen from the side and slightly above. The
  orbit is **unrestricted** — keep dragging past the side view to get under
  the model and look at the base of the reservoir — and a *View* menu jumps
  to the Home / Top / Bottom / Side viewpoints, keeping the current zoom and
  pan (*Reset view* re-frames everything). Cases mirror the Summary Plots tab
  (or open any `.EGRID` directly), and *Remove* drops the selected one so the
  list does not just grow with every job of a long session — the run's files
  are left alone, and the view moves to the neighbouring case (or goes blank
  once the last one is gone). Removing a case in the Summary Plots tab drops
  it here too, the same way adding and renaming already carry over.
  The tab is meant for a quick look; a link under the view points to
  [ResInsight](https://resinsight.org), the OPM project's full 3D viewer,
  which opens the same files and adds intersections, cell and property
  filters, contour maps, well log plots and more.
- **Compare tab** — do two runs agree, and if not: which property, when,
  and how? Each UNRST cell field is reduced per report date to
  cells-outside-tolerance, max |A−B| and RMS, using compareECL's own
  significance test, so a green verdict means what a green regression test
  means. The **Overview** gives every property its own small plot over the
  run — A solid, B dashed, since a colour can carry one number and two runs
  cannot be compared by one number. Each plot says what it spans and how far
  apart the runs are as a share of A (`gap 1.5%`), and its axis is held open
  to a share of the property's own magnitude, so how loud a difference looks
  does not depend on how far from zero the values sit. Its picker swaps all of them at once between the
  two runs' field averages, their difference, that difference as a
  proportion, and the per-cell measures (cells outside tolerance, max |A−B|,
  RMS); **Cell values** shows how at one date — one property,
  cell by cell: both runs against the active-cell index (for a 1D column,
  the profile), their difference, or A against B as a scatter about the
  diagonal; **Cell history** follows one cell of one property through time,
  both runs as marked curves (a marker on every report step, the way the
  summary plots mark theirs). Both views read the restart files directly
  and need no Compare press, so checking ZMF1 of two compositional runs is
  pick-and-look; their captions count what falls outside the same
  tolerances. Steps are paired by calendar date (clock included when a run
  reports within a day), never by position in the file, so runs that report
  at different times are not compared at different moments. Clicking a point
  on an Overview plot aims the detail table, the Cell values view, and the
  Cell history view — the latter at the very cell the comparison found worst
  there.
- **Deck Editor tab** — edit the deck and its INCLUDE files directly: a
  section tree (RUNSPEC ... SCHEDULE) lists every keyword with file and
  line, INCLUDEs expanded recursively; clicking opens the real file in a
  tabbed editor with Eclipse syntax highlighting and line numbers. The tree
  starts with every section **collapsed** — eight sections say more than
  the hundreds of keywords under them — and a section you open stays open
  across a rescan. It has a **keyword filter** (matches keyword or file
  name, hits expanded automatically) that switches to a **deck text
  search**: pick *Text*, type any string and press Enter to list every
  matching line in the deck and its includes, case-insensitive, grouped
  under the keyword it belongs to (first 500 listed; open tabs are searched
  with their unsaved edits); clicking a hit opens the file with the match
  selected. **Go to line...** (Ctrl+G, or Ctrl+L / Cmd+L where the
  platform keeps Ctrl+G for find next) jumps to a line number in the
  current file, and Back returns from it. Under the tree, a **Regions**
  panel counts the distinct region numbers the deck assigns to each region
  set — SATNUM, PVTNUM, EQLNUM, FIPNUM and its FIPxxx sets, and any other
  region array it sets — beside the maximum TABDIMS/EQLDIMS/REGDIMS
  declare, in red where a number goes past it. A compositional deck adds
  its reservoir EOS regions (EOSNUM against TABDIMS item 9) and surface EOS
  regions (FIELDSEP item 8 against TABDIMS item 10). It is read from the
  deck text, not through OPM's parser, so a deck OPM cannot load yet is
  still counted; double-click a row to go to where it is set. The tree and
  the panel follow the deck in front: bringing another deck's .DATA tab
  forward rescans them for that deck. Expand/Collapse for the selected
  subtree and Expand all / Collapse all buttons; **Close all** shuts every
  open tab at once (following INCLUDEs leaves a row of them), asking once
  for the lot if any have unsaved changes; the editor a **find & replace bar**
  (the *Find / Replace* button, or Ctrl+F / Ctrl+H — Enter/F3 next,
  Shift+F3 previous, wrap-around, every match highlighted with a count;
  the *Replace...* toggle in the bar opens *Replace* and *Replace all*,
  the latter a single undo step). Searching is **case sensitive** by
  default — deck keywords are upper case — with a *match case* box to
  relax it. **Undo/Redo** buttons sit in the toolbar (Ctrl+Z / Ctrl+Y work
  as usual), and a **Toggle comment** button (Ctrl+/) comments the selected
  lines with `--`, or uncomments them when they already are comments.
  **INCLUDEs are followed**: double-click the *file name* — or right-click
  it for *Open "…"* — to open that file in its own tab. Only the name
  itself navigates (clicking the `INCLUDE` keyword does not), and only when
  it resolves to an existing file, so quoted text such as a well name is
  left alone.
  Saves
  go to the original files (never a flattened copy), so shared includes
  stay consistent; View/Edit deck on the Run tab jumps straight to a queued
  deck.
  Files edited **outside** the GUI are noticed: an unmodified tab reloads
  itself, one with unsaved edits is flagged `!` and left alone until you
  press *Reload*. Since flow re-reads the decks from disk on every run,
  *Run*/*Validate* offer to save pending editor changes first, so what runs
  is always what you last edited.
- **Well Hierarchy tab** (when built with opm-common) — the shape of the
  field, read from the deck itself rather than from any output: FIELD down
  through the groups to the wells, or the extended network (`BRANPROP`) /
  standard network (`GRUPNET`) when the deck has one. A schedule is mostly
  repetition, so the date picker lists only the moments something actually
  changed. *Expand* / *Collapse* act on the selected group and everything
  under it, *Expand all* / *Collapse all* on the whole tree — the same four
  the Deck Editor puts over its section tree, and the way back to a readable
  shape on a field that opens deeper than the pane. Wells are coloured by
  what they do (producer, water / gas / other
  injector), the tree pane and the drawing share those colours, and the
  drawing is exported to PNG or PDF exactly as it appears — no Graphviz
  needed. A **multisegment well is marked in the tree**, with a run of beads
  on its name and its segment count beside it: a standard well's structure is
  the cells it reaches and little else, so which wells are segmented is most
  of what decides whether opening one is worth it. Double-click a well, in
  either pane, to open **how that well is put together**: the segments of a multisegment well with the branch each is on
  and any valve / SICD / AICD it carries, and the connections that reach the
  grid, labelled with the deck's 1-based `(i,j,k)` and hanging off the segment
  they belong to. The conventions follow opm-common's own `writeWellStructure`
  (`plot_ms_wells`), so the two pictures read alike. Decks already in the
  queue are one press away: *Well hierarchy* on the Run tab reads the selected
  deck here and comes to this tab. A deck holding both a black-oil and a
  compositional setup, fenced with `SKIP100` / `SKIP300` ... `ENDSKIP`, is
  read the way `flow` reads it (`--input-skip-mode=100`); tick
  *compositional* to read it the way `flow_comp` does (`300`), which reads
  the deck again.
- **Simulator** — two ship next to the GUI: `flow`, which carries every
  black-oil model variant, and `flow_comp`, the compositional simulator. By
  default (*auto*) each deck runs with the one it is written for, read from
  its RUNSPEC by OPM's own rule: a deck that sets `COMPS` is compositional and
  runs with `flow_comp`, unless it is a `CO2STORE` or `H2STORE` case, whose
  `COMPS` describe the storage model and which `flow` runs. `INCLUDE` files
  are followed and `SKIP100` / `SKIP300` blocks honoured, so a deck holding
  both setups runs with `flow`, and its tooltip says `flow_comp` can run it
  too. The queue's **Simulator** column shows what each deck gets (with the
  component count of a compositional one), re-read when a deck changes, and
  for a finished job what it ran with. The *Simulator* box can instead run
  every deck with the shipped `flow` or the shipped `flow_comp`; a deck
  written for the other one is then marked amber in the column and noted in
  the log when the run starts. *Validate deck* checks a deck with its own
  simulator too. The shipped executables are found next to the GUI (in a
  development checkout, in the harness build tree); their paths are in the
  log at startup.

  For **developers** the box also takes a build of your own: point it at a
  freshly built executable to run every deck with it. It is a **list** —
  every build you browse to or type joins it, most recent first, so comparing
  a release against your own build is a pick from the drop-down rather than a
  path to retype. The choice and the list are remembered between sessions and
  stored in the project file. Beside the box is **when that executable was
  built** (of two, the older) — its own file date, so it holds for a build
  made anywhere — turning amber past a month, since with several builds a
  pick away the stale one otherwise looks exactly like the fresh one; it also
  says so when `flow_comp` is missing. The GUI's own build date is in the
  first line of the log for the same reason: a version number cannot tell
  this morning's build from one left over for months.
- **Queue control** — *Stop queue* kills the running job and aborts the rest;
  *Skip job* kills the running job and continues with the next; *Validate
  deck* parse-and-initializes the selected deck (`--enable-dry-run`, with the
  simulator the deck runs with) without running the simulation. When every job has already run, *Run
  queue* offers to **re-run** the finished/failed jobs (after a
  confirmation, since their previous output is overwritten). The queue
  itself is remembered between sessions.
- **Case manager & comparison** — loaded cases appear in a checkable list:
  **checked cases are plotted together** (legend shows `case | vector`
  whenever more than one is checked, so a curve always says which run it is),
  the highlighted case drives the vector tree, and *Remove* (or Delete) drops
  the selected cases from the list — Ctrl/Shift-click to pick several; its
  arrow and the right-click menu also remove the checked, the unchecked or
  all cases at once. A checked case that cannot be read is **named** in the status
  line and counted in the plot title (`2 of 3 checked cases`) rather than
  quietly missing, and a case that fails to load never leaves the previous
  one on screen under its name. Cases can be **renamed** (*Rename*, double-click or F2) — the
  new name is what the legend shows, so a comparison can read
  `Base case | FOPR` instead of a run directory name; names are kept unique
  and travel with the project file. A case keeps its plain name while that
  name is unique in the list; as soon as another run of the same deck is
  loaded, **every** one of them is tagged with the part of its path that
  tells them apart — the run directory, or as much of the path above it as
  it takes when those directories are named alike (they usually are: the
  default is `<deck>_run` for all of them). Full path in the tooltip. The
  tags are worked out over the whole list on every add, remove and rename,
  so removing a case lets the survivor go back to reading plainly, and a
  name you typed yourself is never tagged. Where a field or case name is
  confidential, **hide case names** calls the cases *Case 1*, *Case 2*, …
  by their place in the list — in the plot titles and legends, saved
  figures and CSV files. The list keeps the real names, so it still says
  which case is which.
  The **order of the list is the order of the plot** — of the curves, their
  colours and dashes, the legend and the CSV columns — so it can be set:
  *Sort* by name (either way), plotted-first or back to the order loaded;
  the arrow buttons (or Ctrl+Up / Ctrl+Down) move one case at a time; or
  drag a case where you want it. The 3D tab's list follows. The list sits on
  a **splitter** above the vector tree, so it can be dragged open when there
  are more cases than fit, and that size is remembered.
  The *markers* toggle marks **every data point** in the summary
  — no sampling by default, so the markers are exactly the samples the run
  wrote — and **hovering a marker** shows its case, date and value with
  unit. With markers on, the **legend shows them too**: each entry's sample
  is the case's shape riding on its line, so an entry looks like the curve
  it stands for. Everything drawn on a chart — line width, marker size and
  the legend — **follows that chart's own size** by default, so a 2×2 layout
  is four readable plots rather than four heavy ones; *scale with plot* turns
  that off when a figure needs exactly the sizes set. The **Legend** box
  scales the legend on top of that (`x1.0` is the normal size), for a figure
  that wants it a size up or out of the way.
  **Line** and **Marker** spin boxes set the curve width and marker
  size, and *every n* thins the markers on a dense curve (1 = all, the
  default); thinning steps by whole data points, so a drawn marker is
  always a real `(time, value)` sample. A different **shape** per case and
  a **hollow** fill on every case after the first keep curves separable
  where markers coincide. Finished runs can be opened by dropping
  an `.SMSPEC` on the window (or *Open SMSPEC...*), and adding a deck whose
  `<deck>_run` output already exists registers its case automatically.
- **Completion notification** — a system-tray toast when the queue finishes
  (clicking it opens the finished case in the Summary Plots tab), and an
  oversubscription note in the log when ranks × threads exceed the machine's
  logical cores.
- **PRT viewer** with free-text search and a *Next problem* button cycling
  through Error/Warning lines; the log pane batches appends (100 ms) and
  only follows the tail while you are at the bottom.
- **Parallel runs** — MPI rank count (spawns `mpiexec -n N ...`) and
  `--threads-per-process` OpenMP threads; both default to 1 (serial).
- **Output directory policy** — per-deck `<deck>_run` next to the deck
  (default), or a custom directory used exactly as given (the directory
  chooser has a *New Folder* button on every platform; the path is created
  if needed).
- **TUNING** checkbox — `--enable-tuning`, off by default (flow's own
  default): honor the deck's `TUNING` keyword for schedule-controlled
  time-stepping instead of ignoring it; remembered between sessions and
  stored in the project file, like the other run options.
- **Extra options** passed through to the simulator verbatim
  (e.g. `--linear-solver=ilu0`).
- **Live log** — merged stdout/stderr streams into the window while running.
- **Stop job** — kills the entire process tree (Windows: `taskkill /T`;
  Linux/macOS: the child leads a process group that is signalled as a whole).
- **Persistent settings** — the run options (simulator and the builds it
  lists, ranks/threads, output policy, extra options), the queue with each
  job's outcome, the plot and 3D setup, the deck editor's open files, the
  front tab and the window geometry are all remembered between sessions
  (QSettings; the tab state is stored as the same JSON the project file
  uses). **File dialogs** are too: each kind (decks, SMSPEC, figures, CSV,
  grids, projects, output directories) reopens where you left it, unless the
  field it belongs to already points somewhere — the folder of the case, deck
  or project in hand wins over the last one used.

## Building

### Windows (this harness)
Use the official **prebuilt** Qt (signed binaries; fast, and it avoids a
known pitfall: building Qt from source executes its own freshly built
`moc`/`rcc` tools, which Windows Smart App Control blocks on machines where
it is enforced — the same applies to vcpkg's `qtbase` port):
```powershell
winget install -e --id Python.Python.3.12
python -m pip install aqtinstall
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -m qtcharts --archives qtbase qtcharts opengl32sw -O C:\Qt

. .\setup-env.ps1
cmake -S flow-gui -B build-gui -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build build-gui
C:\Qt\6.8.3\msvc2022_64\bin\windeployqt --release --no-translations build-gui\flow-gui.exe
build-gui\flow-gui.exe
```
`windeployqt` copies the required Qt DLLs, the platform plugin, and
`opengl32sw.dll` next to the executable. Keep the `opengl32sw` archive in the
install command: Qt uses this software OpenGL fallback when the graphics
driver does not provide OpenGL 2.0. Without it, the GUI can open as an empty
white window, including its ordinary controls and plots, because the 3D
widget makes the window use OpenGL composition.

To repair a Qt installation made with the earlier command, install just
the missing archive and deploy again (no GUI rebuild is needed):
```powershell
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --archives opengl32sw -O C:\Qt
C:\Qt\6.8.3\msvc2022_64\bin\windeployqt --release --no-translations build-gui\flow-gui.exe
```
See [Qt's Windows graphics documentation](https://doc.qt.io/qt-6.8/windows-graphics.html)
for how the renderer is selected.

**Summary plotting** is enabled automatically when the harness'
`install-mpi` (opm-common with `EclIO::ESmry`) and Qt Charts are found at
configure time — watch for `flow-gui summary plotting: ON`. Build from a
`setup-env.ps1` shell (the opm-common linkage needs the MSVC/MS-MPI env);
the needed runtime DLLs (`fmt.dll`, `libomp140.x86_64.dll`) are copied next
to the exe automatically. On Linux point `-DFLOWGUI_OPM_PREFIX` at an
opm-common install prefix and install `qt6-charts-dev` (or equivalent).

### Linux
Basic build (Run tab + Deck Editor only):
```bash
sudo apt install qt6-base-dev            # or: dnf install qt6-qtbase-devel
cmake -S flow-gui -B build-gui -DCMAKE_BUILD_TYPE=Release
cmake --build build-gui
./build-gui/flow-gui
```

Full build (adds the Summary Plots and 3D View tabs) — needs Qt Charts and an
opm-common **install prefix**; validated on Ubuntu 24.04:
```bash
sudo apt install qt6-base-dev qt6-charts-dev libfmt-dev libboost-dev \
                 libblas-dev liblapack-dev cmake ninja-build g++

# 1) build & install opm-common (any recent checkout) into the harness
cmake -S <opm-common checkout> -B build-opmcommon-linux -G Ninja \
      -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DOPM_ENABLE_PYTHON=OFF \
      -DCMAKE_INSTALL_PREFIX=$PWD/install-linux
cmake --build build-opmcommon-linux
cmake --install build-opmcommon-linux

# 2) flow-gui against it
cmake -S flow-gui -B build-gui-linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DFLOWGUI_OPM_PREFIX=$PWD/install-linux
cmake --build build-gui-linux
./build-gui-linux/flow-gui
```
Watch for `flow-gui summary plotting: ON` and `flow-gui 3D viewer: ON` in the
configure output. On Linux there is no bundled `flow` next to the GUI — point
the *Simulator* field at your own build
(e.g. `.../build/opm-simulators/bin/flow`).

### macOS
```bash
brew install qt
cmake -S flow-gui -B build-gui -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build-gui
open build-gui/flow-gui.app
```

## Usage
1. **Add deck...** one or more `*.DATA` files to the queue. On Windows the
   simulators are the `flow.exe` and `flow_comp.exe` shipped with the GUI
   (see the log's first lines), and each deck runs with the one it is written
   for — the queue's **Simulator** column says which; on Linux/macOS nothing
   is bundled — set the **Simulator** field to your own build
   (e.g. `.../build/opm-simulators/bin/flow`) once, it is remembered between
   sessions.
2. Choose **MPI ranks** / **OMP threads** (1/1 = serial), output policy and
   any extra flow options.
3. **Run queue** — jobs run one after another; the log streams live.
4. **Stop job** kills the currently running job and aborts the remainder of
   the queue.

`flow-gui --version` prints the version and exits (headless smoke test).

## Extending
The application is deliberately event-driven (a `QProcess` job runner — no
worker threads) and split into one widget per tab. Natural next steps:
- per-deck run options (per-job ranks/threads/arguments),
- RFT / aquifer output support in the Summary Plots tab,
- deck editor: keyword templates and context help (OPM manual links).

## Notes
- For MPI runs, `mpiexec` must be on `PATH` (on Windows it is after
  installing MS-MPI; run from a `setup-env.ps1` shell or add
  `C:\Program Files\Microsoft MPI\Bin` to `PATH`).
- On Ubuntu, `mpiexec` comes with `sudo apt install openmpi-bin` (pulled in
  automatically by `libopenmpi-dev` when building opm-simulators). It must
  be the same MPI flavor the simulator was built against — the distro
  default Open MPI on both sides is the safe choice.
- On Windows, remember the firewall pre-authorization for freshly built
  simulators (`allow-firewall.ps1`, see the harness README).

## License
Copyright (C) 2026 SINTEF Digital, Mathematics & Cybernetics. flow-gui is free software under the
GNU General Public License, version 3 or later — see the repository
[LICENSE](../LICENSE).
