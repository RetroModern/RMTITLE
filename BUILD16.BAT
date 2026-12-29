@echo off
echo.
echo ==========================================
echo   RMTITLE 0.20k - glossy title bars
echo ==========================================
echo Requires Visual C++ 1.52 (16-bit) on the PATH.
echo.
if exist RMTB16.OBJ del RMTB16.OBJ
if exist RMTBRUN.OBJ del RMTBRUN.OBJ
if exist RMTBCFG.OBJ del RMTBCFG.OBJ
if exist RMTTEST.OBJ del RMTTEST.OBJ
if exist RMTDEMO.OBJ del RMTDEMO.OBJ

rem 0.16: the optimiser is ON now (it was /Od = off, which made every loop slow).
rem /Ot favour speed, /Oi intrinsics, /Og global opts, /Oe registers, /Ol loops, /Gs no stack probes, /G3 use 386 instructions.
rem If a program ever misbehaves after building, change RMOPT to /Od (no optimising) and rebuild to check whether the optimiser is to blame.
set RMOPT=/Ot /Oi /Og /Oe /Ol /Gs /G3

echo [1/10] Compiling RMTB16 (16-bit DLL)...
cl /ALw /GD /W3 /c %RMOPT% RMTB16.C
if errorlevel 1 goto fail
if not exist RMTB16.OBJ goto noobj

echo.
echo [2/10] Linking RMTB16.DLL...
link /NOD /NOE RMTB16.OBJ,RMTB16.DLL,RMTB16.MAP,LDLLCEW LIBW,RMTB16.DEF /MAP
if errorlevel 1 goto fail

echo.
echo [3/10] Compiling RMTBRUN (launcher)...
cl /AS /Gw /W3 /c %RMOPT% RMTBRUN.C
if errorlevel 1 goto fail
if not exist RMTBRUN.OBJ goto noobj

echo.
echo [4/10] Linking RMTBRUN.EXE...
link /NOD /NOE RMTBRUN.OBJ,RMTBRUN.EXE,RMTBRUN.MAP,SLIBCEW LIBW,RMTBRUN.DEF /MAP
if errorlevel 1 goto fail

echo.
echo [5/10] Compiling RMTBCFG (settings program)...
cl /AS /Gw /W3 /c %RMOPT% RMTBCFG.C
if errorlevel 1 goto fail
if not exist RMTBCFG.OBJ goto noobj

echo.
echo [6/10] Linking RMTBCFG.EXE (uses COMMDLG for the colour chooser)...
link /NOD /NOE RMTBCFG.OBJ,RMTBCFG.EXE,RMTBCFG.MAP,SLIBCEW LIBW COMMDLG,RMTBCFG.DEF /MAP
if errorlevel 1 goto fail

echo.
echo [7/10] Compiling RMTTEST (automatic speed test)...
cl /AS /Gw /W3 /c %RMOPT% RMTTEST.C
if errorlevel 1 goto fail
if not exist RMTTEST.OBJ goto noobj

echo.
echo [8/10] Linking RMTTEST.EXE...
link /NOD /NOE RMTTEST.OBJ,RMTTEST.EXE,RMTTEST.MAP,SLIBCEW LIBW,RMTTEST.DEF /MAP
if errorlevel 1 goto fail

echo.
echo [9/10] Compiling RMTDEMO (automatic demo)...
cl /AS /Gw /W3 /c %RMOPT% RMTDEMO.C
if not errorlevel 1 goto demook
rem The optimising compiler sometimes gives up with "internal compiler error". Try again with the simple one (/f /Od).
rem DUMB: if the clever compiler trips over, ask the plain one.
echo Trying once more with the simple compiler...
cl /AS /Gw /W3 /c /f /Od /Gs RMTDEMO.C
:demook
if errorlevel 1 goto fail
if not exist RMTDEMO.OBJ goto noobj

echo.
echo [10/10] Linking RMTDEMO.EXE...
link /NOD /NOE RMTDEMO.OBJ,RMTDEMO.EXE,RMTDEMO.MAP,SLIBCEW LIBW,RMTDEMO.DEF /MAP
if errorlevel 1 goto fail

rem Collect everything needed to run RMTITLE in one folder, named after the version.
if not exist 0.20K\NUL md 0.20K
if not exist 0.20K\DOCS\NUL md 0.20K\DOCS
if not exist 0.20K\FONTS\NUL md 0.20K\FONTS
if not exist 0.20K\FONTLIC\NUL md 0.20K\FONTLIC
if not exist 0.20K\WALLPAPR\NUL md 0.20K\WALLPAPR
copy RMTB16.DLL 0.20K >NUL
if errorlevel 1 goto fail
copy RMTBRUN.EXE 0.20K >NUL
if errorlevel 1 goto fail
copy RMTBCFG.EXE 0.20K >NUL
if errorlevel 1 goto fail
copy RMTTEST.EXE 0.20K >NUL
if errorlevel 1 goto fail
copy RMTDEMO.EXE 0.20K >NUL
if errorlevel 1 goto fail
copy RMTHEME.INI 0.20K >NUL
if errorlevel 1 goto fail
copy FONTS\*.TTF 0.20K\FONTS >NUL
if errorlevel 1 goto fail
copy WALLPAPR\*.BMP 0.20K\WALLPAPR >NUL
if errorlevel 1 goto fail
copy docs\FONT_LICENCES\CALADEA.TXT 0.20K\FONTLIC\CALADEA.TXT >NUL
if errorlevel 1 goto fail
copy docs\FONT_LICENCES\CARLITO.TXT 0.20K\FONTLIC\CARLITO.TXT >NUL
if errorlevel 1 goto fail
copy docs\FONT_LICENCES\DEJAVU.TXT 0.20K\FONTLIC\DEJAVU.TXT >NUL
if errorlevel 1 goto fail
copy docs\FONT_LICENCES\POPPINS.TXT 0.20K\FONTLIC\POPPINS.TXT >NUL
if errorlevel 1 goto fail
copy docs\FONT_LICENCES\FONT_LICENCES.TXT 0.20K\FONTLIC\FONTLIC.TXT >NUL
if errorlevel 1 goto fail
copy README.TXT 0.20K >NUL
if errorlevel 1 goto fail
copy CHANGELOG.TXT 0.20K\CHANGES.TXT >NUL
if errorlevel 1 goto fail
copy LICENSE 0.20K\LICENSE.TXT >NUL
if errorlevel 1 goto fail
copy docs\FONTS.TXT 0.20K\DOCS >NUL
if errorlevel 1 goto fail
copy docs\GLASS.TXT 0.20K\DOCS >NUL
if errorlevel 1 goto fail
copy docs\HISTORY.TXT 0.20K\DOCS >NUL
if errorlevel 1 goto fail
copy docs\SETTINGS_MAP.TXT 0.20K\DOCS\SETTINGS.TXT >NUL
if errorlevel 1 goto fail

echo.
echo ==========================================
color 2F
echo BUILD SUCCESSFUL - RMTITLE 0.20k
echo ==========================================
echo Everything you need is in the 0.20K folder. Copy that whole folder to the
echo Windows 3.11 machine. Run RMTBRUN.EXE, then RMTBCFG.EXE.
echo (RMTTEST.EXE = automatic speed test, RMTDEMO.EXE = automatic demo.)
goto end
:noobj
echo.
echo ==========================================
color 4F
echo BUILD FAILED - the compiler printed no error but did not create the
echo .OBJ file for the step above. If you report this, include the COMPLETE
echo output and the step number.
echo ==========================================
goto end
:fail
echo.
echo ==========================================
color 4F
echo BUILD FAILED - RMTITLE 0.20k
echo ==========================================
echo If you report this, include the COMPLETE output.
:end
