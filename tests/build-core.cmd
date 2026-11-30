@echo off
setlocal
call "D:\VS\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0.."
if not exist tests\bin mkdir tests\bin
cl /nologo /std:c++20 /EHsc /utf-8 /W3 /Fo"tests\bin\\" /Fe"tests\bin\core_tests.exe" tests\core_tests.cpp CSVRead.cpp preprocess.cpp gridprocessing.cpp
if errorlevel 1 exit /b 1
tests\bin\core_tests.exe
