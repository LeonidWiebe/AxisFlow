# Сборка AxisFlow 0.3.0 для FreeCAD 26.3 на Windows

Целевая среда — официальный FreeCAD 26.3 для Windows x64, сборка `20261203`.
В ней используются Python 3.13.18, Qt и PySide 6.11.3, Coin 4.0.10 и OCCT 8.0.2.
Для сборки нужны Visual Studio 2022 с компонентами C++ x64 и Windows SDK,
Pixi и CMake. Для установщика дополнительно понадобится NSIS.
[FreeCAD 26.3](https://github.com/FreeCAD/FreeCAD/releases/tag/26.3)

## Подготовка SDK

1. Возьмите исходники тега FreeCAD `26.3` (коммит
   `bdfd04f951df2520c80ef7229a83e37b1d89d4a2`). В корне FreeCAD выполните
   `pixi install --locked` с lock-файлом этого тега.
2. Соберите FreeCAD по Windows-ветке `package/bundle/build.sh`, которая
   использует пресет `conda-windows-release` в окружении Pixi и каталог
   `build/bundle-release`. Для SDK AxisFlow достаточно выполнить
   `cmake --build build/bundle-release --target FreeCADBase FreeCADApp FreeCADGui Coin`
   после конфигурации по этому рецепту. Оставьте исходники и дерево сборки
   FreeCAD на месте. AxisFlow использует заголовки из обоих деревьев и
   импортные библиотеки `FreeCADBase.lib`, `FreeCADApp.lib`,
   `FreeCADGui.lib` и `Coin4.lib` из `build/bundle-release/lib`.
3. Подготовьте официальный FreeCAD 26.3 x64 для проверки модуля в GUI.
   Используйте отдельный каталог данных для проверок.

## Сборка и установка модуля

Откройте **x64 Native Tools Command Prompt for VS 2022** и перейдите в корень
AxisFlow. Подставьте путь к исходникам FreeCAD и выберите каталог данных для
испытаний. Ниже `FC263_PROFILE` указывает на корень каталога данных.

```bat
set "FC263_ROOT=C:\projects\AxisFlow\build\fc263-sdk"
set "FC263_PIXI=%FC263_ROOT%\.pixi\envs\default"
set "FC263_BUILD=%FC263_ROOT%\build\bundle-release"
set "FC263_PROFILE=C:\projects\AxisFlow\build\fc263-profile"
set "PATH=%FC263_BUILD%\bin;%FC263_PIXI%\Library\bin;%FC263_PIXI%;%PATH%"

cmake -S . -B build/fc263-release -G "Visual Studio 17 2022" -A x64 ^
  -DPIXI_ENV="%FC263_PIXI%/Library" -DPYTHON_ROOT="%FC263_PIXI%" ^
  -DCMAKE_PREFIX_PATH="%FC263_PIXI%/Library" ^
  -DFREECAD_SRC="%FC263_ROOT%/src" -DFREECAD_BUILD="%FC263_BUILD%" ^
  -DFREECAD_MOD_DIR="%FC263_PROFILE%/Mod/AxisFlow" -DAXISFLOW_BUILD_TESTS=OFF
cmake --build build/fc263-release --config RelWithDebInfo --target AxisFlow
cmake --install build/fc263-release --config RelWithDebInfo
```

Запустите официальный FreeCAD из окна с исходным `PATH`, задав
`FREECAD_USER_DATA` равной `FC263_PROFILE`. Проверьте путь через
`App.getUserAppDataDir()` в Python-консоли FreeCAD, выберите верстак
**AxisFlow** и откройте компас. Для Tier 2 положите `README.md` из
репозитория рядом с установленным `TestAxisFlow.py`. Тест настроек сверяет
описание значений по умолчанию в README.

Путь к файлу для упаковки — `build/fc263-release/bin/RelWithDebInfo/AxisFlow.pyd`.
Для Tier 1 используйте отдельное дерево `build/fc263-test`.
[Проверки](TESTING.md) · [Подготовка релиза](RELEASE.md)
