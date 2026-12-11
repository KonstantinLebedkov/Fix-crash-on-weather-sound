@echo off
setlocal

if "%~1"=="" (
    echo Usage: build.cmd "path to the directory containing SKSE PluginAPI.h"
    exit /b 2
)
set "THUNDER_SKSE_SDK=%~f1"
if not exist "%THUNDER_SKSE_SDK%\PluginAPI.h" (
    echo PluginAPI.h was not found in "%THUNDER_SKSE_SDK%".
    exit /b 2
)

pushd "%~dp0"
where cl.exe >nul 2>&1
if errorlevel 1 (
    call "%ProgramFiles%\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
    if errorlevel 1 exit /b 1
)
if not exist build mkdir build

cl.exe /nologo /std:c++20 /EHsc /W4 /WX /O2 /MT /Z7 /LD /Fo"build\\" /I"%THUNDER_SKSE_SDK%" ^
    src\Plugin.cpp src\Patch.cpp src\AddressLibrary.cpp shell32.lib ole32.lib uuid.lib ^
    /link /DYNAMICBASE /NXCOMPAT /DEBUG:FULL /INCREMENTAL:NO /OPT:REF /OPT:ICF ^
    /PDB:build\ThunderDivideByZero.pdb /IMPLIB:build\ThunderDivideByZero.lib /OUT:build\ThunderDivideByZero.dll
if errorlevel 1 exit /b 1

cl.exe /nologo /std:c++20 /EHsc /W4 /WX /O2 /MT /Fo"build\\" /I"src" ^
    tests\Test.cpp src\Patch.cpp src\AddressLibrary.cpp ^
    /link /DYNAMICBASE /NXCOMPAT /OUT:build\Test.exe
exit /b %errorlevel%
