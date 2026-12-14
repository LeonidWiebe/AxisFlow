# Testing AxisFlow

AxisFlow's layering makes some parts easy to test automatically and some
inherently manual. The split below matches that reality.

## Why the module can't be tested in `freecadcmd`

`AxisFlow.pyd` is a single GUI-coupled module (its Python bindings reference
`Gui::View3DInventor` / `Gui::Application`), so `import AxisFlow` requires
FreeCADGui to be loaded. Under `freecadcmd` the import fails with a DLL-load
error -- the same limitation every FreeCAD GUI workbench has. Consequences:

* pure **math/logic** is tested as a standalone C++ runner (no FreeCAD runtime);
* the **Python API** is tested inside a GUI FreeCAD (`FreeCAD --run-test`);
* the **compass/panel rendering and live input** stay on the manual checklist.

## Tier 1 -- C++ unit tests (solver, indexing, hotkeys, entry policy, key routing)

Pure logic, no Coin, no FreeCADGui, no display. Fast and deterministic. Uses
GoogleTest (FreeCAD's own C++ test framework), fetched at configure time.

Six suites live in `tests/`: `test_solver.cpp` (constraints, locks, working-plane
maths), `test_indexing.cpp` (the live-line indexing policy, plus how object snaps
and Smart lock interact with it), `test_hotkeys.cpp` (the key map),
`test_entry.cpp` (typed-value entry policy), `test_keyrouting.cpp` (which key
goes where: modifiers, the off state, Tab, auto-repeat, field vs view, adapter
mode, two-key chords, and the rule that Backspace/Delete are only ours while a
value is actually being typed) and `test_path.cpp` (the compass-path poly-line:
its shape under each combination of frozen in-plane fields, the snap leg, and
the dropping of zero-length legs). `AxisFlowIndexing.h` is deliberately
a header-only pure function, so the whole indexing policy is testable without any
FreeCAD object graph -- keep it that way when extending it.

One trap worth knowing: `IndexingInput` is filled field by field in the test
helper `mk()`. When you add a field to that struct, add it to `mk()` too --
otherwise the tests run on uninitialised memory and fail in ways that look like
logic errors.

The root `CMakeLists.txt` already ends with `add_subdirectory(tests)`; the
suite is built only when `AXISFLOW_BUILD_TESTS` is on (the option is declared in
`tests/CMakeLists.txt`):

```bat
cmake -B build -G "Visual Studio 17 2022" -A x64 -DAXISFLOW_BUILD_TESTS=ON
cmake --build build --config RelWithDebInfo --target AxisFlow_tests_run
ctest --test-dir build -C RelWithDebInfo --output-on-failure
```

The runner links only `FreeCADBase.lib` (+ Python + Qt headers) -- the pixi
env's Python/Qt DLLs must be on `PATH` at run time, as for the module itself.
Covered: compass basis and world<->local transform, field locks (a frozen slot
holds its value while free ones follow the cursor; the SmartLock pair; polar
distance/angle locks; the Z lock pinning a snapped point's height; the
typed-vs-locked distinction that gates distance indexing; the candidate axis
staying lit while a lock pins the point onto an axis), keyboard overrides,
`nearestAxis`, polar distance/angle, and the full hotkey map (defaults incl.
`LockD`, set/remove/bind, name round-trip). The former `DISABLED_` polar-lock
placeholder is gone: the unified fixed-slot model made the polar tests live.

## Tier 2 -- Python API tests (GUI FreeCAD)

`TestAxisFlow.py` exercises the public API that needs no 3-D view (solve,
locks, overrides, plane, settings, hotkeys) plus a session-lifecycle smoke test
that skips when there is no view. The few API tests that need a live session
(`setBasePoint`, `setCompassVisible`) skip as well when no session can be opened,
so `FreeCAD --run-test TestAxisFlow` without an open document reports skips, not
failures. Tests are non-destructive: touched options are snapshotted and
restored, and hotkey rebinds use `persist=False` and are reverted with
`loadHotkeysFromSettings()`.

```bat
FreeCAD --run-test TestAxisFlow
```

or in the Python console:

```python
import Test, TestAxisFlow
Test.runTestsFromModule(TestAxisFlow)
```

`TestAxisFlow.py` has to sit alongside `InitGui.py` in the Mod dir so FreeCAD's
discovery finds it. `cmake --install` puts it there, but NOT from the test
configuration that `run_tests.bat` leaves in `build\`: googletest, pulled in by
FetchContent, brings its own install rules, which fail on
`C:\Program Files\AxisFlow\include` and abort the install before
`TestAxisFlow.py`. Reconfigure with `-DAXISFLOW_BUILD_TESTS=OFF` before
installing, or copy the files by hand.

## Tier 3 -- manual checklist (interactive / rendering)

Input flow, compass/panel visuals, teardown under real focus, working-plane
pickup, Escape/backtick behaviour, live-line toggle, Local/World readout,
object snapping against real geometry (markers, the snap palette, Smart lock,
3-D coordinates in the fields) and "the created line is not selected" are
covered by the running manual checklist in the handoff notes. These need synthetic mouse/key events, a live scene graph
and a visible display; automating them (QTest key injection + a framebuffer)
is possible later but is high-friction on Windows and low-ROI for now.

## Running the tests locally

Tests are run on your own machine (no CI service required).

### Tier 1 -- FreeCAD 26.3 SDK on Windows

Use the SDK paths and `PATH` from the [Windows build guide](BUILD_WINDOWS.md).
Keep the test build in `build/fc263-test`. CMake fetches GoogleTest during
configuration. If you already have the pinned GoogleTest source, pass its
directory in `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST`.

```bat
cmake -S . -B build/fc263-test -G "Visual Studio 17 2022" -A x64 ^
  -DPIXI_ENV="%FC263_PIXI%/Library" -DPYTHON_ROOT="%FC263_PIXI%" ^
  -DCMAKE_PREFIX_PATH="%FC263_PIXI%/Library" ^
  -DFREECAD_SRC="%FC263_ROOT%/src" -DFREECAD_BUILD="%FC263_BUILD%" ^
  -DFREECAD_MOD_DIR="%FC263_PROFILE%/Mod/AxisFlow" -DAXISFLOW_BUILD_TESTS=ON
cmake --build build/fc263-test --config RelWithDebInfo --target AxisFlow_tests_run
ctest --test-dir build/fc263-test -C RelWithDebInfo --output-on-failure
```

The legacy `run_tests.bat` uses the FreeCAD 1.1 SDK paths and the `build`
directory. Use the commands above for 26.3.

### Offline: the consumers' own harnesses

`tests/demo_arc_harness.py` runs `axisflow_demo.py` against stubbed
FreeCAD/Part modules, so the consumer-side bookkeeping -- which segment carries
an arc, what a mode toggle abandons, where the compass is parked while an arc is
drawn, what happens when the document changes underneath -- can be checked with
plain `python3`, with no FreeCAD at all:

```bash
python3 tests/demo_arc_harness.py
python3 tests/transform_harness.py
python3 tests/extrude_harness.py
python3 tests/initgui_harness.py
```

`transform_harness.py` does the same for the Move / Copy commands: that a
pre-existing selection is used as-is, that the first click doubles as selection
and base point when there is none, that clicking empty space does not consume
the click, that the emitted `Draft.move(...)` string is right for both tools,
and -- the one that matters most -- that the commit is **deferred** out of the
event callback rather than run inline.

`extrude_harness.py` also pins the **planarity tolerance**, with stub shapes that
answer against the tolerance they are asked with rather than a fixed flag: that a
wire flat to within float noise is accepted where OCC's default would refuse it,
that a genuinely skew wire is still refused, and -- the interaction that is easy
to get wrong -- that a straight line carrying the same noise stays classified as
straight instead of being handed to a loose `find_plane()`, which would return a
plane with an arbitrary normal.

Both also cover **pick mode**: that the compass is hidden and the locate cursor
raised while an object is awaited, that both come back the moment it is picked,
that a cancelled pick restores them anyway, and that a compass which was off
before the command is not switched on by it. The cached cursor is pre-seeded in
the harnesses so the QPainter drawing is skipped -- stubbing QPixmap and QPainter
well enough to draw would test Qt rather than us, while the set/unset bookkeeping
is where a cursor can actually be leaked onto the viewport.

`extrude_harness.py` covers the extrude command, which has more geometry
bookkeeping than either: the sweep direction (a real plane hands over its axis;
a STRAIGHT segment has no plane at all and falls back to vertical, and a
vertical segment to horizontal, since sweeping it up would collapse the
surface); that a non-planar wire and anything carrying faces are refused; that
the selection gate goes on at start and comes back off on **every** exit path,
the refusal included; that the picking click does not count as a point for this
tool while Move still spends it on one; that the emitted `Part::Extrusion` has
`Solid = False`, a normalised `Dir` and the height in `LengthFwd`; that an
oblique drag stays oblique; and that the preview's quad bookkeeping matches the
discretized wire and unrefs the scenegraph it attached to.

Draft's `draftgeoutils` is stubbed there with the one behaviour that matters --
`is_straight_line()` returning True and `find_plane()` returning None for a
straight wire. That is not a convenience: it is why the fallback exists at all,
and a stub that invented a plane for straight wires would test the wrong thing.

`initgui_harness.py` runs the real `InitGui.py` against stubbed `FreeCAD` /
`FreeCADGui` / `AxisFlow` modules to check how the module finds its own folder.
FreeCAD does not give an `InitGui.py` its `__file__` — `FreeCADGuiInit.py` runs
it as `exec(compile(...))` inside a function, so the name is unbound (checked on
1.1.1) — and the old hard-coded `getUserAppDataDir()/Mod/AxisFlow` missed every
install into a versioned Mod, a custom Mod or a source-build Mod tree. The
harness pins the resolution order (`__file__`, then `FreeCAD.__ModDirs__`, then
the documented fallbacks), that a candidate must carry both `InitGui.py` and
`hotkeys.ini`, and that a miss is logged instead of staying silent.

### Tier 2 -- by hand in a GUI FreeCAD

Install the workbench from the release build tree or ZIP into an isolated
FreeCAD 26.3 profile. If using the CMake install, copy `README.md` beside
`TestAxisFlow.py` to enable the README settings check. Start official FreeCAD
26.3, select AxisFlow, create a document and wait for its 3D view to appear.
Run the suite in the Python console.

```python
import Test, TestAxisFlow
Test.runTestsFromModule(TestAxisFlow)
```

If the visibility tests skip, open a session with `AxisFlow.beginSession()`
and run those cases individually. Close the session after the checks.

### AxisFlow 0.3 release checks

On official FreeCAD 26.3 Windows x64, 190 C++ tests and four offline Python
harnesses passed. All 45 Python API tests passed across the GUI run and the
session-specific reruns. The command-line run passed 42 tests with three
session-bound skips. Native mouse input, session teardown, and the Line, Copy,
Extrude and Draft scenarios were also exercised. The ZIP and NSIS installer
passed fresh-profile loading and payload verification. The NSIS checks also
covered update, uninstall, coexistence with a FreeCAD 1.1 profile and custom
profile installation.

For session-lifetime changes, exercise a move callback that calls
`endSession()` during a camera update and during Coin input. Verify that
the next session receives one move, the previous receiver gets no further
calls, and the previous event node is removed after the outer dispatch.
Repeat with nested Qt event processing and with the original document
closing while cleanup is pending. Run destructive callback probes in a
fresh FreeCAD process with an isolated profile.

### Optional: GitHub Actions

A ready-made self-hosted-runner workflow is included at
`.github/workflows/ci.yml` if you ever want CI. It is not required for local
testing and can be ignored or deleted; see the comments inside it for setup.
