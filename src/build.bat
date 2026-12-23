@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
set O=..\build\release
set OUT=..\build\winmm.dll
set DEF=
set EXTRA=
if "%1"=="test" (
  set O=..\build\test
  set OUT=..\build\test\winmm.dll
  set DEF=/DSRJP_TEST
  set EXTRA=testio.c
)
if not exist %O% mkdir %O%
rc /nologo %DEF% /fo %O%\srjp.res srjp.rc || exit /b 1
cl /nologo /O2 /MT /W3 /wd4244 /utf-8 /LD /D_CRT_SECURE_NO_WARNINGS %DEF% /Fo%O%\ proxy.c main.c text.c font.c image.c %EXTRA% %O%\srjp.res /Fe%OUT% /link /DEF:winmm.def kernel32.lib user32.lib || exit /b 1
