import os
import sys
import FreeCAD
import FreeCADGui


def _module_dir(script):
    """The folder this file actually lives in.

    FreeCAD does NOT hand an InitGui.py its own __file__: FreeCADGuiInit.py runs
    it as exec(compile(f.read(), path, "exec")) inside a function, so the name
    is simply not bound in the executed namespace (checked on FreeCAD 1.1.1 --
    globals().get("__file__") is None). A hard-coded
    getUserAppDataDir()/Mod/AxisFlow therefore missed every install into a
    versioned Mod (v1-1/Mod), a custom Mod or a source-build Mod tree, and the
    icons, hotkeys.ini and translations were silently skipped.

    Prefer the script selected by FreeCAD. Without its path, look for a
    directory containing both InitGui.py and hotkeys.ini.
    """
    markers = ("InitGui.py", "hotkeys.ini")

    def looks_like_module(path):
        try:
            return all(os.path.isfile(os.path.join(path, m)) for m in markers)
        except (OSError, TypeError):
            return False

    # FreeCAD compiles InitGui.py with its path before executing it.
    # This identifies the selected copy when several Mod roots contain AxisFlow.
    if os.path.isabs(script) and os.path.isfile(script):
        return os.path.dirname(os.path.normpath(script))

    candidates = []
    here = globals().get("__file__")
    if here:
        candidates.append(os.path.dirname(os.path.abspath(here)))

    # FreeCAD.__ModDirs__ is the list FreeCADGuiInit.py scans for workbenches;
    # it already contains the user Mod dir, the versioned one and the ones from
    # -DFREECAD_MOD_DIR, whichever exist in this installation.
    for mod_root in getattr(FreeCAD, "__ModDirs__", None) or []:
        candidates.append(os.path.join(mod_root, "AxisFlow"))
        candidates.append(mod_root)

    for entry in list(sys.path):
        if entry:
            candidates.append(entry)

    versioned_mod = os.path.join("v{}-{}".format(*FreeCAD.Version()[:2]), "Mod")
    for base in (FreeCAD.getUserAppDataDir(), FreeCAD.getHomePath()):
        for mod in ("Mod", versioned_mod):
            candidates.append(os.path.join(base, mod, "AxisFlow"))

    for path in candidates:
        if path and looks_like_module(path):
            return path

    # Nothing matched: keep the historical default so the rest of the file has
    # a path to work with, and say so instead of failing later on a missing icon
    # folder with no explanation.
    fallback = os.path.join(FreeCAD.getUserAppDataDir(), "Mod", "AxisFlow")
    FreeCAD.Console.PrintLog(
        "AxisFlow: module folder not found, assuming {0}\n".format(fallback))
    return fallback


_mod_dir = _module_dir(sys._getframe().f_code.co_filename)
if _mod_dir in sys.path:
    sys.path.remove(_mod_dir)
sys.path.insert(0, _mod_dir)

# ---------------------------------------------------------------------------
# Make the module's dependent DLLs (Qt6, Coin4, fmt, ...) resolvable.
#
# Since Python 3.8, an extension module's dependent DLLs are NOT looked up on
# PATH. Only these are searched: the .pyd's own directory, system directories,
# already-loaded modules, and directories registered with add_dll_directory().
# FreeCAD's portable build keeps the DLLs in its bin directory. The old 1.1
# source build splits them between build/<config>/bin and its pixi environment.
# Derive those paths from the running FreeCAD to keep unrelated SDKs out of
# the process's DLL search.
# ---------------------------------------------------------------------------
_fc_home = os.path.normpath(FreeCAD.getHomePath())
_fc_build = os.path.dirname(_fc_home)
if (sys.platform == "win32" and tuple(FreeCAD.Version()[:2]) == ("1", "1")
        and os.path.basename(_fc_build).lower() == "build"):
    _pixi = os.path.join(os.path.dirname(_fc_build), ".pixi", "envs", "default")
    for _d in (os.path.join(_pixi, "Library", "bin"), _pixi, os.path.join(_fc_home, "bin")):
        if os.path.isdir(_d):
            try:
                os.add_dll_directory(_d)
            except OSError:
                pass

import AxisFlow

_icons_dir = os.path.join(_mod_dir, "Resources", "icons")
if os.path.isdir(_icons_dir):
    FreeCADGui.addIconPath(_icons_dir)

# ---------------------------------------------------------------------------
# Default hotkey layout. Kept in an editable hotkeys.ini next to this file so
# the defaults can be changed without rebuilding the C++ module. Layering, later
# wins: built-in layout -> hotkeys.ini -> keys the user rebound themselves, so
# editing the file never overrides a deliberate user choice.
# Missing or damaged file: the built-in layout stands (nothing breaks).
# ---------------------------------------------------------------------------
_hotkeys_ini = os.path.join(_mod_dir, "hotkeys.ini")
if os.path.isfile(_hotkeys_ini):
    try:
        AxisFlow.loadHotkeyDefaults(_hotkeys_ini)
    except Exception as _exc:                       # pragma: no cover
        FreeCAD.Console.PrintLog(
            "AxisFlow: could not read hotkeys.ini: {0}\n".format(_exc))

# ---------------------------------------------------------------------------
# Interface translation. Per FreeCAD policy the workbench follows FreeCAD's own
# UI language (Preferences -> General -> Language) rather than offering its own
# switcher -- so it also matches FreeCAD's language on first start. We only
# register where our compiled .qm files live; FreeCAD's translator picks the one
# matching the current language. Community translations: see man/TRANSLATING.md.
# ---------------------------------------------------------------------------
_tr_dir = os.path.join(_mod_dir, "translations")
if os.path.isdir(_tr_dir):
    try:
        FreeCADGui.addLanguagePath(_tr_dir)
        FreeCADGui.updateLocale()
    except Exception as _exc:                       # pragma: no cover
        FreeCAD.Console.PrintLog(
            "AxisFlow: could not register translations: {0}\n".format(_exc))


class AxisFlowWorkbenchPy(FreeCADGui.Workbench):
    # NOTE: FreeCAD runs InitGui.py with separate globals/locals, so names
    # assigned at module top level (like _icons_dir) are NOT visible inside a
    # class/def body. Keep the body literal-only and set Icon below at top level.
    MenuText = "AxisFlow"
    ToolTip  = "Precise coordinate input (AxisFlow-style)"
    Icon     = ""

    def Initialize(self):
        # AxisFlow_ToggleLiveLine is deliberately NOT on the palette: the live
        # line is a checkbox in the settings dialog (Live Line section), and a
        # toolbar button for one boolean earned its space less than the room it
        # took. The command stays registered, so it can still be put on a custom
        # toolbar or called from Python / a macro.
        self.list = [
            "AxisFlow_Activate",
            "AxisFlow_DrawLine",
            "AxisFlow_Move",
            "AxisFlow_Copy",
            "AxisFlow_Extrude",
            "AxisFlow_Settings",
        ]
        self.appendToolbar("AxisFlow", self.list)
        self.appendMenu("AxisFlow", self.list)

        # Snap palette. AxisFlow borrows FreeCAD's own object snapping instead
        # of reimplementing it, so it can simply reuse Draft's snap commands:
        # commands are global, the toolbar looks and behaves like everywhere
        # else, and the on/off state stays shared with Draft and BIM.
        try:
            import axisflow_snapping
            snaps = axisflow_snapping.snap_commands()
            if snaps:
                self.appendToolbar("AxisFlow snapping", snaps)
                self.appendMenu([("AxisFlow"), ("Snapping")], snaps)
        except Exception as exc:
            FreeCAD.Console.PrintLog(
                "AxisFlow: snap palette unavailable: {0}\n".format(exc))

    def Activated(self):
        pass

    def Deactivated(self):
        pass


# Top level: names ARE visible here, so resolve the icon path now.
AxisFlowWorkbenchPy.Icon = os.path.join(_icons_dir, "AxisFlow.svg")


FreeCADGui.addWorkbench(AxisFlowWorkbenchPy)
FreeCAD.Console.PrintLog("AxisFlow module loaded.\n")
