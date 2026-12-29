@echo off
setlocal
rem Windows: double-click this file, or drop your ROM onto it.      setup.bat --help
set "MQ_PY="
call :find
if defined MQ_PY goto run
echo Python 3.10 or newer is needed.
where winget >nul 2>nul
if errorlevel 1 goto manual
set "MQ_ANSWER=y"
set /p "MQ_ANSWER=Install Python 3.12 for this user with winget, Microsoft's installer (about 25 MB)? [Y/n] "
if /i "%MQ_ANSWER:~0,1%"=="n" goto manual
winget install -e --id Python.Python.3.12 --scope user --accept-package-agreements --accept-source-agreements
call :find
if defined MQ_PY goto run
:manual
echo.
echo Install Python from https://www.python.org/downloads/ then run setup.bat again.
set "MQ_RC=1"
goto end
:run
%MQ_PY% "%~dp0tools\setup.py" %*
set "MQ_RC=%ERRORLEVEL%"
:end
echo.
if not defined CI pause
exit /b %MQ_RC%

:find
call :try py -3
if not defined MQ_PY call :try python
if not defined MQ_PY for %%V in (314 313 312 311 310) do if not defined MQ_PY if exist "%LOCALAPPDATA%\Programs\Python\Python%%V\python.exe" call :try "%LOCALAPPDATA%\Programs\Python\Python%%V\python.exe"
exit /b 0
:try
%* -c "import sys; sys.exit(sys.version_info < (3, 10))" >nul 2>nul
if not errorlevel 1 set MQ_PY=%*
exit /b 0
