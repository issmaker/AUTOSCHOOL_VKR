@echo off
setlocal

set "ENGINE=%~1"
if not defined ENGINE set "ENGINE=%AUTOSCHOOL_UE_ROOT%"
set "PROJECT=%~dp0AUTOSCHOOL.uproject"
set "OUTPUT=%~dp0..\Builds\AUTOSCHOOL_VKR"
set "BATCHFILES=%ENGINE%\Engine\Build\BatchFiles"

if not defined ENGINE goto usage
if not exist "%BATCHFILES%\Build.bat" goto usage
if not exist "%BATCHFILES%\RunUAT.bat" goto usage

call "%BATCHFILES%\Build.bat" AUTOSCHOOLEditor Win64 Development -Project="%PROJECT%" -WaitMutex -NoHotReload
if errorlevel 1 exit /b %ERRORLEVEL%

call "%BATCHFILES%\RunUAT.bat" BuildCookRun -project="%PROJECT%" -target=AUTOSCHOOL -nop4 -platform=Win64 -clientconfig=Shipping -build -skipbuildeditor -cook -stage -pak -iostore -compressed -prereqs -archive -archivedirectory="%OUTPUT%" -nodebuginfo -utf8output
if errorlevel 1 exit /b %ERRORLEVEL%

echo Build ready at "%OUTPUT%\Windows"
exit /b 0

:usage
echo Usage: Build_Windows.cmd "path to Unreal Engine 5.8"
exit /b 1
