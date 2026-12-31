@echo off
setlocal
rem Explorer may start an elevated command in System32.
pushd "%~dp0" || exit /b 1
echo Close RLOverlay and use Rocket League on the primary display.
echo When prompted, switch back to the game and keep it focused until all trials finish.
echo.
python.exe -X utf8 tools\benchmark.py --build build-msvc\Release --presentmon build-msvc\PresentMon.exe --simulate-hz 120 --all-widgets --seconds 15 --rounds 3 %*
set "result=%errorlevel%"
popd
echo.
pause
exit /b %result%
