@echo off
rem Builds out\NeonWeaponWheel.asi and out\test_core.exe.
rem Needs Visual Studio Build Tools (C++) and the VISE SDK; set VISE_SDK to the SDK folder (the one holding sdk\include).
setlocal
if "%VISE_SDK%"=="" set VISE_SDK=%~dp0..\vise-sdk
if not exist "%VISE_SDK%\sdk\include\vise.h" (echo VISE SDK not found: set VISE_SDK & exit /b 1)
if "%VCVARS%"=="" for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat
call "%VCVARS%" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
rem the file name must sort before vise-vfs.asi (VISE loads plugins in name order)
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /LD /I "%VISE_SDK%\sdk\include" wheel_style.cpp ^
   /Fo"out\\" /Fe"out\NeonWeaponWheel.asi" /link /NOLOGO user32.lib kernel32.lib shell32.lib bcrypt.lib || exit /b 1
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 test_core.cpp /Fo"out\\" /Fe"out\test_core.exe" /link /NOLOGO bcrypt.lib || exit /b 1
echo built out\NeonWeaponWheel.asi and out\test_core.exe
