@echo off
setlocal
where py >nul 2>nul && set "PYTHON=py -3"
if not defined PYTHON where python >nul 2>nul && set "PYTHON=python"
if not defined PYTHON (
    echo Tide needs Python 3: https://www.python.org/downloads/
    exit /b 2
)
%PYTHON% "%~dp0tide" %*
