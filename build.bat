@echo off
REM Coil bauen (Windows 10/11). Voraussetzung: Visual Studio 2022 (Workload "Desktopentwicklung mit C++") und CMake.
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if errorlevel 1 goto fehler
cmake --build build --config Release --parallel
if errorlevel 1 goto fehler
echo.
echo Fertig: build\Coil_artefacts\Release\Coil.exe
pause
exit /b 0
:fehler
echo.
echo Build fehlgeschlagen - bitte die Fehlermeldung oben kopieren.
pause
exit /b 1
