# -*- coding: utf-8 -*-
"""Offline check of how InitGui.py finds its own module folder.

FreeCAD does NOT give an InitGui.py its own __file__: FreeCADGuiInit.py runs it
as exec(compile(f.read(), path, "exec")) inside a function, so the name is not
bound in the executed namespace. A hard-coded getUserAppDataDir()/Mod/AxisFlow
therefore missed every install into a versioned Mod, a custom Mod or a source
-build Mod tree, and the icons, hotkeys.ini and translations were skipped
without a word.

Runs the real InitGui.py against stubbed FreeCAD / FreeCADGui / AxisFlow
modules, so the resolution order can be checked with plain python3:

  * FreeCAD.__ModDirs__ -- the list FreeCAD itself scans -- is preferred over
    any guess, which is what makes a custom -DFREECAD_MOD_DIR install work;
  * the documented v1-1/Mod fallback still works when __ModDirs__ is empty;
  * a candidate only counts when it carries BOTH InitGui.py and hotkeys.ini.

    python3 tests/initgui_harness.py
"""

import os
import shutil
import sys
import tempfile
import types

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(REPO, "InitGui.py")


def _write_module(path, markers=("InitGui.py", "hotkeys.ini"), icons=False):
    os.makedirs(path, exist_ok=True)
    for name in markers:
        with open(os.path.join(path, name), "w", encoding="utf-8") as handle:
            handle.write("x")
    if icons:
        os.makedirs(os.path.join(path, "Resources", "icons"), exist_ok=True)


def run(mod_dirs, appdata, home, script="<InitGui.py>", version=("1", "1", "1")):
    """Execute InitGui.py against stubs; return the calls it made."""
    seen = {"icons": None, "hotkeys": None, "lang": None, "workbench": None,
            "log": []}

    FreeCAD = types.ModuleType("FreeCAD")
    FreeCAD.__ModDirs__ = list(mod_dirs)
    FreeCAD.getUserAppDataDir = lambda: appdata
    FreeCAD.getHomePath = lambda: home
    FreeCAD.Version = lambda: list(version)
    FreeCAD.Console = types.SimpleNamespace(
        PrintLog=lambda m: seen["log"].append(m))

    FreeCADGui = types.ModuleType("FreeCADGui")

    class _Workbench(object):
        pass

    FreeCADGui.Workbench = _Workbench
    FreeCADGui.addIconPath = lambda p: seen.__setitem__("icons", p)
    FreeCADGui.addLanguagePath = lambda p: seen.__setitem__("lang", p)
    FreeCADGui.updateLocale = lambda: None
    FreeCADGui.addWorkbench = lambda c: seen.__setitem__("workbench",
                                                         c.__name__)

    AxisFlow = types.ModuleType("AxisFlow")
    AxisFlow.loadHotkeyDefaults = lambda p: seen.__setitem__("hotkeys", p)

    saved = {k: sys.modules.get(k) for k in ("FreeCAD", "FreeCADGui", "AxisFlow")}
    saved_path = list(sys.path)
    sys.modules["FreeCAD"] = FreeCAD
    sys.modules["FreeCADGui"] = FreeCADGui
    sys.modules["AxisFlow"] = AxisFlow
    try:
        with open(SOURCE, encoding="utf-8") as handle:
            source = handle.read()
        exec(compile(source, script, "exec"), {"__name__": "__main__"})
    finally:
        # InitGui.py prepends the folder it found; without restoring sys.path a
        # later case would "find" the previous case's module through it.
        sys.path[:] = saved_path
        for key, value in saved.items():
            if value is None:
                sys.modules.pop(key, None)
            else:
                sys.modules[key] = value
    return seen


def main():
    root = tempfile.mkdtemp(prefix="axisflow-initgui-")
    try:
        # ---- 1. FreeCAD's own module list wins ---------------------------
        # A custom Mod tree, as -DFREECAD_MOD_DIR produces: no v1-1, nothing in
        # appdata. The old hard-coded path resolved to a folder that does not
        # exist.
        custom = os.path.join(root, "custom", "Mod")
        custom_mod = os.path.join(custom, "AxisFlow")
        _write_module(custom_mod, icons=True)
        # Something else in the same Mod root, to prove the marker check picks
        # the right folder rather than the first entry.
        _write_module(os.path.join(custom, "Other"), markers=("InitGui.py",))

        seen = run([custom], os.path.join(root, "appdata-nope"),
                   os.path.join(root, "home-nope"))
        assert seen["hotkeys"] == os.path.join(custom_mod, "hotkeys.ini"), seen
        assert seen["icons"] == os.path.join(custom_mod, "Resources", "icons"), seen
        assert seen["workbench"] == "AxisFlowWorkbenchPy", seen
        print("кастомный Mod из __ModDirs__ найден:", custom_mod, "ОК")

        selected_mod = os.path.join(root, "other-profile", "Mod", "AxisFlow")
        _write_module(selected_mod, icons=True)
        seen = run([custom], os.path.join(root, "appdata-nope"),
                   os.path.join(root, "home-nope"), os.path.join(selected_mod, "InitGui.py"),
                   version=("26", "3", "0"))
        assert seen["hotkeys"] == os.path.join(selected_mod, "hotkeys.ini"), seen
        assert seen["icons"] == os.path.join(selected_mod, "Resources", "icons"), seen
        print("ресурсы выбраны из экземпляра AxisFlow, запущенного FreeCAD: ОК")

        os.unlink(os.path.join(selected_mod, "hotkeys.ini"))
        seen = run([custom], os.path.join(root, "appdata-nope"),
                   os.path.join(root, "home-nope"), os.path.join(selected_mod, "InitGui.py"),
                   version=("26", "3", "0"))
        assert seen["hotkeys"] is None, seen
        assert seen["icons"] == os.path.join(selected_mod, "Resources", "icons"), seen
        print("без hotkeys.ini выбранный экземпляр сохраняет встроенную раскладку: ОК")

        # ---- 2. a candidate without hotkeys.ini is not the module ---------
        # "Other" carries InitGui.py only. With nothing else available it must
        # not be chosen, and since nothing matches, the historical default is
        # used and the fact is logged rather than left to fail silently later.
        other_root = os.path.join(root, "other-only", "Mod")
        _write_module(os.path.join(other_root, "Other"), markers=("InitGui.py",))
        seen = run([other_root], os.path.join(root, "appdata-nope"),
                   os.path.join(root, "home-nope"))
        assert seen["hotkeys"] is None, seen
        assert any("module folder not found" in m for m in seen["log"]), seen
        print("каталог без hotkeys.ini не принят за модуль: ОК")

        # ---- 3. the documented versioned fallback -------------------------
        # No __ModDirs__ at all (a stripped build): v1-1/Mod under the user's
        # app data is still found.
        appdata = os.path.join(root, "appdata")
        versioned = os.path.join(appdata, "v1-1", "Mod", "AxisFlow")
        _write_module(versioned, icons=True)
        seen = run([], appdata, os.path.join(root, "home-nope"))
        assert seen["hotkeys"] == os.path.join(versioned, "hotkeys.ini"), seen
        assert seen["icons"] == os.path.join(versioned, "Resources", "icons"), seen
        print("фолбэк v1-1/Mod работает без __ModDirs__:", versioned, "ОК")

        # ---- 4. and it says so when nothing matches -----------------------
        seen = run([], os.path.join(root, "empty-nope"),
                   os.path.join(root, "empty-nope2"))
        assert seen["hotkeys"] is None, seen
        assert any("module folder not found" in m for m in seen["log"]), seen
        print("ненайденный каталог не молчит: ОК")

        print("\nвсе проверки пройдены")
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    main()
