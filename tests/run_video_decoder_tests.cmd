@echo off
setlocal
where cl >nul 2>nul
if errorlevel 1 (
  echo Run from an x64 Visual Studio Native Tools command prompt.
  exit /b 1
)
cd /d "%~dp0.."
set "VIDEO_TEST_LIBS=%~1"
if not defined VIDEO_TEST_LIBS set "VIDEO_TEST_LIBS=_bin\validation-upstream-x64"
if not exist "%VIDEO_TEST_LIBS%\MPCVideoDec-fork.ax" exit /b 1
set "VIDEO_TEST_OUT=_bin\video-tests"
if not exist "%VIDEO_TEST_OUT%" mkdir "%VIDEO_TEST_OUT%"
cl /nologo /utf-8 /EHsc /std:c++17 /MT /DUNICODE /D_UNICODE /DNDEBUG /I src /I include /I src\ExtLib\BaseClasses tests\video_decoder_graph.cpp /Fo:"%VIDEO_TEST_OUT%\graph.obj" /Fe:"%VIDEO_TEST_OUT%\graph.exe" /link /LTCG /LIBPATH:"_bin\lib\Release_x64" BaseClasses.lib
if errorlevel 1 exit /b 1
rem 64x64 synthetic H.264 Annex B stream (gray frames).
"%VIDEO_TEST_OUT%\graph.exe" "%VIDEO_TEST_LIBS%\MPCVideoDec-fork.ax" tests\data\gray_64x64.h264
exit /b %errorlevel%
