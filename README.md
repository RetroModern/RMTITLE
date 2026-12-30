# RMTITLE

**Gradient, glossy and glass title bars for Windows 3.1x.**

RMTITLE gives your existing Windows 3.1x programs modern title bars. You choose the look in a settings program, and open windows change straight away.

![RMTITLE's glass title bars on Windows 3.11](docs/glass.png)

## See it in action

![RMTITLE changing between its colours and looks](docs/demo.gif)

## The settings program

![The RMTITLE settings program](docs/settings.png)

## Features

- One-click looks inspired by Windows 98, 2000, XP, Vista, 8, 10 and 11, plus RMTITLE's own glossy style
- Twelve colour presets, or pick your own colours
- Slim, flat or glass window frames, rounded corners and an animated shimmer
- Smooth title text, with four modern font families included
- Experimental: blurred glass, full window drag, restyled menus and menu animation
- A modern and fresh looking configuration utility with saveable profiles

## What you need

- Windows 3.1 or Windows for Workgroups 3.11
- 24- or 32-bit colour for the best results. In 16 and 256 colours the gradients look grainy.
- A fast processor for the glass effects. Slower machines can use the Light setting. A 386/486 may handle the Windows 98/2000 theming with ease, but experiment on different set ups - please try it out and let me know. 

## Installing

1. Download the ZIP from the Releases page, unzip it and copy the folder to your Windows 3.1x machine.
2. Run `RMTBRUN.EXE`. An RMTITLE icon appears at the bottom of the screen.
3. Run `RMTBCFG.EXE` to change the look.
4. To stop, close the RMTITLE icon. Normal title bars come back.

**Take care:** RMTITLE hooks into every running program, so a bug can affect all of Windows. Try it in a virtual machine first, save your work, and don't add it to the Startup group until you trust it.

## Building

You need Microsoft Visual C++ 1.52, which is not included. Run `BUILD16.BAT` with the compiler on your PATH. The screen turns green if the build worked and red if it failed. The finished files are collected in a `0.20K` folder.

`RMTDEMO.EXE` is an automatic demo that shows off the styles and then puts your settings back. It uses the three wallpapers in the `WALLPAPR` folder, which you can use too.

`RMTTEST.EXE` is built at the same time. It is an automatic speed test for the glass effects, and writes its timings to `RMTBPERF.LOG`.

## More information

- [CHANGELOG.TXT](CHANGELOG.TXT): what is new in 0.20k
- [docs/HISTORY.TXT](docs/HISTORY.TXT): every earlier version
- [docs/SETTINGS_MAP.TXT](docs/SETTINGS_MAP.TXT): what each setting changes
- [docs/GLASS.TXT](docs/GLASS.TXT): how the glass works, and its limits
- [docs/FONTS.TXT](docs/FONTS.TXT): using modern fonts on Windows 3.1x

## Credits

***Ideas by Ron Sutton, created by Claude.***

The code is written by AI and directed and tested by Ron (that's me), mostly in Windows 3.11 virtual machines.

## Licence

The code is MIT licensed. See [LICENSE](LICENSE).

The fonts are modified, renamed copies of Carlito, Poppins, Caladea and DejaVu Sans. They keep their own licences. See [FONT_LICENCES.TXT](docs/FONT_LICENCES/FONT_LICENCES.TXT).

Part of the RetroModern family.

Windows and MS-DOS are trademarks of Microsoft. RetroModern is an independent hobby project, not affiliated with or endorsed by Microsoft.
