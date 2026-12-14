#include "PreCompiled.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include <Base/GeometryPyCXX.h>   // Py::Vector <-> Base::Vector3d
#include <Base/Vector3D.h>
#include <Base/Exception.h>

#include <QtCore/QObject>

#include <Gui/Application.h>
#include <Gui/Document.h>
#include <Gui/View3DInventor.h>

#include "AxisFlowService.h"
#include "AxisFlowSettings.h"
#include "AxisFlowCompass.h"
#include "AxisFlowGetPoint.h"
#include "AxisFlowTool.h"

using namespace AxisFlowGui;

// ---------------------------------------------------------------------------
// Adapter-mode UI session (compass + shared panel, no Coin position source).
// Created on the active 3-D view; driven externally via updateCursor().
// ---------------------------------------------------------------------------

static AxisFlowTool* g_session = nullptr;

/**
 * Create the session tool bound to @p v, parented to it.
 *
 * The parent matters: closing a document destroys its view, and the tool has
 * to go with it -- otherwise it outlives its viewer, scenegraph and camera and
 * every later call dereferences freed memory. The destroyed hook then clears
 * g_session, so the next call builds a fresh session instead of reusing a
 * corpse. The identity test guards the deleteLater() case, where an OLD tool
 * is destroyed after a NEW one has already been installed.
 */
static AxisFlowTool* makeSession(Gui::View3DInventor* v)
{
    auto* tool = new AxisFlowTool(v, v);
    QObject::connect(tool, &QObject::destroyed, [](QObject* obj) {
        if (static_cast<QObject*>(g_session) == obj)
            g_session = nullptr;
    });
    return tool;
}

static Gui::View3DInventor* activeView3D()
{
    if (!Gui::Application::Instance)
        return nullptr;
    Gui::Document* doc = Gui::Application::Instance->activeDocument();
    if (!doc)
        return nullptr;
    return qobject_cast<Gui::View3DInventor*>(doc->getActiveView());
}

static AxisAction actionFromString(const std::string& s)
{
    if (s == "toggleactive") return AxisAction::ToggleActive;
    if (s == "togglemode") return AxisAction::ToggleMode;
    if (s == "smartlock")  return AxisAction::SmartLock;
    if (s == "lockx")      return AxisAction::LockX;
    if (s == "locky")      return AxisAction::LockY;
    if (s == "lockz")      return AxisAction::LockZ;
    if (s == "lockd")      return AxisAction::LockD;
    if (s == "setorigin")    return AxisAction::SetOrigin;
    if (s == "rotatetop")    return AxisAction::RotateTop;
    if (s == "rotatefront")  return AxisAction::RotateFront;
    if (s == "rotateside")   return AxisAction::RotateSide;
    if (s == "rotatebyview") return AxisAction::RotateByView;
    if (s == "rotatecycle")  return AxisAction::RotateCycle;
    if (s == "rotateaboutx") return AxisAction::RotateAboutX;
    if (s == "rotatealongx") return AxisAction::RotateAboutX;   // tolerated alias
    if (s == "rotateabouty") return AxisAction::RotateAboutY;
    if (s == "rotateaboutz") return AxisAction::RotateAboutZ;
    if (s == "togglesegmentmode") return AxisAction::ToggleSegmentMode;
    if (s == "clearlocks") return AxisAction::ClearLocks;
    if (s == "cancelentry") return AxisAction::CancelEntry;
    if (s == "cancelcommand") return AxisAction::CancelCommand;
    if (s == "finishline") return AxisAction::FinishLine;
    if (s == "confirmpoint") return AxisAction::ConfirmPoint;
    return AxisAction::None;
}

// ===========================================================================
// Thin Python surface over AxisFlowService.
//
// This is the "open API" other workbenches / adapters call, e.g. from the
// Draft/Arch Snapper adapter:
//
//     import AxisFlow as AD
//     if AD.isActive():
//         pt = AD.solve(rawPoint, lastPoint)
//
// The C++ singleton remains the single source of truth; Python is only glue.
// ===========================================================================

namespace {

PyObject* axisflow_isActive(PyObject*, PyObject*)
{
    return PyBool_FromLong(AxisFlowService::instance().isActive() ? 1 : 0);
}

PyObject* axisflow_setConstrainEnabled(PyObject*, PyObject* args)
{
    int on = 1;
    if (!PyArg_ParseTuple(args, "p", &on))
        return nullptr;
    AxisFlowService::instance().setConstrainEnabled(on != 0);
    Py_RETURN_NONE;
}

PyObject* axisflow_constrainEnabled(PyObject*, PyObject*)
{
    return PyBool_FromLong(AxisFlowService::instance().constrainEnabled() ? 1 : 0);
}

PyObject* axisflow_activate(PyObject*, PyObject*)
{
    AxisFlowService::instance().activate();
    Py_RETURN_NONE;
}

PyObject* axisflow_deactivate(PyObject*, PyObject*)
{
    AxisFlowService::instance().deactivate();
    Py_RETURN_NONE;
}

PyObject* axisflow_solve(PyObject*, PyObject* args)
{
    PyObject* rawO = nullptr;
    PyObject* lastO = nullptr;
    if (!PyArg_ParseTuple(args, "O|O", &rawO, &lastO))
        return nullptr;
    try {
        Base::Vector3d raw = Py::Vector(Py::Object(rawO)).toVector();
        Base::Vector3d out;
        if (lastO && lastO != Py_None) {
            Base::Vector3d last = Py::Vector(Py::Object(lastO)).toVector();
            out = AxisFlowService::instance().solve(raw, &last);
        }
        else {
            out = AxisFlowService::instance().solve(raw, nullptr);
        }
        return Py::new_reference_to(Py::Vector(out));
    }
    catch (Py::Exception&) {
        return nullptr;
    }
    catch (const Base::Exception& e) {
        PyErr_SetString(PyExc_RuntimeError, e.what());
        return nullptr;
    }
}

PyObject* axisflow_confirm(PyObject*, PyObject* args)
{
    PyObject* pO = nullptr;
    if (!PyArg_ParseTuple(args, "O", &pO))
        return nullptr;
    try {
        Base::Vector3d p = Py::Vector(Py::Object(pO)).toVector();
        AxisFlowService::instance().confirm(p);
        Py_RETURN_NONE;
    }
    catch (Py::Exception&) {
        return nullptr;
    }
}

PyObject* axisflow_setCompassVisible(PyObject*, PyObject* args)
{
    PyObject* o = nullptr;
    if (!PyArg_ParseTuple(args, "O", &o))
        return nullptr;
    // Note the inversion: the Python API is phrased as "visible", the service
    // stores "hidden". Callers think in terms of showing something; the service
    // needs a flag that defaults to off so nothing has to opt in.
    //
    // PyObject_IsTrue returns -1 on error, and "!= 1" reads that as "not true",
    // i.e. a failed truth test hid the compass. A value that cannot answer the
    // question must leave the display alone and report the error.
    const int truth = PyObject_IsTrue(o);
    if (truth < 0)
        return nullptr;
    AxisFlowService::instance().setCompassHidden(truth == 0);
    Py_RETURN_NONE;
}

PyObject* axisflow_alignCompassX(PyObject*, PyObject* args)
{
    PyObject* dO = nullptr;
    if (!PyArg_ParseTuple(args, "O", &dO))
        return nullptr;
    try {
        Base::Vector3d d = Py::Vector(Py::Object(dO)).toVector();
        AxisFlowService::instance().alignCompassX(d);
        Py_RETURN_NONE;
    }
    catch (Py::Exception&) {
        return nullptr;
    }
}

PyObject* axisflow_setPlane(PyObject*, PyObject* args)
{
    PyObject *uO = nullptr, *vO = nullptr, *nO = nullptr;
    if (!PyArg_ParseTuple(args, "OOO", &uO, &vO, &nO))
        return nullptr;
    try {
        Base::Vector3d u = Py::Vector(Py::Object(uO)).toVector();
        Base::Vector3d v = Py::Vector(Py::Object(vO)).toVector();
        Base::Vector3d n = Py::Vector(Py::Object(nO)).toVector();
        AxisFlowService::instance().setPlane(u, v, n);
        Py_RETURN_NONE;
    }
    catch (Py::Exception&) {
        return nullptr;
    }
}

PyObject* axisflow_resetPlane(PyObject*, PyObject*)
{
    AxisFlowService::instance().resetPlane();
    Py_RETURN_NONE;
}

PyObject* axisflow_setMode(PyObject*, PyObject* args)
{
    const char* m = nullptr;
    if (!PyArg_ParseTuple(args, "s", &m))
        return nullptr;
    std::string s(m ? m : "");
    AxisFlowService::instance().setMode(
        (s == "polar" || s == "Polar") ? CompassMode::Polar
                                        : CompassMode::Rectangular);
    Py_RETURN_NONE;
}

PyObject* axisflow_getMode(PyObject*, PyObject*)
{
    bool polar = AxisFlowService::instance().mode() == CompassMode::Polar;
    return PyUnicode_FromString(polar ? "polar" : "rect");
}

PyObject* axisflow_lockAxis(PyObject*, PyObject* args)
{
    // Freeze a coordinate slot at its CURRENT solved value (idempotent set):
    // the frozen field stops following the cursor, the free ones keep moving.
    // 'd'/'a' freeze the polar distance/angle slots. 'none' releases all locks.
    const char* a = nullptr;
    if (!PyArg_ParseTuple(args, "s", &a))
        return nullptr;
    std::string s(a ? a : "");
    AxisFlowService& svc = AxisFlowService::instance();
    if      (s == "x" || s == "X") svc.setSlotLock(AxisFlowService::LockSlot::X);
    else if (s == "y" || s == "Y") svc.setSlotLock(AxisFlowService::LockSlot::Y);
    else if (s == "z" || s == "Z") svc.setSlotLock(AxisFlowService::LockSlot::Z);
    else if (s == "d" || s == "D") svc.setSlotLock(AxisFlowService::LockSlot::Dist);
    else if (s == "a" || s == "A") svc.setSlotLock(AxisFlowService::LockSlot::Angle);
    else if (s == "none")          svc.clearLocks();
    else {
        PyErr_SetString(PyExc_ValueError, "lockAxis expects 'x'|'y'|'z'|'d'|'a'|'none'");
        return nullptr;
    }
    Py_RETURN_NONE;
}

PyObject* axisflow_setDisplayLock(PyObject*, PyObject* args)
{
    // Adapter-only: mirror Draft's Snapper.mask for display. No constraint of
    // our own is applied (and none must be -- Draft already constrained).
    const char* a = nullptr;
    if (!PyArg_ParseTuple(args, "s", &a))
        return nullptr;
    std::string s(a ? a : "");
    AxisLock lk = AxisLock::None;
    if      (s == "x" || s == "X") lk = AxisLock::X;
    else if (s == "y" || s == "Y") lk = AxisLock::Y;
    else if (s == "z" || s == "Z") lk = AxisLock::Z;
    AxisFlowService::instance().setDisplayLock(lk);
    Py_RETURN_NONE;
}

PyObject* axisflow_clearLocks(PyObject*, PyObject*)
{
    AxisFlowService::instance().clearLocks();
    Py_RETURN_NONE;
}

PyObject* axisflow_setKeyValue(PyObject*, PyObject* args)
{
    int field = 0;
    double val = 0.0;
    if (!PyArg_ParseTuple(args, "id", &field, &val))
        return nullptr;
    AxisFlowService::instance().setKeyValue(field, val);
    Py_RETURN_NONE;
}

PyObject* axisflow_clearKeyValues(PyObject*, PyObject*)
{
    AxisFlowService::instance().clearKeyValues();
    Py_RETURN_NONE;
}

PyObject* axisflow_setIndexedDistance(PyObject*, PyObject* args)
{
    double d = 0.0;
    if (!PyArg_ParseTuple(args, "d", &d))
        return nullptr;
    AxisFlowService::instance().setIndexedDistance(d);
    Py_RETURN_NONE;
}

PyObject* axisflow_clearIndexedDistance(PyObject*, PyObject*)
{
    AxisFlowService::instance().clearIndexedDistance();
    Py_RETURN_NONE;
}

PyObject* axisflow_getState(PyObject*, PyObject*)
{
    AxisFlowService& svc = AxisFlowService::instance();
    try {
        Py::Dict d;
        d.setItem("active", Py::Boolean(svc.isActive()));
        d.setItem("mode",   Py::String(svc.mode() == CompassMode::Polar ? "polar" : "rect"));

        // Which slots are frozen by a LOCK (checkbox / hotkey / SmartLock).
        // A typed value also fixes its field but is not reported here; use
        // keyValue-style queries for that.
        using LS = AxisFlowService::LockSlot;
        Py::Dict locks;
        locks.setItem("x", Py::Boolean(svc.slotLocked(LS::X)));
        locks.setItem("y", Py::Boolean(svc.slotLocked(LS::Y)));
        locks.setItem("z", Py::Boolean(svc.slotLocked(LS::Z)));
        locks.setItem("d", Py::Boolean(svc.slotLocked(LS::Dist)));
        locks.setItem("a", Py::Boolean(svc.slotLocked(LS::Angle)));
        d.setItem("locks",       locks);
        d.setItem("origin",      Py::Vector(svc.origin()));
        d.setItem("planeNormal", Py::Vector(svc.planeNormal()));
        d.setItem("distance",    Py::Float(svc.distance()));
        d.setItem("planeDistance", Py::Float(svc.planeDistance()));
        d.setItem("angle",       Py::Float(svc.angleDeg()));
        d.setItem("indexedDistance",
                  svc.hasIndexedDistance() ? Py::Object(Py::Float(svc.indexedDistance()))
                                           : Py::Object(Py::None()));
        const IndexingResult ix = svc.currentIndexing();
        d.setItem("indexCandidatePoint", Py::Boolean(ix.distanceActive));
        d.setItem("indexCandidateAxis",  Py::Boolean(ix.axisActive));
        d.setItem("snapActive",  Py::Boolean(svc.snapActive()));
        return Py::new_reference_to(d);
    }
    catch (Py::Exception&) {
        return nullptr;
    }
}

PyObject* axisflow_updateCursor(PyObject*, PyObject* args)
{
    PyObject* rawO = nullptr;
    PyObject* lastO = nullptr;
    if (!PyArg_ParseTuple(args, "O|O", &rawO, &lastO))
        return nullptr;
    try {
        Base::Vector3d raw = Py::Vector(Py::Object(rawO)).toVector();
        Base::Vector3d out;
        if (lastO && lastO != Py_None) {
            Base::Vector3d last = Py::Vector(Py::Object(lastO)).toVector();
            out = AxisFlowService::instance().updateCursor(raw, &last);
        }
        else {
            out = AxisFlowService::instance().updateCursor(raw, nullptr);
        }
        return Py::new_reference_to(Py::Vector(out));
    }
    catch (Py::Exception&) { return nullptr; }
    catch (const Base::Exception& e) {
        PyErr_SetString(PyExc_RuntimeError, e.what());
        return nullptr;
    }
}

static void retireSession()
{
    const QPointer<AxisFlowTool> old(g_session);
    g_session = nullptr;
    if (old)
        old->deactivate();
    if (old)
        old->deleteLater();
}

PyObject* axisflow_beginSession(PyObject*, PyObject*)
{
    GetPointBridge::discardActive();
    retireSession();
    Gui::View3DInventor* v = activeView3D();
    if (v) {
        g_session = makeSession(v);
        g_session->activate(false);   // adapter mode: no Coin position source
        return PyBool_FromLong(g_session && g_session->isActive());
    }
    // No 3-D view: service is active, but there's no compass/panel UI.
    AxisFlowService::instance().activate();
    return PyBool_FromLong(0);
}

// Ensure g_session exists as AxisFlow's OWN tool (owns keyboard, caret, Coin
// position source). getPoint always runs its own input, never the adapter.
static bool ensureOwnSession(Gui::View3DInventor* v)
{
    // Reuse only a session that is still bound to the view the user is looking
    // at. Opening or creating another document gives a NEW view; the old
    // session then belongs to a window that is no longer active (or has been
    // destroyed outright), and carrying on with it put the compass in one
    // document while the points went to another.
    if (g_session && g_session->hasPositionSource() && g_session->isActive()
        && g_session->view() == v)
        return true;

    const QPointer<Gui::View3DInventor> view(v);
    retireSession();
    if (!view)
        return false;
    g_session = makeSession(view.data());
    g_session->activate(true);   // own tool: Coin position source + keyboard
    return g_session && g_session->isActive();
}

PyObject* axisflow_getCursorPixel(PyObject*, PyObject*)
{
    // Screen position of the cursor in the session's view, or None before the
    // first mouse move. Picking an OBJECT is a screen-space query -- the world
    // point AxisFlow hands to a consumer cannot answer "what is under the
    // cursor", so a transform tool that selects by clicking needs this to call
    // View.getObjectInfo().
    if (!g_session)
        Py_RETURN_NONE;
    const SbVec2s p = g_session->lastPixel();
    if (p[0] < 0 || p[1] < 0)
        Py_RETURN_NONE;
    return Py_BuildValue("(ii)", int(p[0]), int(p[1]));
}

PyObject* axisflow_setBasePoint(PyObject*, PyObject* args)
{
    // Move the compass anchor WITHOUT confirming a point: no pointConfirmed
    // fires, so the consumer's callback is not re-entered. Used by the line
    // demo to park the compass on the chord midpoint while the arc's bulge
    // point is being picked, and on the arc end once it is done.
    PyObject* o = nullptr;
    if (!PyArg_ParseTuple(args, "O", &o))
        return nullptr;
    if (!g_session) {
        PyErr_SetString(PyExc_RuntimeError,
                        "AxisFlow.setBasePoint: no active session");
        return nullptr;
    }
    try {
        g_session->setBasePoint(Py::Vector(Py::Object(o)).toVector());
    }
    catch (const Py::Exception&) {
        return nullptr;   // Py error already set
    }
    Py_RETURN_NONE;
}

PyObject* axisflow_getPoint(PyObject*, PyObject* args, PyObject* kwds)
{
    static const char* kwlist[] = {
        "callback", "movecallback", "last", "continuous", "finishcallback",
        "modecallback", nullptr
    };
    PyObject* cb       = nullptr;
    PyObject* moveCb   = nullptr;
    PyObject* lastObj  = nullptr;
    int       continuous = 0;
    PyObject* finishCb = nullptr;
    PyObject* modeCb   = nullptr;
    if (!PyArg_ParseTupleAndKeywords(
            args, kwds, "|OOOpOO",
            const_cast<char**>(kwlist),
            &cb, &moveCb, &lastObj, &continuous, &finishCb, &modeCb))
        return nullptr;

    auto validCallable = [](PyObject* o, const char* name) -> bool {
        if (o && o != Py_None && !PyCallable_Check(o)) {
            PyErr_Format(PyExc_TypeError, "%s must be callable", name);
            return false;
        }
        return true;
    };
    if (!validCallable(cb, "callback") || !validCallable(moveCb, "movecallback")
        || !validCallable(finishCb, "finishcallback")
        || !validCallable(modeCb, "modecallback"))
        return nullptr;
    if (cb == Py_None)     cb = nullptr;
    if (moveCb == Py_None) moveCb = nullptr;
    if (finishCb == Py_None) finishCb = nullptr;
    if (modeCb == Py_None)   modeCb = nullptr;

    Base::Vector3d last;
    const bool hasLast = lastObj && lastObj != Py_None;
    if (hasLast) {
        try {
            last = Py::Vector(Py::Object(lastObj)).toVector();
        }
        catch (const Py::Exception&) {
            return nullptr;
        }
    }

    Gui::View3DInventor* view = activeView3D();
    if (!view) {
        PyErr_SetString(PyExc_RuntimeError,
                        "AxisFlow.getPoint: no active 3D view");
        return nullptr;
    }
    // Resetting locks may emit cursorMoved before the new bridge is installed.
    GetPointBridge::discardActive();
    if (!ensureOwnSession(view)) {
        PyErr_SetString(PyExc_RuntimeError,
                        "AxisFlow.getPoint: could not activate the 3D view");
        return nullptr;
    }

    // (Re)start point collection, then bridge the callbacks onto it.
    g_session->beginInput(continuous != 0);

    // Optional base point (relative-input anchor) -- after beginInput, which
    // resets the sequence.
    if (hasLast)
        g_session->setBasePoint(last);

    auto* bridge = new GetPointBridge(g_session, cb, moveCb, finishCb, modeCb,
                                      continuous != 0);
    bridge->start();

    Py_RETURN_NONE;
}

PyObject* axisflow_endSession(PyObject*, PyObject*)
{
    GetPointBridge::discardActive();
    retireSession();
    if (!g_session)
        AxisFlowService::instance().deactivate();
    Py_RETURN_NONE;
}

PyObject* axisflow_loadHotkeyDefaults(PyObject*, PyObject* args)
{
    const char* path = nullptr;
    if (!PyArg_ParseTuple(args, "s", &path))
        return nullptr;
    // Defaults layer: built-in -> this file -> the user's stored bindings.
    AxisFlowService::instance().applyHotkeyDefaultsFile(path ? path : "");
    Py_RETURN_NONE;
}

PyObject* axisflow_setHotkeys(PyObject*, PyObject* args)
{
    const char* action = nullptr;
    PyObject*   seq    = nullptr;
    int         persist = 1;
    if (!PyArg_ParseTuple(args, "sO|p", &action, &seq, &persist))
        return nullptr;

    // Accept either canonical ("ConfirmPoint") or lower-case ("confirmpoint").
    std::string s(action ? action : "");
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c){ return static_cast<char>(::tolower(c)); });
    const AxisAction a = actionFromString(s);
    if (a == AxisAction::None) {
        PyErr_SetString(PyExc_ValueError, "unknown AxisFlow action name");
        return nullptr;
    }

    PyObject* fast = PySequence_Fast(seq, "keys must be a sequence of Qt key codes");
    if (!fast)
        return nullptr;

    // Each item is either a plain Qt key code, or a two-element sequence
    // holding a chord: setHotkeys("RotateAboutX", [[Qt.Key_R, Qt.Key_X]]).
    std::vector<KeyChord> keys;
    const Py_ssize_t n = PySequence_Fast_GET_SIZE(fast);
    for (Py_ssize_t i = 0; i < n; ++i) {
        PyObject* item = PySequence_Fast_GET_ITEM(fast, i);   // borrowed

        if (PyLong_Check(item)) {
            const long v = PyLong_AsLong(item);
            if (v == -1 && PyErr_Occurred()) { Py_DECREF(fast); return nullptr; }
            if (v > 0) keys.push_back(KeyChord{static_cast<int>(v), 0});
            continue;
        }

        PyObject* pair = PySequence_Fast(item, "a chord must be a sequence of two key codes");
        if (!pair) { Py_DECREF(fast); return nullptr; }
        const Py_ssize_t m = PySequence_Fast_GET_SIZE(pair);
        if (m != 1 && m != 2) {
            Py_DECREF(pair); Py_DECREF(fast);
            PyErr_SetString(PyExc_ValueError,
                            "a key binding is one key or a chord of exactly two");
            return nullptr;
        }
        const long k1 = PyLong_AsLong(PySequence_Fast_GET_ITEM(pair, 0));
        const long k2 = (m == 2) ? PyLong_AsLong(PySequence_Fast_GET_ITEM(pair, 1)) : 0;
        Py_DECREF(pair);
        if (PyErr_Occurred()) { Py_DECREF(fast); return nullptr; }
        // A chord with a dead second key is not a chord: it would bind a
        // combination that can never be typed and, worse, would keep the FIRST
        // key waiting as a prefix, so that key stopped working on its own.
        if (m == 2 && k2 <= 0) {
            Py_DECREF(fast);
            PyErr_SetString(PyExc_ValueError,
                            "the second key of a chord must be a positive Qt key code");
            return nullptr;
        }
        if (k1 > 0) keys.push_back(KeyChord{static_cast<int>(k1), static_cast<int>(k2)});
    }
    Py_DECREF(fast);

    if (!AxisFlowService::instance().setHotkeys(a, keys, persist != 0)) {
        PyErr_SetString(PyExc_ValueError,
                        "these keys break the single/chord rule: a key is either a "
                        "binding of its own or the first key of a chord, not both");
        return nullptr;
    }
    Py_RETURN_NONE;
}

PyObject* axisflow_resetHotkeys(PyObject*, PyObject*)
{
    AxisFlowService::instance().resetHotkeys();
    Py_RETURN_NONE;
}

PyObject* axisflow_setHotkey(PyObject*, PyObject* args)
{
    int qtKey = 0;
    const char* action = nullptr;
    int persist = 1;
    if (!PyArg_ParseTuple(args, "is|p", &qtKey, &action, &persist))
        return nullptr;

    // Same normalisation as setHotkeys(): the canonical spelling from
    // getSettings() and a lower-case one both work.
    std::string s(action ? action : "");
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c){ return static_cast<char>(::tolower(c)); });

    // 'none' (and an empty name) unbind, persist=False keeps the change
    // session-scoped (used by the Draft adapter, which must not overwrite the
    // user's stored layout). Anything else must NAME a real action: a typo used
    // to resolve to AxisAction::None and quietly unbind the key instead.
    if (s.empty() || s == "none") {
        AxisFlowService::instance().setHotkey(qtKey, AxisAction::None, persist != 0);
        Py_RETURN_NONE;
    }

    const AxisAction a = actionFromString(s);
    if (a == AxisAction::None) {
        PyErr_SetString(PyExc_ValueError, "unknown AxisFlow action name");
        return nullptr;
    }
    AxisFlowService::instance().setHotkey(qtKey, a, persist != 0);
    Py_RETURN_NONE;
}

// ---------------------------------------------------------------------------
// Settings (block C): ParameterGrp-backed, shared by every consumer.
// ---------------------------------------------------------------------------

PyObject* axisflow_getSettings(PyObject*, PyObject*)
{
    AxisFlowSettings& s = AxisFlowSettings::instance();
    PyObject* d = PyDict_New();
    if (!d) return nullptr;

    auto setItem = [d](const char* k, PyObject* v) {
        if (v) { PyDict_SetItemString(d, k, v); Py_DECREF(v); }
    };
    setItem("compassSize",      PyLong_FromLong(s.compassSizePx()));
    setItem("axisThickness",    PyLong_FromLong(s.axisThicknessPx()));
    setItem("axisStartPct",     PyFloat_FromDouble(s.axisStartPct()));
    setItem("axisLengthPct",    PyFloat_FromDouble(s.axisLengthPct()));
    setItem("axisColorX",       PyLong_FromUnsignedLong(s.axisColorX()));
    setItem("axisColorY",       PyLong_FromUnsignedLong(s.axisColorY()));
    setItem("activeFieldColor", PyLong_FromUnsignedLong(s.activeFieldColor()));
    setItem("fillTransparency", PyFloat_FromDouble(s.fillTransparency()));
    setItem("alwaysShowCompass", PyBool_FromLong(s.alwaysShowCompass() ? 1 : 0));
    setItem("compassAnimation",  PyBool_FromLong(s.compassAnimation() ? 1 : 0));
    setItem("liveLineEnabled",  PyBool_FromLong(s.liveLineEnabled() ? 1 : 0));
    setItem("liveLineStyle",    PyLong_FromLong(s.liveLineStyle()));
    setItem("liveLineColor",    PyLong_FromUnsignedLong(s.liveLineColor()));
    setItem("compassPathEnabled", PyBool_FromLong(s.compassPathEnabled() ? 1 : 0));
    setItem("compassPathStyle",   PyLong_FromLong(s.compassPathStyle()));
    setItem("compassPathColor",   PyLong_FromUnsignedLong(s.compassPathColor()));
    setItem("useDistanceIndexing", PyBool_FromLong(s.useDistanceIndexing() ? 1 : 0));
    setItem("useAxesIndexing",     PyBool_FromLong(s.useAxesIndexing() ? 1 : 0));
    setItem("indexingTolerance",   PyLong_FromLong(s.indexingTolerance()));
    setItem("liveLineTransparency", PyFloat_FromDouble(s.liveLineTransparency()));
    setItem("indexingAxisWeight",  PyLong_FromLong(s.indexingAxisWeight()));
    setItem("indexingAxisTransparency", PyFloat_FromDouble(s.indexingAxisTransparency()));
    setItem("useSnapping",      PyBool_FromLong(s.useSnapping() ? 1 : 0));
    setItem("smartNegativeDirection", PyBool_FromLong(s.smartNegativeDirection() ? 1 : 0));
    setItem("focusAdvanceOnMove", PyBool_FromLong(s.focusAdvanceOnMove() ? 1 : 0));
    setItem("compassFollowDirection", PyLong_FromLong(s.compassFollowDirection()));
    setItem("compassRotateAnimation", PyFloat_FromDouble(s.compassRotateAnimation()));

    // Hotkeys as {'SmartLock': [16777220, 16777221], ...}; [] means unbound.
    // A two-key chord appears as a nested pair: {'RotateAboutX': [[82, 88]]}.
    PyObject* hk = PyDict_New();
    if (hk) {
        const Hotkeys& h = AxisFlowService::instance().hotkeys();
        for (AxisAction a : Hotkeys::allActions()) {
            PyObject* lst = PyList_New(0);
            if (!lst) continue;
            for (const KeyChord& c : h.chordsFor(a)) {
                PyObject* v = c.isChord()
                    ? Py_BuildValue("[i,i]", c.first, c.second)
                    : PyLong_FromLong(c.first);
                if (v) { PyList_Append(lst, v); Py_DECREF(v); }
            }
            PyDict_SetItemString(hk, Hotkeys::name(a), lst);
            Py_DECREF(lst);
        }
        PyDict_SetItemString(d, "hotkeys", hk);
        Py_DECREF(hk);
    }
    return d;
}

PyObject* axisflow_getDefaultSettings(PyObject*, PyObject*)
{
    // The factory defaults, in the same shape as getSettings() (minus hotkeys,
    // which reset through resetHotkeys()). The settings dialog uses this for
    // its per-section "Restore defaults" button: it writes back only the keys
    // of the section the user is on, instead of resetting everything.
    PyObject* d = PyDict_New();
    if (!d) return nullptr;

    auto setItem = [d](const char* k, PyObject* v) {
        if (v) { PyDict_SetItemString(d, k, v); Py_DECREF(v); }
    };
    using D = AxisFlowDefaults;

    setItem("compassSize",      PyLong_FromLong(D::compassSize));
    setItem("axisThickness",    PyLong_FromLong(D::axisThickness));
    setItem("axisStartPct",     PyFloat_FromDouble(D::axisStartPct));
    setItem("axisLengthPct",    PyFloat_FromDouble(D::axisLengthPct));
    setItem("axisColorX",       PyLong_FromUnsignedLong(D::axisColorX));
    setItem("axisColorY",       PyLong_FromUnsignedLong(D::axisColorY));
    setItem("activeFieldColor", PyLong_FromUnsignedLong(D::activeFieldColor));
    setItem("fillTransparency", PyFloat_FromDouble(D::fillTransparency));
    setItem("alwaysShowCompass", PyBool_FromLong(D::alwaysShowCompass ? 1 : 0));
    setItem("compassAnimation",  PyBool_FromLong(D::compassAnimation ? 1 : 0));

    setItem("liveLineEnabled",  PyBool_FromLong(D::liveLineEnabled ? 1 : 0));
    setItem("liveLineStyle",    PyLong_FromLong(D::liveLineStyle));
    setItem("liveLineColor",    PyLong_FromUnsignedLong(D::liveLineColor));
    setItem("compassPathEnabled", PyBool_FromLong(D::compassPathEnabled ? 1 : 0));
    setItem("compassPathStyle",   PyLong_FromLong(D::compassPathStyle));
    setItem("compassPathColor",   PyLong_FromUnsignedLong(D::compassPathColor));
    setItem("liveLineTransparency", PyFloat_FromDouble(D::liveLineTransparency));

    setItem("useDistanceIndexing", PyBool_FromLong(D::useDistanceIndexing ? 1 : 0));
    setItem("useAxesIndexing",     PyBool_FromLong(D::useAxesIndexing ? 1 : 0));
    setItem("indexingTolerance",   PyLong_FromLong(D::indexingTolerance));
    setItem("indexingAxisWeight",  PyLong_FromLong(D::indexingAxisWeight));
    setItem("indexingAxisTransparency", PyFloat_FromDouble(D::indexingAxisTransparency));

    setItem("useSnapping",            PyBool_FromLong(D::useSnapping ? 1 : 0));
    setItem("smartNegativeDirection", PyBool_FromLong(D::smartNegativeDirection ? 1 : 0));
    setItem("focusAdvanceOnMove",     PyBool_FromLong(D::focusAdvanceOnMove ? 1 : 0));
    setItem("compassFollowDirection", PyLong_FromLong(D::compassFollowDirection));
    setItem("compassRotateAnimation", PyFloat_FromDouble(D::compassRotateAnimation));

    return d;
}

// ---------------------------------------------------------------------------
// setSetting() dispatch table.
//
// The value has to be converted and CHECKED before a setter runs: handing
// PyLong_AsLong()'s failure value straight to the setter writes a nonsense
// number into the parameter tree and only then reports the error. One table
// keeps the conversion, the error check and the setter in one place instead of
// copying the same three steps twenty-five times.
// ---------------------------------------------------------------------------

namespace {

struct SettingValue {
    long          asInt      { 0 };
    unsigned long asUnsigned { 0 };
    double        asDouble   { 0.0 };
    bool          asBool     { false };
};

struct SettingEntry {
    enum class Kind { Int, Unsigned, Double, Bool };

    const char* name;
    Kind        kind;
    void (*apply)(AxisFlowSettings&, const SettingValue&);
};

const std::vector<SettingEntry>& settingTable()
{
    using K = SettingEntry::Kind;
    static const std::vector<SettingEntry> table {
        { "compassSize", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassSizePx(int(v.asInt)); } },
        { "axisThickness", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setAxisThicknessPx(int(v.asInt)); } },
        { "axisStartPct", K::Double,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setAxisStartPct(v.asDouble); } },
        { "axisLengthPct", K::Double,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setAxisLengthPct(v.asDouble); } },
        { "axisColorX", K::Unsigned,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setAxisColorX(v.asUnsigned); } },
        { "axisColorY", K::Unsigned,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setAxisColorY(v.asUnsigned); } },
        { "activeFieldColor", K::Unsigned,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setActiveFieldColor(v.asUnsigned); } },
        { "fillTransparency", K::Double,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setFillTransparency(v.asDouble); } },
        { "alwaysShowCompass", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setAlwaysShowCompass(v.asBool); } },
        { "compassAnimation", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassAnimation(v.asBool); } },
        { "liveLineEnabled", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setLiveLineEnabled(v.asBool); } },
        { "liveLineStyle", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setLiveLineStyle(int(v.asInt)); } },
        { "liveLineColor", K::Unsigned,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setLiveLineColor(v.asUnsigned); } },
        { "compassPathEnabled", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassPathEnabled(v.asBool); } },
        { "compassPathStyle", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassPathStyle(int(v.asInt)); } },
        { "compassPathColor", K::Unsigned,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassPathColor(v.asUnsigned); } },
        { "useDistanceIndexing", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setUseDistanceIndexing(v.asBool); } },
        { "useAxesIndexing", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setUseAxesIndexing(v.asBool); } },
        { "indexingTolerance", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setIndexingTolerance(int(v.asInt)); } },
        { "liveLineTransparency", K::Double,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setLiveLineTransparency(v.asDouble); } },
        { "indexingAxisWeight", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setIndexingAxisWeight(int(v.asInt)); } },
        { "indexingAxisTransparency", K::Double,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setIndexingAxisTransparency(v.asDouble); } },
        { "useSnapping", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setUseSnapping(v.asBool); } },
        { "smartNegativeDirection", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setSmartNegativeDirection(v.asBool); } },
        { "focusAdvanceOnMove", K::Bool,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setFocusAdvanceOnMove(v.asBool); } },
        { "compassFollowDirection", K::Int,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassFollowDirection(int(v.asInt)); } },
        { "compassRotateAnimation", K::Double,
          [](AxisFlowSettings& s, const SettingValue& v) { s.setCompassRotateAnimation(v.asDouble); } },
    };
    return table;
}

/** Convert @p val for @p kind. False leaves a Python exception set and NOTHING
 *  written -- the whole point of doing this before the setter runs. */
bool convertSettingValue(PyObject* val, SettingEntry::Kind kind, SettingValue& out)
{
    switch (kind) {
    case SettingEntry::Kind::Int:
        out.asInt = PyLong_AsLong(val);
        return !(out.asInt == -1 && PyErr_Occurred());
    case SettingEntry::Kind::Unsigned:
        out.asUnsigned = PyLong_AsUnsignedLong(val);
        return !(out.asUnsigned == static_cast<unsigned long>(-1) && PyErr_Occurred());
    case SettingEntry::Kind::Double:
        out.asDouble = PyFloat_AsDouble(val);
        return !(out.asDouble == -1.0 && PyErr_Occurred());
    case SettingEntry::Kind::Bool: {
        const int truth = PyObject_IsTrue(val);
        if (truth < 0)
            return false;
        out.asBool = (truth != 0);
        return true;
    }
    }
    return false;
}

} // namespace

PyObject* axisflow_setSetting(PyObject*, PyObject* args)
{
    const char* name = nullptr;
    PyObject*   val  = nullptr;
    if (!PyArg_ParseTuple(args, "sO", &name, &val))
        return nullptr;

    const std::string k(name ? name : "");
    const SettingEntry* entry = nullptr;
    for (const SettingEntry& row : settingTable()) {
        if (k == row.name) { entry = &row; break; }
    }
    if (!entry) {
        PyErr_Format(PyExc_KeyError, "unknown AxisFlow setting: %s", k.c_str());
        return nullptr;
    }

    SettingValue value;
    if (!convertSettingValue(val, entry->kind, value))
        return nullptr;      // TypeError already set, nothing was written

    entry->apply(AxisFlowSettings::instance(), value);
    Py_RETURN_NONE;
}

PyObject* axisflow_resetSettings(PyObject*, PyObject*)
{
    AxisFlowSettings::instance().resetDefaults();
    // Rebuild the live key map from the (now clean) settings.
    AxisFlowService::instance().hotkeys().setDefaults();
    AxisFlowService::instance().loadHotkeysFromSettings();
    Py_RETURN_NONE;
}

PyObject* axisflow_loadHotkeysFromSettings(PyObject*, PyObject*)
{
    // Built-in defaults first, then the user's stored overrides on top. Used to
    // undo session-scoped rebinds (see setHotkey persist=False).
    AxisFlowService::instance().hotkeys().setDefaults();
    AxisFlowService::instance().loadHotkeysFromSettings();
    Py_RETURN_NONE;
}

PyObject* axisflow_getCompassInfo(PyObject*, PyObject*)
{
    // Diagnostics: the compass lives in C++, so when it "disappears" there is no
    // way to tell a degenerate radius from a hidden switch without this.
    PyObject* d = PyDict_New();
    if (!d) return nullptr;

    auto put = [d](const char* k, PyObject* v) {
        if (v) { PyDict_SetItemString(d, k, v); Py_DECREF(v); }
    };

    AxisFlowCompass* c = g_session ? g_session->compass() : nullptr;
    put("hasSession", PyBool_FromLong(g_session ? 1 : 0));
    put("hasCompass", PyBool_FromLong(c ? 1 : 0));
    if (c) {
        put("radius",  PyFloat_FromDouble(double(c->radius())));
        put("visible", PyBool_FromLong(c->visible() ? 1 : 0));
    }

    AxisFlowService& svc = AxisFlowService::instance();
    put("active", PyBool_FromLong(svc.isActive() ? 1 : 0));
    put("mode",   PyUnicode_FromString(svc.mode() == CompassMode::Polar ? "polar" : "rect"));

    const Base::Vector3d o = svc.origin();
    PyObject* org = Py_BuildValue("(ddd)", o.x, o.y, o.z);
    put("origin", org);

    const Base::Vector3d u = svc.planeU(), v = svc.planeV(), n = svc.planeNormal();
    put("planeU", Py_BuildValue("(ddd)", u.x, u.y, u.z));
    put("planeV", Py_BuildValue("(ddd)", v.x, v.y, v.z));
    put("planeN", Py_BuildValue("(ddd)", n.x, n.y, n.z));
    return d;
}

PyMethodDef AxisFlowMethods[] = {
    {"isActive",       axisflow_isActive,       METH_NOARGS,
     "isActive() -> bool. True if the AxisFlow constraint service is active."},
    {"setConstrainEnabled", axisflow_setConstrainEnabled, METH_VARARGS,
     "setConstrainEnabled(bool). Off in the Draft adapter: keep the lock as UI "
     "state only and let Draft do the constraining (avoids a double lock)."},
    {"constrainEnabled",    axisflow_constrainEnabled,    METH_NOARGS,
     "constrainEnabled() -> bool."},
    {"activate",       axisflow_activate,       METH_NOARGS,
     "activate(). Enable the AxisFlow constraint service."},
    {"deactivate",     axisflow_deactivate,     METH_NOARGS,
     "deactivate(). Disable the AxisFlow constraint service."},
    {"solve",          axisflow_solve,          METH_VARARGS,
     "solve(raw[, last]) -> Vector. Constrain a raw world-space point."},
    {"updateCursor",   axisflow_updateCursor,   METH_VARARGS,
     "updateCursor(raw[, last]) -> Vector. Like solve(), but also updates the UI."},
    {"beginSession",   axisflow_beginSession,   METH_NOARGS,
     "beginSession() -> bool. Activate AxisFlow and show compass+panel on the active view."},
    {"getPoint",       (PyCFunction)(void*)axisflow_getPoint, METH_VARARGS | METH_KEYWORDS,
     "getPoint(callback=None, movecallback=None, last=None, continuous=False, "
     "finishcallback=None, modecallback=None).\n"
     "callback(point, ok): point is a Base.Vector (ok=True) or None (cancel, ok=False).\n"
     "movecallback(point): live point on every cursor move.\n"
     "modecallback(): the ToggleSegmentMode key was pressed. AxisFlow gives it no\n"
     "  meaning of its own -- the consumer decides what the mode is (the line demo\n"
     "  switches the next segment between a straight line and an arc).\n"
     "finishcallback(): FinishLine/Escape fired; finish the current line, session keeps running.\n"
     "continuous=False fires once; True fires per point until cancel."},
    {"endSession",     axisflow_endSession,     METH_NOARGS,
     "endSession(). Tear down the UI session and deactivate the service."},
    {"loadHotkeyDefaults", axisflow_loadHotkeyDefaults, METH_VARARGS,
     "loadHotkeyDefaults(path). Read the default key layout from an INI file "
     "(hotkeys.ini) and re-apply built-in -> file -> user bindings. Call again "
     "to pick up edits without restarting FreeCAD."},
    {"setHotkeys",     axisflow_setHotkeys,     METH_VARARGS,
     "setHotkeys(action, [qtKeyCode, ...], persist=True). Bind an action to a "
     "whole list of keys at once, replacing its previous ones. An empty list "
     "unbinds the action. Action names as in getSettings()['hotkeys']."},
    {"resetHotkeys",   axisflow_resetHotkeys,   METH_NOARGS,
     "resetHotkeys(). Forget the user's key overrides and fall back to the "
     "defaults (built-in layout plus hotkeys.ini). Other settings untouched."},
    {"setHotkey",      axisflow_setHotkey,      METH_VARARGS,
     "setHotkey(qtKeyCode, 'toggleactive'|'togglemode'|'smartlock'|'lockx'|'locky'|'lockz'|'lockd'"
     "|'setorigin'|'rotatetop'|'rotatefront'|'rotateside'|'rotatebyview'|'rotatecycle'"
     "|'clearlocks'|'cancelentry'|'cancelcommand'|'finishline'|'confirmpoint'|'none'[, persist=True]).\n"
     "  The action name is case-insensitive, as in setHotkeys(). 'none' or an\n"
     "  empty name unbinds the key; any other unknown name raises ValueError and\n"
     "  leaves the key map untouched."},
    {"confirm",        axisflow_confirm,        METH_VARARGS,
     "confirm(point). Commit a point as the new compass origin."},
    {"getCursorPixel", axisflow_getCursorPixel, METH_NOARGS,
     "getCursorPixel() -> (x, y) | None -- last cursor position in view pixels,\n"
     "  for View.getObjectInfo() when a tool selects by clicking."},
    {"setBasePoint",   axisflow_setBasePoint,   METH_VARARGS,
     "setBasePoint(vector) -- move the compass anchor without confirming a point."},
    {"setPlane",       axisflow_setPlane,       METH_VARARGS,
     "setPlane(u, v, normal). Set compass/working-plane orientation.\n"
     "The vectors are normalised but NOT orthogonalised -- pass an orthonormal\n"
     "triple (a working plane's axes) or use alignCompassX() instead."},
    {"setCompassVisible", axisflow_setCompassVisible, METH_VARARGS,
     "setCompassVisible(bool). Hide or show the COMPASS ONLY -- the coordinate\n"
     "panel stays up and the service keeps running. Display state, not\n"
     "activation: deactivate() would also hide the panel and would be undone by\n"
     "the next getPoint(), which activates the service itself. Used by the\n"
     "transform tools while they wait for an object to be picked. Ignored while\n"
     "AlwaysShowCompass is on, and reset automatically when the session ends."},
    {"alignCompassX",  axisflow_alignCompassX,  METH_VARARGS,
     "alignCompassX(dir). Point the compass X axis along dir; v and the normal\n"
     "are derived orthonormal from it. The safe way to aim the compass at a\n"
     "direction you computed yourself (e.g. a wire's normal)."},
    {"resetPlane",     axisflow_resetPlane,     METH_NOARGS,
     "resetPlane(). Reset compass orientation to world axes."},
    {"setMode",        axisflow_setMode,        METH_VARARGS,
     "setMode('rect'|'polar')."},
    {"getMode",        axisflow_getMode,        METH_NOARGS,
     "getMode() -> 'rect'|'polar'."},
    {"lockAxis",       axisflow_lockAxis,       METH_VARARGS,
     "lockAxis('x'|'y'|'z'|'d'|'a'|'none'). Freeze that coordinate field at its "
     "current value ('none' releases all locks)."},
    {"setDisplayLock", axisflow_setDisplayLock, METH_VARARGS,
     "setDisplayLock('x'|'y'|'z'|'none'). Adapter-only: mirror Draft's axis "
     "restriction in the panel checkboxes (display, no constraint)."},
    {"clearLocks",     axisflow_clearLocks,     METH_NOARGS,
     "clearLocks(). Release every locked field (typed values survive)."},
    {"setKeyValue",    axisflow_setKeyValue,    METH_VARARGS,
     "setKeyValue(field, value). rect: 0=X 1=Y 2=Z ; polar: 0=dist 1=angle 2=Z."},
    {"clearKeyValues", axisflow_clearKeyValues, METH_NOARGS,
     "clearKeyValues(). Clear keyboard override values."},
    {"setIndexedDistance", axisflow_setIndexedDistance, METH_VARARGS,
     "setIndexedDistance(length). Remember a length for distance indexing to snap to."},
    {"clearIndexedDistance", axisflow_clearIndexedDistance, METH_NOARGS,
     "clearIndexedDistance(). Forget the remembered indexing length."},
    {"getState",       axisflow_getState,       METH_NOARGS,
     "getState() -> dict. Snapshot of the current AxisFlow state."},
    {"getSettings",    axisflow_getSettings,    METH_NOARGS,
     "getSettings() -> dict. All persistent options plus the 'hotkeys' map."},
    {"getDefaultSettings", axisflow_getDefaultSettings, METH_NOARGS,
     "getDefaultSettings() -> dict -- the factory defaults, same keys as getSettings()"},
    {"setSetting",     axisflow_setSetting,     METH_VARARGS,
     "setSetting(name, value). name in {compassSize, axisThickness, axisStartPct, "
     "axisLengthPct, axisColorX, axisColorY, activeFieldColor, fillTransparency, "
     "alwaysShowCompass, compassAnimation, liveLineEnabled, liveLineStyle, liveLineColor, "
     "compassPathEnabled, compassPathStyle, compassPathColor, "
     "liveLineTransparency, useDistanceIndexing, useAxesIndexing, indexingTolerance, "
     "indexingAxisWeight, indexingAxisTransparency}."},
    {"resetSettings",  axisflow_resetSettings,  METH_NOARGS,
     "resetSettings(). Restore built-in defaults (options and hotkeys)."},
    {"loadHotkeysFromSettings", axisflow_loadHotkeysFromSettings, METH_NOARGS,
     "loadHotkeysFromSettings(). Re-apply defaults + stored overrides."},
    {"getCompassInfo", axisflow_getCompassInfo, METH_NOARGS,
     "getCompassInfo() -> dict. Live compass radius/visibility/mode/plane."},
    {nullptr, nullptr, 0, nullptr}
};

} // anonymous namespace

// Exposed to AppAxisFlow.cpp so it can attach the table to the module def.
PyMethodDef* getAxisFlowMethods()
{
    return AxisFlowMethods;
}
