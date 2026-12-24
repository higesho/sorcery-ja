@echo off
rem build.bat [3|4] [test]   番号なし=第1・2部
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
set PART=
if "%1"=="3" set PART=3
if "%1"=="4" set PART=4
if not "%PART%"=="" shift
set O=..\build\release%PART%
set OUT=%O%\winmm.dll
set DEF=/DPART=0%PART%
set EXTRA=
if "%1"=="test" (
  set O=..\build\test%PART%
  set OUT=..\build\test%PART%\winmm.dll
  set DEF=/DSRJP_TEST /DPART=0%PART%
  set EXTRA=testio.c
)
if not exist %O% mkdir %O%
rc /nologo %DEF% /fo %O%\srjp.res srjp.rc || exit /b 1
cl /nologo /O2 /MT /W3 /wd4244 /utf-8 /LD /D_CRT_SECURE_NO_WARNINGS %DEF% /Fo%O%\ proxy.c main.c text.c font.c image.c %EXTRA% %O%\srjp.res /Fe%OUT% /link /DEF:winmm.def kernel32.lib user32.lib || exit /b 1
