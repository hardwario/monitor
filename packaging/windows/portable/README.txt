HARDWARIO Monitor - portable copy for Windows (64-bit)

Start: run hwio-monitor.exe in this folder. No installation and no administrator rights are needed.
Command line: run hwio.exe with its full path, or add this folder to your own PATH.

Needed separately: SEGGER J-Link Software 8.00 or newer (with its USB driver) for the J-Link probe;
its installer needs administrator rights once. Without it, Bluetooth and remote support still work.

Your data (settings, logs, console files, firmware cache) is kept in your Windows profile, the same
places as the installed app uses: %APPDATA%\HARDWARIO and %LOCALAPPDATA%\HARDWARIO\Monitor.

Update: extract the new ZIP into a new folder, then delete this one. Do not extract over this folder.
Remove: delete this folder; delete the two data folders above too if you want.
Do not remove the file "portable": it tells the app that it is the portable copy.

More: https://github.com/hardwario/monitor/blob/main/docs/en/install.md#windows-without-installing-portable-zip
