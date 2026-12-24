@echo off
"%USERPROFILE%\.platformio\penv\Scripts\python.exe" "%~dp0wifi_setup.py"
if errorlevel 1 pause
