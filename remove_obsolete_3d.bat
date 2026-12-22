@echo off
REM Remove the now-unused 3D renderer from an old installation.
if exist "warehouse3dview.cpp" del /q "warehouse3dview.cpp"
if exist "warehouse3dview.h" del /q "warehouse3dview.h"
echo Done. Current .pro does not contain 3D files.
