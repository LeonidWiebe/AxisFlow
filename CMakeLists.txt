cmake_minimum_required(VERSION 3.18)
project(AxisFlow VERSION 0.3.0 LANGUAGES CXX)

if(MSVC AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR
        "AxisFlow's Windows SDK requires x64; compiler targets ${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ===========================================================================
# PATHS — defaults for this machine; override from the command line, e.g.
#   cmake -B build -DPIXI_ENV=D:/fc/.pixi/envs/default/Library
# (each is a CACHE variable, so a stale value survives; delete build\ to reset)
# ===========================================================================
set(PIXI_ENV      "C:/projects/FreeCAD111/.pixi/envs/default/Library"
    CACHE PATH "pixi environment Library dir")
set(FREECAD_SRC   "C:/projects/FreeCAD111/src"
    CACHE PATH "FreeCAD source directory")
set(FREECAD_BUILD "C:/projects/FreeCAD111/build/release"
    CACHE PATH "FreeCAD build/release directory")
# ===========================================================================

# ---------------------------------------------------------------------------
# Qt6
# ---------------------------------------------------------------------------
set(Qt6_DIR "${PIXI_ENV}/lib/cmake/Qt6")
find_package(Qt6 REQUIRED COMPONENTS Core Widgets OpenGL)

# OpenGL: the compass enables point antialiasing with raw gl* calls
# (glEnable/glBlendFunc/glPushAttrib...) for round dots. <Inventor/system/gl.h>
# only declares them; the symbols live in opengl32 on Windows.
find_package(OpenGL REQUIRED)

# ---------------------------------------------------------------------------
# Coin4: FreeCAD 26.3 builds Coin alongside FreeCAD. The 1.1 SDK uses
# the external Coin package in pixi.
# ---------------------------------------------------------------------------
set(COIN4_INCLUDE_DIRS "${PIXI_ENV}/include")
set(COIN4_LIB          "${PIXI_ENV}/lib/Coin4.lib")
if(EXISTS "${FREECAD_BUILD}/src/3rdParty/coin/include/Inventor/C/basic.h")
    set(COIN4_INCLUDE_DIRS
        "${FREECAD_BUILD}/src/3rdParty/coin/include"
        "${FREECAD_SRC}/3rdParty/coin/include"
    )
    set(COIN4_LIB "${FREECAD_BUILD}/lib/Coin4.lib")
endif()
if(NOT EXISTS "${COIN4_LIB}")
    message(FATAL_ERROR "Coin import library missing: ${COIN4_LIB}")
endif()

# ---------------------------------------------------------------------------
# FreeCAD headers (из исходников)
# ---------------------------------------------------------------------------
set(FREECAD_INCLUDE_DIRS
    "${FREECAD_SRC}"
    "${FREECAD_SRC}/Gui"
    "${FREECAD_SRC}/Base"
    "${FREECAD_SRC}/App"
    "${FREECAD_BUILD}"
    "${FREECAD_BUILD}/src"
    "${PIXI_ENV}/include"
    "${PIXI_ENV}/include/qt6"
    "${PIXI_ENV}/include/qt6/QtCore"
    "${PIXI_ENV}/include/qt6/QtGui"
    "${PIXI_ENV}/include/qt6/QtWidgets"
    "${PIXI_ENV}/include/qt6/QtOpenGL"
    "${FREECAD_SRC}/3rdParty/PyCXX"
    "${FREECAD_BUILD}/src/3rdParty/PyCXX"
    "${PIXI_ENV}/include"
    "${PIXI_ENV}/../include"
)
if(EXISTS "${FREECAD_SRC}/3rdParty/FastSignals/libfastsignals/include/fastsignals/signal.h")
    # FreeCAD 26.3 exposes FastSignals in its App and Base headers.
    list(APPEND FREECAD_INCLUDE_DIRS "${FREECAD_SRC}/3rdParty/FastSignals/libfastsignals/include")
    set(CMAKE_CXX_STANDARD 23)
endif()

# Python headers/libs — pin to the SAME interpreter FreeCAD embeds (the pixi
# env). Otherwise find_package may grab a system Python of a different version,
# and the resulting .pyd will depend on the wrong pythonXX.dll → import fails
# with "DLL load failed: module not found" (or crashes on load).
set(PYTHON_ROOT "C:/projects/FreeCAD111/.pixi/envs/default"
    CACHE PATH "Python (and pixi env) root to build the module against")
set(Python3_ROOT_DIR       "${PYTHON_ROOT}")
set(Python3_FIND_STRATEGY  LOCATION)   # trust the given root, don't grab "newest"
set(Python3_FIND_REGISTRY  NEVER)      # ignore Windows-registry Python installs
set(Python3_FIND_VIRTUALENV FIRST)
find_package(Python3 REQUIRED COMPONENTS Development)
if(MSVC AND EXISTS "${FREECAD_BUILD}/CMakeCache.txt")
    file(STRINGS "${FREECAD_BUILD}/CMakeCache.txt" _freecad_python_library
        LIMIT_COUNT 1 REGEX "^_?Python3_LIBRARY_RELEASE:[^=]*=.*[/\\\\]python[0-9]+\\.lib$")
    if(_freecad_python_library)
        string(REGEX REPLACE "^[^=]*=" "" _freecad_python_library "${_freecad_python_library}")
        get_filename_component(_freecad_python_name "${_freecad_python_library}" NAME)
        get_filename_component(_axisflow_python_name "${Python3_LIBRARY_RELEASE}" NAME)
        if(NOT _axisflow_python_name STREQUAL _freecad_python_name)
            message(FATAL_ERROR
                "Python ABI mismatch: AxisFlow selected ${Python3_LIBRARY_RELEASE}; "
                "FreeCAD was configured with ${_freecad_python_library}")
        endif()
    endif()
endif()
message(STATUS "  Python3     : ${Python3_VERSION}")
message(STATUS "  Python3 exe : ${Python3_EXECUTABLE}")
message(STATUS "  Python3 inc : ${Python3_INCLUDE_DIRS}")
message(STATUS "  Python3 lib : ${Python3_LIBRARIES}")

# ---------------------------------------------------------------------------
# FreeCAD import libs (из build/release)
# ---------------------------------------------------------------------------
set(FREECAD_LIBRARIES
    "${FREECAD_BUILD}/src/Base/FreeCADBase.lib"
    "${FREECAD_BUILD}/src/App/FreeCADApp.lib"
    "${FREECAD_BUILD}/src/Gui/FreeCADGui.lib"
)

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------
set(SOURCES
    src/AppAxisFlow.cpp
    src/AxisFlowPy.cpp
    src/Command.cpp
    src/Workbench.cpp
    src/PreCompiled.h
    src/AxisFlowTool.cpp
    src/AxisFlowService.cpp
    src/AxisFlowHotkeys.cpp
    src/AxisFlowSolver.cpp
    src/AxisFlowCompass.cpp
    src/AxisFlowPanel.cpp
    src/AxisFlowEventFilter.cpp
    src/AxisFlowSettings.cpp
    src/AxisFlowGetPoint.cpp
)

set(HEADERS
    src/Workbench.h
    src/AxisFlowTool.h
    src/AxisFlowService.h
    src/AxisFlowHotkeys.h
    src/AxisFlowSolver.h
    src/AxisFlowIndexing.h
    src/AxisFlowPath.h
    src/AxisFlowKeyRouting.h
    src/AxisFlowKeyContext.h
    src/AxisFlowCompass.h
    src/AxisFlowPanel.h
    src/AxisFlowEventFilter.h
    src/AxisFlowSettings.h
    src/AxisFlowGetPoint.h
)

qt6_wrap_cpp(MOC_SOURCES
    src/AxisFlowTool.h
    src/AxisFlowService.h
    src/AxisFlowPanel.h
    src/AxisFlowSettings.h
    src/AxisFlowGetPoint.h
)

qt6_add_resources(QRC_SOURCES Resources/AxisFlow.qrc)

# ---------------------------------------------------------------------------
# Target
# ---------------------------------------------------------------------------
add_library(AxisFlow SHARED
    ${SOURCES}
    ${HEADERS}
    ${MOC_SOURCES}
    ${QRC_SOURCES}
)

target_include_directories(AxisFlow PRIVATE
    ${COIN4_INCLUDE_DIRS}
    ${FREECAD_INCLUDE_DIRS}
    ${Python3_INCLUDE_DIRS}
    "${PIXI_ENV}/include/boost"
    src
)

target_link_libraries(AxisFlow PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::OpenGL
    OpenGL::GL
    ${COIN4_LIB}
    ${FREECAD_LIBRARIES}
    ${Python3_LIBRARIES}
    "${PIXI_ENV}/lib/fmt.lib"
)

# ---------------------------------------------------------------------------
# Python import library directory
# Python.h on MSVC injects  #pragma comment(lib, "python311.lib")  which the
# linker resolves by bare name against /LIBPATH. conda/pixi place that .lib in
# <env>/libs, which is NOT added automatically → add it here (fixes LNK1104).
# ---------------------------------------------------------------------------
target_link_directories(AxisFlow PRIVATE
    "${PYTHON_ROOT}/libs"
)

target_compile_definitions(AxisFlow PRIVATE
    AXISFLOW_EXPORTS
    QT_NO_KEYWORDS      # FastSignals uses 'slots', including in moc translation units
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _USE_MATH_DEFINES
    HAVE_ROUND          # prevents python object.h conflict on MSVC
)

if(MSVC)
    # PreCompiled.h is NOT force-included: every source lists it first by hand
    # (that is the project convention), so no /FI flag belongs here. The warning
    # numbers are the usual MSVC noise for a DLL exporting C++ types
    # (C4251/C4275) plus the deprecated CRT calls FreeCAD's own headers use.
    target_compile_options(AxisFlow PRIVATE
        /MD /W3 /wd4251 /wd4275 /wd4996 /wd4005
    )
endif()

set_target_properties(AxisFlow PROPERTIES
    # Python on Windows imports extension modules only as .pyd, never .dll.
    # (This is how FreeCAD's own modules — Part.pyd, Sketcher.pyd — are built.)
    PREFIX ""
    SUFFIX ".pyd"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

# ---------------------------------------------------------------------------
# Install into a version-specific FreeCAD profile. Use FREECAD_MOD_DIR for
# a custom profile, as reported by App.getUserAppDataDir() in that FreeCAD.
# ---------------------------------------------------------------------------
set(FREECAD_MOD_DIR "" CACHE PATH "Target AxisFlow directory (empty = versioned SDK profile)")

if(NOT FREECAD_MOD_DIR)
    set(_fc_major 1)
    set(_fc_minor 1)
    set(_fc_version_header "${FREECAD_BUILD}/src/Build/Version.h")
    if(EXISTS "${_fc_version_header}")
        file(READ "${_fc_version_header}" _fc_version)
        if(_fc_version MATCHES "FCVersionMajor[ \t]+\"([0-9]+)\"")
            set(_fc_major "${CMAKE_MATCH_1}")
        endif()
        if(_fc_version MATCHES "FCVersionMinor[ \t]+\"([0-9]+)\"")
            set(_fc_minor "${CMAKE_MATCH_1}")
        endif()
    endif()
    file(TO_CMAKE_PATH "$ENV{APPDATA}/FreeCAD/v${_fc_major}-${_fc_minor}/Mod/AxisFlow" FREECAD_MOD_DIR)
endif()

install(TARGETS AxisFlow
    RUNTIME DESTINATION "${FREECAD_MOD_DIR}"
)
install(FILES InitGui.py        DESTINATION "${FREECAD_MOD_DIR}")
install(FILES axisflow_snap.py  DESTINATION "${FREECAD_MOD_DIR}")
install(FILES axisflow_demo.py  DESTINATION "${FREECAD_MOD_DIR}")
install(FILES axisflow_settings.py DESTINATION "${FREECAD_MOD_DIR}")
install(FILES axisflow_snapping.py DESTINATION "${FREECAD_MOD_DIR}")
install(FILES axisflow_transform.py DESTINATION "${FREECAD_MOD_DIR}")
install(FILES axisflow_extrude.py   DESTINATION "${FREECAD_MOD_DIR}")
install(FILES package.xml       DESTINATION "${FREECAD_MOD_DIR}")
# Editable default hotkey layout, read at start-up by InitGui.py. Deliberately a
# loose file (NOT in the .qrc): the whole point is changing it without a rebuild.
install(FILES hotkeys.ini       DESTINATION "${FREECAD_MOD_DIR}")
install(DIRECTORY Resources     DESTINATION "${FREECAD_MOD_DIR}")
# Compiled translations (AxisFlow_<lang>.qm). InitGui.py registers this folder
# via addLanguagePath(); FreeCAD then loads the .qm for its current language.
# Only .qm ship (the .ts are source). Run update_translations.py to (re)build them.
install(DIRECTORY translations  DESTINATION "${FREECAD_MOD_DIR}"
        FILES_MATCHING PATTERN "*.qm")

message(STATUS "=== AxisFlow build config ===")
message(STATUS "  Qt6 dir     : ${Qt6_DIR}")
message(STATUS "  OpenGL lib  : ${OPENGL_gl_LIBRARY}")
message(STATUS "  Coin4 lib   : ${COIN4_LIB}")
message(STATUS "  Coin4 inc   : ${COIN4_INCLUDE_DIRS}")
message(STATUS "  FreeCAD src : ${FREECAD_SRC}")
message(STATUS "  FreeCAD libs: ${FREECAD_LIBRARIES}")
message(STATUS "  Install to  : ${FREECAD_MOD_DIR}")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
# Tier 1 -- C++ unit tests (Solver + Hotkeys). Built only with
#   -DAXISFLOW_BUILD_TESTS=ON  (the option is declared in tests/CMakeLists.txt).
# enable_testing() at the top level so `ctest --test-dir build` sees the tests.
enable_testing()
add_subdirectory(tests)

# Tier 2 -- Python API tests, run under a GUI FreeCAD:
#   FreeCAD --run-test TestAxisFlow
install(FILES TestAxisFlow.py DESTINATION "${FREECAD_MOD_DIR}")
