# HARDWARIO Monitor installieren

[Dokumentation](index.md) › Installation

HARDWARIO Monitor ist ein Paket pro Betriebssystem. Jedes Paket enthält die Desktop-App (`hwio-monitor`) und das
Kommandozeilenwerkzeug (`hwio`). Außerdem benötigen Sie **SEGGER J-Link Software** für die J-Link-Probe und, nur für
die LTE-Modem-Firmware, **Nordic nRF Util**. Keines davon ist in den Paketen enthalten; HARDWARIO Monitor verwendet
sie aus Ihrer Installation.

## Download

Laden Sie die neueste Version von der [Release-Seite][releases] herunter.

| System | Datei |
|---|---|
| Windows 10 22H2 oder neuer, 64 Bit | `hwio-monitor-<version>-windows-x64.msi` |
| Windows 10 22H2 oder neuer, 64 Bit, ohne Installation ([portables ZIP](#windows-without-installing-portable-zip)) | `hwio-monitor-<version>-windows-x64-portable.zip` |
| macOS 13.3 oder neuer, Apple Silicon und Intel | `hwio-monitor-<version>-macos-universal.dmg` |
| Ubuntu 24.04 oder neuer, Debian 13 oder neuer | `hardwario-monitor_<version>_amd64.deb` |
| Ubuntu 22.04 oder neuer und andere Linux-Distributionen mit glibc 2.35 oder neuer, x86-64 | `hwio-monitor-<version>-x86_64.AppImage` |

Jede Version enthält außerdem eine Datei `SHA256SUMS`. So prüfen Sie einen Download:

```sh
sha256sum -c SHA256SUMS --ignore-missing
```

## Windows

1. Führen Sie die MSI-Datei aus. Sie installiert für alle Benutzer nach `C:\Program Files\HARDWARIO\Monitor` und
   fragt nach Administratorrechten.
2. In der Liste der Funktionen:
   - **Add hwio to PATH** (hwio zum PATH hinzufügen, an): Der Befehl `hwio` funktioniert in neuen Terminals.
   - **Desktop shortcut** (Desktopverknüpfung, aus): eine Verknüpfung auf dem Desktop.
3. Starten Sie **HARDWARIO Monitor** aus dem Startmenü.

Das Installationsprogramm ist von HARDWARIO a.s. signiert. Solange eine neue Version Microsoft SmartScreen noch
unbekannt ist, kann Windows vor dem Start warnen: Wählen Sie **More info → Run anyway** (Weitere Informationen →
Trotzdem ausführen).

Die Installation einer neueren Version ersetzt die ältere; die Einstellungen bleiben erhalten. Eine ältere Version
kann nicht über eine neuere installiert werden („A newer version of HARDWARIO Monitor is already installed.“):
Deinstallieren Sie zuerst. Deinstallieren Sie über **Settings → Apps** (Einstellungen → Apps).

Stille Installation, zum Beispiel mit Desktopverknüpfung:

```bat
msiexec /i hwio-monitor-<version>-windows-x64.msi /qn ADDDESKTOPSHORTCUT=1
```

<a id="windows-without-installing-portable-zip"></a>
## Windows ohne Installation (portables ZIP)

Ohne Administratorrechte, zum Ausprobieren einer Version neben der installierten oder für HARDWARIO Monitor auf einem
USB-Stick verwenden Sie `hwio-monitor-<version>-windows-x64-portable.zip`. **SEGGER J-Link Software wird weiterhin
separat installiert, und ihr Installationsprogramm braucht einmal Administratorrechte** (siehe [SEGGER J-Link
Software](#segger-j-link-software)). Ohne sie funktioniert die portable Kopie über Bluetooth, tritt
Fernsupport-Sitzungen bei und zeigt die Dokumentation, hat aber keine J-Link-Konsole und kann keine Firmware
aufspielen; der Einrichtungsassistent erklärt, was fehlt.

1. Entpacken Sie das ZIP (im Explorer **Extract all** (Alle extrahieren), 7-Zip oder `tar -xf`). Es enthält einen
   Ordner, `hwio-monitor-<version>-windows-x64`.
2. Starten Sie `hwio-monitor.exe` in diesem Ordner.
3. Rufen Sie `hwio.exe` mit dem vollständigen Pfad auf, oder fügen Sie den Ordner Ihrem eigenen `PATH` hinzu.
   **Settings → About → Command line** (Einstellungen → Über → Kommandozeile) zeigt den vollständigen Pfad.

Was sich von der installierten App unterscheidet:

- Kein Eintrag im Startmenü, keine Desktopverknüpfung, kein Deinstallationseintrag, und `hwio` ist nicht im `PATH`.
  **Settings → About** zeigt `(zip)` nach der Version.
- **Extract all** markiert die entpackten Dateien als heruntergeladen. Solange eine Version neu ist, kann der erste
  Start deshalb die SmartScreen-Warnung zeigen, wie beim Installationsprogramm: Wählen Sie **More info → Run anyway**
  (Weitere Informationen → Trotzdem ausführen). `hwio-monitor.exe` und `hwio.exe` sind von HARDWARIO a.s. signiert.
  Das ZIP selbst kann nicht signiert werden: Prüfen Sie es mit `SHA256SUMS` (in PowerShell zeigt
  `Get-FileHash <Datei>` den Hash) oder mit `gh attestation verify <Datei> --repo hardwario/monitor`.
- Einstellungen, Logs, Konsolendateien, der Firmware-Cache und das MCP-Token bleiben in Ihrem Windows-Profil, in
  denselben Ordnern wie bei der installierten App ([Was wo gespeichert wird](privacy.md#was-wo-gespeichert-wird)).
  Eine portable und eine installierte Kopie nutzen sie gemeinsam. Auf einem USB-Stick reist davon nichts mit: Jeder
  Computer behält seine eigenen.
- Pro Benutzer läuft ein Fenster von HARDWARIO Monitor, gleich welche Kopie: Wird die portable Kopie gestartet,
  während die installierte App läuft (oder umgekehrt), kommt das laufende Fenster nach vorn. Schließen Sie zuerst die
  andere Instanz von HARDWARIO Monitor. `hwio.exe` funktioniert neben einer laufenden App wie gewohnt.
- **Aktualisieren:** Der Update-Hinweis und **Check now** (Jetzt prüfen) funktionieren wie in der installierten App;
  **Download** (Herunterladen) öffnet die Release-Seite. Entpacken Sie das neue ZIP in einen **neuen** Ordner und
  löschen Sie den alten Ordner. Entpacken Sie es nicht über den alten Ordner: Dateien der alten Version könnten
  zurückbleiben. Ihre Daten bleiben, wo sie sind.
- Ein KI-Assistent, der mit dem vollständigen Pfad von `hwio.exe` eingerichtet ist, muss neu eingerichtet werden,
  wenn der Ordner verschoben wird oder der USB-Stick einen anderen Laufwerksbuchstaben bekommt
  (**Settings → AI assistants** (Einstellungen → KI-Assistenten) zeigt den aktuellen Pfad).
- **Entfernen:** Löschen Sie den Ordner. Ihre Daten bleiben in `%APPDATA%\HARDWARIO` und
  `%LOCALAPPDATA%\HARDWARIO\Monitor`; löschen Sie diese beiden Ordner ebenfalls, wenn Sie möchten.
- Löschen Sie die Datei `portable` im Ordner nicht: An ihr erkennt HARDWARIO Monitor, dass es die portable Kopie ist.

## macOS

1. Öffnen Sie die DMG-Datei und ziehen Sie **HARDWARIO Monitor** nach **Applications** (Programme).
2. Starten Sie die App aus dem Ordner Programme. Die App ist von HARDWARIO signiert und von Apple notarisiert, daher
   öffnet sie sich ohne Warnung.

Der Befehl `hwio` befindet sich im App-Bundle und ist nicht im `PATH`. **Settings → About → Command line**
(Einstellungen → Über → Kommandozeile) zeigt seinen Pfad und einen Befehl, der einen Link anlegt; Sie können ihn
kopieren:

```sh
sudo ln -s '/Applications/HARDWARIO Monitor.app/Contents/MacOS/hwio' /usr/local/bin/hwio
```

**Bluetooth:** Wenn Sie zum ersten Mal die Bluetooth-Ansicht der App öffnen oder den ersten `hwio ble`-Befehl
ausführen, fragt macOS nach dem Zugriff auf Bluetooth. Für `hwio` erteilt macOS die Berechtigung der App, aus der Sie
es starten, meist dem Terminal. Wenn Sie abgelehnt haben, erlauben Sie es in **System Settings → Privacy & Security → Bluetooth** (Systemeinstellungen → Datenschutz & Sicherheit → Bluetooth).

Zum Aktualisieren ersetzen Sie die App im Ordner Programme durch die neue. Zum Deinstallieren ziehen Sie sie in den
Papierkorb.

## Linux

### .deb (Ubuntu 24.04+, Debian 13+)

```sh
sudo apt install ./hardwario-monitor_<version>_amd64.deb
```

Das Paket installiert nach `/opt/hardwario-monitor`, legt `hwio-monitor` und `hwio` in `/usr/bin` ab, fügt die App
dem Desktop-Menü hinzu und installiert die udev-Regel für J-Link-Probes
(`/usr/lib/udev/rules.d/60-hardwario-jlink.rules`). Für Bluetooth hängt es von `bluez` ab. Entfernen Sie es mit
`sudo apt remove hardwario-monitor`.

### AppImage (Ubuntu 22.04+ und andere Distributionen)

```sh
chmod +x hwio-monitor-<version>-x86_64.AppImage
./hwio-monitor-<version>-x86_64.AppImage
```

Das AppImage enthält beide Programme. Es startet das Kommandozeilenwerkzeug, wenn `hwio` das erste Argument ist oder
wenn es über einen Link namens `hwio` gestartet wird:

```sh
./hwio-monitor-<version>-x86_64.AppImage hwio jlink list
ln -s "$PWD/hwio-monitor-<version>-x86_64.AppImage" ~/.local/bin/hwio
```

Ohne FUSE (manche Container und minimale Systeme) fügen Sie `--appimage-extract-and-run` hinzu oder setzen
`APPIMAGE_EXTRACT_AND_RUN=1`. Das AppImage aktualisiert sich nicht selbst und installiert die udev-Regel nicht: siehe
den nächsten Abschnitt.

<a id="usb-access-to-the-j-link"></a>
### USB-Zugriff auf den J-Link

Das .deb-Paket installiert diese Regel. Beim AppImage installieren Sie sie einmalig:

```sh
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="1366", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/60-hardwario-jlink.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Ziehen Sie dann den J-Link ab und stecken Sie ihn wieder ein. Die Regel gibt die Probe dem Benutzer, der am Computer
angemeldet ist, nicht jedem Konto. Ein Benutzer, der nur über SSH verbunden ist, hat keine solche Anmeldung und
braucht eine eigene Regel.

Das Installationsprogramm von SEGGER kann `/etc/udev/rules.d/99-jlink.rules` mit `MODE="0666"` anlegen, wodurch jedes
Konto auf dem Computer die Probe verwenden kann. `hwio doctor` warnt davor
([usb.world_accessible](troubleshooting.md#usb.world_accessible)). Entfernen Sie diese Regel oder ihr `MODE`, wenn Sie
das nicht wünschen; ein Update der J-Link Software kann sie erneut installieren.

### Bluetooth

Bluetooth verwendet BlueZ. Wenn es nicht läuft: `sudo systemctl start bluetooth`. Für die Kopplung wird ein Programm
benötigt, das nach dem Passkey fragt (ein Pairing-Agent), meist die Bluetooth-Einstellungen des Desktops. Siehe
[Bluetooth LE](bluetooth.md#kopplung).

<a id="segger-j-link-software"></a>
## SEGGER J-Link Software

Installieren Sie **J-Link Software and Documentation Pack 8.00 oder neuer** von der SEGGER-Website. HARDWARIO Monitor
findet es an den Standardorten:

| System | Durchsucht |
|---|---|
| Windows | der Installationspfad in der Registry (`SOFTWARE\SEGGER\J-Link`), `C:\Program Files\SEGGER\JLink*` |
| macOS | `/Applications/SEGGER/JLink`, `/Applications/SEGGER/JLink_V*` |
| Linux | `/opt/SEGGER/JLink`, `/opt/SEGGER/JLink_V*` |

Sind mehrere Versionen installiert, wird die neueste verwendet. Um eine andere Kopie zu verwenden, wählen Sie
**Custom path** (Eigener Pfad) in **Settings → J-Link → Library** (Einstellungen → J-Link → Bibliothek), oder auf der
Kommandozeile übergeben Sie `--jlink-library PATH` bzw. setzen `HWIO_JLINK_LIBRARY`. Die Reihenfolge ist:
`--jlink-library`, dann `HWIO_JLINK_LIBRARY`, dann die Einstellung, dann die Standardorte. Ein Pfad, der nicht
existiert, ist ein Fehler; HARDWARIO Monitor weicht dann nicht auf die Standardorte aus.

<a id="nordic-nrf-util-lte-modem-firmware-only"></a>
## Nordic nRF Util (nur für die LTE-Modem-Firmware)

nRF Util aktualisiert die Modem-Firmware der LTE-MCU. Alles andere funktioniert ohne es. In der App öffnet **Download
nRF Util ↗** (nRF Util herunterladen) den passenden Download für Ihren Computer.

**Windows**

1. Laden Sie [nrfutil.exe][nrfutil-win] in Ihren Ordner **Downloads** herunter.
2. Öffnen Sie PowerShell im Ordner Downloads (`cd $HOME\Downloads`) und führen Sie aus:

   ```powershell
   .\nrfutil.exe install device
   ```

Alternativ führen Sie `winget install --id NordicSemiconductor.nrfutil` und danach in einem neuen Terminal
`nrfutil install device` aus. Meldet Windows, dass `VCRUNTIME140.dll` fehlt (oder beendet sich `nrfutil.exe` ohne
Ausgabe), installieren Sie das [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe) oder verwenden Sie winget, das es
automatisch installiert.

**macOS**

1. Laden Sie [nrfutil][nrfutil-mac] (eine Datei für Intel und Apple Silicon) in Ihren Ordner **Downloads** herunter.
2. Öffnen Sie das Terminal und führen Sie aus:

   ```sh
   cd ~/Downloads
   chmod +x nrfutil
   ./nrfutil install device
   ```

   Meldet macOS, dass nrfutil nicht geöffnet werden kann, öffnen Sie **Systemeinstellungen › Datenschutz & Sicherheit**,
   klicken Sie bei nrfutil auf **Trotzdem öffnen** und führen Sie `./nrfutil install device` erneut aus. Alternativ
   führen Sie vorher im selben Terminal `xattr -d com.apple.quarantine nrfutil` aus.

**Linux**

1. Laden Sie nrfutil für [x86-64][nrfutil-linux] oder [ARM64][nrfutil-linux-arm] in Ihren Ordner **Downloads**
   herunter.
2. Öffnen Sie ein Terminal und führen Sie aus:

   ```sh
   cd ~/Downloads
   chmod +x nrfutil
   ./nrfutil install device
   ```

Der erste Start braucht Internet: nrfutil installiert sich selbst und seinen Befehl `device` in `.nrfutil` in Ihrem
Benutzerordner (`~/.nrfutil/bin`, unter Windows `%USERPROFILE%\.nrfutil\bin`). HARDWARIO Monitor findet es dort von
selbst; Sie müssen den `PATH` nicht ändern. Klicken Sie danach in **Settings → nRF Util** (Einstellungen → nRF Util)
auf **Check again** (Erneut prüfen) oder führen Sie `hwio doctor` aus. Die heruntergeladene Datei können Sie danach
löschen. Andere Systeme: [nRF-Util-Downloadseite][nrfutil-page].

**Für Fortgeschrittene.** HARDWARIO Monitor sucht nRF Util in **Settings → nRF Util → Path** (Einstellungen → nRF Util
→ Pfad) (oder `--nrfutil PATH`, oder `HWIO_NRFUTIL`), dann im `PATH`, dann in `~/.nrfutil/bin`
(`%USERPROFILE%\.nrfutil\bin` unter Windows) und `/usr/local/bin`. Wenn es zu alt ist: `~/.nrfutil/bin/nrfutil self-upgrade` / `~/.nrfutil/bin/nrfutil upgrade device` (Windows: `& "$HOME\.nrfutil\bin\nrfutil.exe" self-upgrade` / `& "$HOME\.nrfutil\bin\nrfutil.exe" upgrade device`).

[nrfutil-win]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/x86_64-pc-windows-msvc/nrfutil.exe
[nrfutil-mac]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/universal-apple-darwin/nrfutil
[nrfutil-linux]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/x86_64-unknown-linux-gnu/nrfutil
[nrfutil-linux-arm]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/aarch64-unknown-linux-gnu/nrfutil
[nrfutil-page]: https://www.nordicsemi.com/Products/Development-tools/nrf-util

## Installation prüfen

```sh
hwio doctor
```

`hwio doctor` prüft die J-Link Software, nRF Util, den USB-Zugriff auf den J-Link (Linux), andere Programme, die eine
Probe belegen, die angeschlossenen Probes und ihre Firmware, die Einstellungs- und Log-Ordner sowie Bluetooth. Zu
jedem Problem wird angegeben, was zu tun ist. In der App sind dieselben Prüfungen Teil des Diagnoseberichts
(**Help → Create diagnostic report…**, Hilfe → Diagnosebericht erstellen…), und **Settings → J-Link** sowie
**Settings → nRF Util** zeigen, was gefunden wurde.

Weiter: [Erste Schritte](getting-started.md).

[releases]: https://github.com/hardwario/monitor/releases/latest
