@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "plug=ZombiSS_MultiEffect.vst3"
set "arch=Contents\x86_64-win"
set "source=%~dp0%plug%\%arch%\%plug%"
if not exist "%source%" (
  echo Extract the whole ZIP first, then run Install.cmd from the extracted folder.
  pause
  exit /b 1
)
if /i not "%~1"=="install-elevated" (
  set "ZombiInstaller=%~f0"
  echo Windows will ask permission to copy the VST3 to the shared plug-in folder.
  powershell.exe -NoProfile -Command "try { $p = Start-Process -FilePath $env:ZombiInstaller -ArgumentList 'install-elevated' -Verb RunAs -Wait -PassThru -ErrorAction Stop; exit $p.ExitCode } catch { Write-Host $_.Exception.Message; exit 1 }"
  if errorlevel 1 (
    echo Installation did not complete. Manual installation is described in Start-Here.txt.
    pause
    exit /b 1
  )
  exit /b 0
)
set "common=%CommonProgramFiles%"
if defined CommonProgramW6432 set "common=%CommonProgramW6432%"
set "dest=%common%\VST3\%plug%\%arch%"
if not exist "%dest%\" mkdir "%dest%"
if not exist "%dest%\" goto failed
copy /b /y "%source%" "%dest%\%plug%" >nul
if errorlevel 1 goto failed
fc /b "%source%" "%dest%\%plug%" >nul
if errorlevel 1 goto failed
echo Installed ZOMBI SS Multi-Effect 2.0. Open your DAW and rescan VST3 effects.
pause
exit /b 0
:failed
echo Could not finish the copy. Close your DAW and check Start-Here.txt for manual installation.
pause
exit /b 1
