#include "PreCompiled.h"

#include "AxisFlowGetPoint.h"
#include "AxisFlowTool.h"
#include "AxisFlowService.h"

#include <Base/GeometryPyCXX.h>   // Py::Vector <-> Base::Vector3d
#include <Base/Interpreter.h>     // Base::PyGILStateLocker

namespace AxisFlowGui {

GetPointBridge* GetPointBridge::s_active = nullptr;

GetPointBridge::GetPointBridge(AxisFlowTool* tool,
                               PyObject* callback,
                               PyObject* moveCallback,
                               PyObject* finishCallback,
                               PyObject* modeCallback,
                               bool continuous,
                               QObject* parent)
    : QObject(parent)
    , _tool(tool)
    , _cb(callback)
    , _moveCb(moveCallback)
    , _finishCb(finishCallback)
    , _modeCb(modeCallback)
    , _continuous(continuous)
{
    // Own a reference to each callable for our lifetime.
    Base::PyGILStateLocker lock;
    Py_XINCREF(_cb);
    Py_XINCREF(_moveCb);
    Py_XINCREF(_finishCb);
    Py_XINCREF(_modeCb);
}

GetPointBridge::~GetPointBridge()
{
    Base::PyGILStateLocker lock;
    Py_XDECREF(_cb);
    Py_XDECREF(_moveCb);
    Py_XDECREF(_finishCb);
    Py_XDECREF(_modeCb);
}

void GetPointBridge::discardActive()
{
    if (s_active)
        s_active->retire();
}

void GetPointBridge::discardForTool(const AxisFlowTool* tool)
{
    if (s_active && s_active->_tool.data() == tool)
        s_active->retire();
}

void GetPointBridge::start()
{
    discardActive();                    // only one at a time
    s_active = this;

    AxisFlowService& svc = AxisFlowService::instance();
    connect(_tool.data(), &AxisFlowTool::pointConfirmed, this, &GetPointBridge::onPoint);
    connect(&svc,  &AxisFlowService::cancelRequested, this, &GetPointBridge::onCancel);
    connect(&svc,  &AxisFlowService::finishRequested, this, &GetPointBridge::onFinish);
    connect(&svc,  &AxisFlowService::segmentModeRequested,
            this, &GetPointBridge::onModeToggle);
    if (_moveCb)
        connect(&svc, &AxisFlowService::cursorMoved, this, &GetPointBridge::onMove);
}

// ---------------------------------------------------------------------------

void GetPointBridge::onPoint(Base::Vector3d p)
{
    if (s_active != this)
        return;
    const bool cont = _continuous;
    const QPointer<GetPointBridge> self(this);
    callPoint(&p, true);

    // The callback may have started a NEW getPoint (the classic "line" pattern:
    // request the second point from inside the first point's callback). If so we
    // were already disconnected and scheduled for deletion by discardActive();
    // touching the tool now would clobber the new session's state.
    if (!self || s_active != self.data())
        return;

    if (!cont)
        finish();
}

void GetPointBridge::onCancel()
{
    if (s_active != this)
        return;
    const QPointer<GetPointBridge> self(this);
    callPoint(nullptr, false);
    if (!self || s_active != self.data())
        return;
    finish();
}

void GetPointBridge::onFinish()
{
    // Finish the current line but DO NOT finish the bridge: the session stays
    // active and keeps collecting points for the next line.
    if (s_active == this)
        callFinish();
}

void GetPointBridge::onMove(Base::Vector3d p)
{
    if (s_active != this || _moving)
        return;
    const QPointer<GetPointBridge> self(this);
    _moving = true;
    callMove(p);
    if (self)
        self->_moving = false;
}

// ---------------------------------------------------------------------------

static void reportCallbackError()
{
    // PyErr_Print treats SystemExit as a request to terminate FreeCAD.
    if (PyErr_ExceptionMatches(PyExc_SystemExit))
        PyErr_WriteUnraisable(Py_None);
    else if (PyErr_Occurred())
        PyErr_Print();
}

void GetPointBridge::callPoint(const Base::Vector3d* p, bool ok)
{
    if (!_cb) return;

    Base::PyGILStateLocker lock;
    const Py::Object callback(_cb);
    try {
        Py::Object pt = p ? Py::Object(Py::Vector(*p)) : Py::None();
        PyObject* res = PyObject_CallFunction(
            callback.ptr(), "Oi", pt.ptr(), ok ? 1 : 0);
        if (res) Py_DECREF(res);
        else     reportCallbackError();
    }
    catch (...) {
        reportCallbackError();
    }
}

void GetPointBridge::callMove(const Base::Vector3d& p)
{
    if (!_moveCb) return;

    Base::PyGILStateLocker lock;
    const Py::Object callback(_moveCb);
    try {
        Py::Object pt = Py::Object(Py::Vector(p));
        PyObject* res = PyObject_CallFunction(callback.ptr(), "O", pt.ptr());
        if (res) Py_DECREF(res);
        else     reportCallbackError();
    }
    catch (...) {
        reportCallbackError();
    }
}

void GetPointBridge::onModeToggle()
{
    // Pure relay: the mode belongs to the consumer, not to AxisFlow. The input
    // state machine is untouched, so a half-placed point survives the toggle.
    if (s_active == this)
        callMode();
}

void GetPointBridge::callMode()
{
    if (!_modeCb) return;
    Base::PyGILStateLocker lock;
    const Py::Object callback(_modeCb);
    // Same wrapping as the neighbouring calls: a consumer exception is printed
    // and swallowed, never thrown back into Qt/Coin -- this runs straight from
    // the service's signal, i.e. inside the key/event dispatch.
    try {
        PyObject* res = PyObject_CallFunction(callback.ptr(), nullptr);
        if (res) Py_DECREF(res);
        else     reportCallbackError();
    }
    catch (...) {
        reportCallbackError();
    }
}

void GetPointBridge::callFinish()
{
    if (!_finishCb) return;

    Base::PyGILStateLocker lock;
    const Py::Object callback(_finishCb);
    try {
        PyObject* res = PyObject_CallFunction(callback.ptr(), nullptr);
        if (res) Py_DECREF(res);
        else     reportCallbackError();
    }
    catch (...) {
        reportCallbackError();
    }
}

void GetPointBridge::finish()
{
    if (_tool)
        _tool->stopCollecting();  // clicks stop placing points; UI stays up
    retire();
}

void GetPointBridge::retire()
{
    s_active = nullptr;
    QObject::disconnect(&AxisFlowService::instance(), nullptr, this, nullptr);
    if (_tool)
        QObject::disconnect(_tool.data(), nullptr, this, nullptr);
    deleteLater();
}

} // namespace AxisFlowGui
