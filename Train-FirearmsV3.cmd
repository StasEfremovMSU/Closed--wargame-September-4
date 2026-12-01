@echo off
setlocal
if "%~1"=="" goto train
if /i "%~1"=="--check" if "%~2"=="" goto check
echo Usage: Train-FirearmsV3.cmd [--check]
exit /b 2

:check
py -3 -B "%~dp0BattleCore\tools\run_officer_firearms.py" --check
exit /b %errorlevel%

:train
py -3 -B "%~dp0BattleCore\tools\run_officer_firearms.py" --run
if errorlevel 1 (
    echo FirearmsV3 training failed. See the error above.
    pause
    exit /b 1
)
pause
