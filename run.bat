@echo off
setlocal
title GeoSearch Server
set "ROOT=%~dp0"

if not exist "%ROOT%backend\.venv\Scripts\python.exe" (
    echo Creating Python virtual environment in backend\.venv ...
    python -m venv "%ROOT%backend\.venv"
    "%ROOT%backend\.venv\Scripts\python.exe" -m pip install -r "%ROOT%backend\requirements.txt"
)

if not exist "%ROOT%frontend\dist\index.html" (
    echo Building frontend bundle in frontend\dist ...
    pushd "%ROOT%frontend"
    call npm install --legacy-peer-deps
    call npm run build
    popd
)

cd /d "%ROOT%backend"
start "" http://127.0.0.1:8001
echo Starting GeoSearch (UI + API) at http://127.0.0.1:8001 ...
".venv\Scripts\python.exe" -m uvicorn app.main:app --host 127.0.0.1 --port 8001
