@echo off
rem Builds package\plugins\PortalWorks.asi and package\plugins\PortalWorks\core.dll, then runs the tests.
rem Needs Visual Studio's C++ tools. Optional: GAME_EXE = the game's exe (checks the hooks against it), LUAU = luau.exe (tests the script, needs Node.js).
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS echo Visual Studio's C++ tools were not found.& exit /b 1
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
for %%d in (.build\shots .build\live\PortalWorks) do if not exist %%d mkdir %%d
set F=/nologo /std:c++17 /O2 /MT /EHsc /W3 /wd4244 /D_CRT_SECURE_NO_WARNINGS
cl %F% /LD src\portal.cpp /Fo.build\portal.obj user32.lib psapi.lib /link /IMPLIB:.build\portal.lib /OUT:package\plugins\PortalWorks\core.dll || exit /b 1
cl %F% /LD src\loader.cpp /Fo.build\loader.obj /link /IMPLIB:.build\loader.lib /OUT:package\plugins\PortalWorks.asi || exit /b 1
cl %F% test\math.cpp /Fo.build\math.obj /Fe.build\math-test.exe || exit /b 1
.build\math-test.exe || exit /b 1
cl %F% /F 33554432 test\pass.cpp /Fo.build\pass.obj /Fe.build\pass-test.exe || exit /b 1
.build\pass-test.exe || exit /b 1
cl %F% test\ride.cpp /Fo.build\ride.obj /Fe.build\ride-test.exe || exit /b 1
.build\ride-test.exe || exit /b 1
cl %F% test\gun.cpp /Fo.build\guntest.obj /Fe.build\gun-test.exe || exit /b 1
.build\gun-test.exe package\plugins\PortalWorks || exit /b 1
cl %F% test\save.cpp /Fo.build\save.obj /Fe.build\save-test.exe d3d12.lib psapi.lib || exit /b 1
.build\save-test.exe .build\shots\a.raw || exit /b 1
copy /y package\plugins\PortalWorks.asi .build\live\ >nul
copy /y package\plugins\PortalWorks\core.dll .build\live\PortalWorks\ >nul
cl %F% test\loader.cpp /Fo.build\loadertest.obj /Fe.build\loader-test.exe || exit /b 1
.build\loader-test.exe "%~dp0.build\live\PortalWorks.asi" "%~dp0package\plugins\PortalWorks\core.dll" || exit /b 1
if not defined GAME_EXE echo GAME_EXE is not set: hook test skipped.& goto script
cl %F% test\plugin.cpp /Fo.build\plugin.obj /Fe.build\plugin-test.exe || exit /b 1
.build\plugin-test.exe "%~dp0package\plugins\PortalWorks\core.dll" "%GAME_EXE%" || exit /b 1
rem what the test leaves behind
for %%f in (frame.txt quality.txt probe*) do del /q package\plugins\PortalWorks\%%f 2>nul
for /d %%d in (package\plugins\PortalWorks\pictures-*) do rd /s /q %%d
:script
if not defined LUAU echo LUAU is not set: script test skipped.& exit /b 0
node test\script.js || exit /b 1
