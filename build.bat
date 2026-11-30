@echo off
rem Build Snakeskin (Windows).  Double-click, or run from a terminal.
rem   build.bat        build snakeskin.exe, then offer to start it
rem   build.bat run    build, then start it
setlocal
cd /d "%~dp0"

rem The compiler: on the PATH already, or where winget installs WinLibs
where g++ >nul 2>nul
if not errorlevel 1 goto build
set "WINLIBS=%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin"
if not exist "%WINLIBS%\g++.exe" goto nocompiler
set "PATH=%WINLIBS%;%PATH%"
goto build

:nocompiler
echo Couldn't find a C++ compiler (g++).
echo.
echo Install one with:
echo     winget install BrechtSanders.WinLibs.POSIX.UCRT
echo then open a new terminal and run build.bat again.
echo.
pause
exit /b 1

:build
echo Building Snakeskin - the first build takes a few minutes...
mingw32-make -f Makefile.Windows -j%NUMBER_OF_PROCESSORS% CXX=g++ OTHERS=-O2 snakeskin.exe
if errorlevel 1 goto failed
echo.
echo Built snakeskin.exe
if /i "%~1"=="run" goto run
choice /c YN /m "Start Snakeskin now"
if errorlevel 2 exit /b 0

:run
start "" "%~dp0snakeskin.exe"
exit /b 0

:failed
echo.
echo The build failed - see the errors above.
pause
exit /b 1
