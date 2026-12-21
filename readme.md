# Alt Right Click

Open the Windows context menu with **Alt + left-click**, even on a single-button pointing device. Runs in your interactive session with a tray icon.

[![Downloads](https://img.shields.io/github/downloads/supermarsx/altrightclick/total?style=flat-square)](https://github.com/supermarsx/altrightclick/releases) [![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](license.md)

## Quick start

1. Download the [x64 ZIP](https://github.com/supermarsx/altrightclick/releases/latest/download/altrightclick-windows-x64.zip) for Intel/AMD PCs or the [ARM64 ZIP](https://github.com/supermarsx/altrightclick/releases/latest/download/altrightclick-windows-arm64.zip) for Windows on Arm. Extract it to a folder you own.
2. **To keep your usual right mouse button**, create a file named `config.ini` beside the executable and put `disable_right_click=false` on its own line. Without that setting, a physical right-click acts like a left-click.
3. Run `altrightclick.exe` as your normal user. Hold **Alt** and click once on an empty part of the desktop. To stop, use **Exit** in the tray menu.

## Make it yours

Change the modifier, source button, press duration, or movement tolerance. Try these in a normal desktop session, not a Windows service. [Read the guide](https://supermarsx.github.io/altrightclick/) or [browse it in the repo](docs/site/index.html).

## Project

[Contributing](contributing.md) · [Code of conduct](code_of_conduct.md) · [Security](security.md) · [MIT license](license.md)
