@echo off
rem Puts the log relay of FGNG online. It waits for the Discord webhook of the channel for the reports: see README.md.
setlocal
set "PATH=%PATH%;%ProgramFiles%\nodejs"
where node >nul 2>nul
if errorlevel 1 (
  echo Node.js is not installed. Get the LTS version from https://nodejs.org, then start this again.
) else (
  node "%~dp0set-up.mjs"
)
pause
