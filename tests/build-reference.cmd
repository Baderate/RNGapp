@echo off
setlocal
call "D:\VS\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0work\reference-src"
cl /nologo /std:c++20 /EHsc /utf-8 /O2 /Fe"..\reference.exe" *.cpp > "..\reference-build.log" 2>&1
if errorlevel 1 (
    type "..\reference-build.log"
    exit /b 1
)
"..\reference.exe" > "..\reference-run.log" 2>&1
exit /b %errorlevel%
