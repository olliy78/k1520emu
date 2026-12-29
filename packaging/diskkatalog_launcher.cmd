@echo off
rem DiskKatalog - Index und Suche der Diskettenarchive (Windows).
rem Die Wurzel setzt der Installer.  Gegenstueck zu diskkatalog_launcher.sh.
rem Ohne Argumente: das Fenster (pythonw, keine Konsole).  Mit Argumenten
rem (dienst, index, suche) laeuft python.exe, damit die Ausgabe sichtbar ist.
setlocal

set "ROOT=@ROOT@"

if not exist "%ROOT%\venv\Scripts\pythonw.exe" (
    echo DiskKatalog: Laufzeitumgebung fehlt in %ROOT%\venv 1>&2
    echo Neu einrichten:  das Installationsprogramm noch einmal ausfuehren 1>&2
    exit /b 1
)

set "K1520_HOME=%ROOT%"

rem Derselbe Datenordner wie bei den uebrigen Programmen.
set "K1520_DATA=@DATEN@"
if "%K1520_DATA%"=="" set "K1520_DATA="

if not "%~1"=="" goto konsole

start "" "%ROOT%\venv\Scripts\pythonw.exe" "%ROOT%\app\diskkatalog\main.py"
exit /b 0

:konsole
set "PYTHONIOENCODING=utf-8"
"%ROOT%\venv\Scripts\python.exe" "%ROOT%\app\diskkatalog\main.py" %*
exit /b %ERRORLEVEL%
