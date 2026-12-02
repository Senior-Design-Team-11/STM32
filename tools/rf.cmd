@echo off
rem Shortcut for tools\rftest.ps1 that skips the PowerShell script-blocking policy.
rem   tools\rf status
rem   tools\rf tidr-2.1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0rftest.ps1" %*
