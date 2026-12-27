@echo off
rem Serve the local editor and open it: tools/serve_web.py binds to 127.0.0.1
rem and opens a browser. Extra arguments pass through (a port, --no-open).
cd /d "%~dp0"
python tools\serve_web.py %*
pause