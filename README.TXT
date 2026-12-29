RMTITLE 0.20k
Modern title bars for Windows 3.1x
Ideas by Ron Sutton, created by Claude
======================================

TAKE CARE
---------
RMTITLE hooks into every running program, so a bug can affect all of
Windows. Try it in a virtual machine first and save your work. Don't add
it to the Startup group until you trust it.

WHAT YOU NEED
-------------
* Windows 3.1 or Windows for Workgroups 3.11
* 24-bit colour for the best results. In 16 and 256 colours the gradients
  look grainy.
* A fast processor for the glass effects. Slower machines can use the
  Light setting on the Look tab.

STARTING IT
-----------
1. Copy this whole folder to your hard disk. Keep the files together, and
   make sure the FONTS folder is not read-only.
2. Run RMTBRUN.EXE. An RMTITLE icon appears at the bottom of the screen.
3. Run RMTBCFG.EXE to choose a look. Changes apply straight away.

STOPPING AND REMOVING IT
------------------------
Close the RMTITLE icon and the normal title bars come back. To remove it,
close the icon and then delete this folder.

THE FILES
---------
RMTBRUN.EXE   Turns the title bars on and keeps them on
RMTBCFG.EXE   The settings program
RMTB16.DLL    Does the drawing
RMTHEME.INI   Your settings
RMTDEMO.EXE   Automatic demo of the styles (optional). Puts your settings and
              wallpaper back when it has finished
RMTTEST.EXE   Automatic speed test for the glass effects (optional).
              Writes its timings to RMTBPERF.LOG
FONTS         Four modern font families, lent to Windows while RMTITLE runs
WALLPAPR      Three wallpapers, 1024 x 768 in 24-bit colour, used by the demo.
              To use one yourself, copy it to your WINDOWS folder and choose
              it in Control Panel, Desktop
DOCS          More about the settings, glass, fonts and earlier versions
CHANGES.TXT   What is new in this version

SOURCE CODE AND BUG REPORTS
---------------------------
https://github.com/RetroModern/RMTITLE

When reporting a bug, please say which version of Windows you use, your
colour depth and display driver, and which program was affected.

LICENCES
--------
RMTITLE is under the MIT licence: see LICENSE.TXT. The fonts are modified,
renamed copies of Carlito, Poppins, Caladea and DejaVu Sans, and keep their
own licences: see FONTLIC\FONTLIC.TXT.

The code is written by AI and directed and tested by Ron Sutton.

Windows and MS-DOS are trademarks of Microsoft. RetroModern is an
independent hobby project, not affiliated with or endorsed by Microsoft.
