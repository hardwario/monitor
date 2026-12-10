# Erste Schritte

[Dokumentation](index.md) › Erste Schritte

HARDWARIO Monitor zeigt die Konsole und das Log von HARDWARIO-CHESTER-Geräten und flasht ihre Firmware, über eine
SEGGER-J-Link-Probe. Die Konsole funktioniert auch über Bluetooth LE ([Bluetooth LE](bluetooth.md)). Der MCP-Server
für KI-Assistenten ist auf der Kommandozeile verfügbar (`hwio`, siehe [MCP-Server](../en/mcp.md)).

Installieren Sie vor dem Start die App und die SEGGER J-Link Software ([Installation](install.md)).

## Das Gerät

CHESTER hat zwei MCUs, die **Targets** (Ziele) genannt werden:

| Target | MCU | Was Sie tun können |
|---|---|---|
| `app` | die Anwendungs-MCU (nRF52840) | Konsole und Log (RTT), Flashen, Löschen, Reset, Recover |
| `lte` | die LTE-MCU (nRF9160 oder nRF9151) | LTE-Firmware und Modem-Firmware flashen, Löschen, Reset, Recover; sie hat keine Konsole |

Verbinden Sie den J-Link über USB mit dem Computer und mit dem Programmieranschluss des CHESTER, und versorgen Sie den
CHESTER mit Batterien oder über seinen USB-C-Stromeingang.

## Verbinden

1. Starten Sie **HARDWARIO Monitor**. Der erste Tab, **New device** (Neues Gerät), zeigt **Choose a device to
   connect** (Gerät zum Verbinden auswählen) mit den J-Link-Probes, die an diesen Computer angeschlossen sind. Die
   Liste wird alle zwei Sekunden aktualisiert.
2. Wählen Sie die Probe. Eine Probe, die bereits in einem anderen Tab geöffnet ist, zeigt **In use (tab N)** (in
   Verwendung, Tab N); wenn Sie sie wählen, wechseln Sie zu diesem Tab. Eine Probe, die von einem anderen Programm
   belegt ist, zeigt **In use by another program** (von einem anderen Programm verwendet) und kann nicht gewählt
   werden.
3. Lassen Sie unter **Device** (Gerät) **CHESTER** eingestellt und wählen Sie das Target: **app** oder **lte**.
4. Drücken Sie **Connect** (Verbinden).

Die Geräteleiste oben im Tab zeigt die Probe, das Target und den Zustand: **Connecting…**, **Connected ·
3.30 V** (mit der Target-Spannung), **Reconnecting…** oder **Disconnected — reason** (Verbindung wird
hergestellt…, Verbunden, Verbindung wird wiederhergestellt…, Getrennt — Grund). **Connect** und **Disconnect** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>D</kbd>)
befinden sich rechts, und <kbd>F4</kbd> verbindet neu.

Wird keine Probe gefunden, zeigt die Seite **No J-Link probe found** (keine J-Link-Probe gefunden) und ob die J-Link
Software gefunden wurde. Prüfen Sie das USB-Kabel und unter Linux die udev-Regel
([Installation](install.md#usb-zugriff-auf-den-j-link)). `hwio doctor` prüft all das.

**Anleitung** auf dieser Seite oder **Unsicher beim Verbinden? Anleitung** unter der Liste der
Programmieradapter öffnet den Verbindungsassistenten: Er hilft beim Wählen des Adapters, beim Anschließen von Kabel und
Stromversorgung, prüft die Verbindung und verbindet dann den Tab.

### Verbindungsoptionen

**⋯** (**Advanced**, Erweitert) in der Geräteleiste enthält die Optionen dieser Probe. HARDWARIO Monitor merkt sie
sich pro Seriennummer der Probe. Sie gelten ab dem nächsten Verbinden.

| Option | Standard | Bedeutung |
|---|---|---|
| **Automatic speed** | an | Der J-Link wählt die Geschwindigkeit. Aus: **J-Link speed (kHz)**, 5 bis 50000 |
| **RTT latency (ms)** | 0 (der Wert des Geräts, 50 ms für CHESTER) | Wie oft die Konsole gelesen wird |
| **Auto-reconnect** | an | Nach einem Verbindungsabbruch selbstständig neu verbinden |
| **Reset on connect** | aus | Das Gerät beim Verbinden zurücksetzen |
| **Save console to log file** | an | Eine [Konsolendatei](console.md#konsolendateien) schreiben |

Probes ohne eigene Optionen verwenden die Standardwerte in **Settings → J-Link** (Einstellungen → J-Link).

## Tabs

Jedes Gerät ist ein Tab; bis zu 8 können geöffnet sein. <kbd>Ctrl</kbd>+<kbd>T</kbd> oder **+** öffnet einen neuen
Tab, <kbd>Ctrl</kbd>+<kbd>W</kbd> schließt ihn (ebenso ein Mittelklick auf einen Tab), <kbd>Ctrl</kbd>+<kbd>Tab</kbd>
und <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Tab</kbd> wechseln. Läuft im Tab ein Vorgang, fragt das Schließen zuerst
nach.

Die Leiste links wechselt die Seiten des Tabs: **Console** (Konsole, <kbd>Ctrl</kbd>+<kbd>1</kbd>) und **Flash**
(Flashen, <kbd>Ctrl</kbd>+<kbd>2</kbd>). **Settings** (Einstellungen, <kbd>Ctrl</kbd>+<kbd>,</kbd>) öffnet sich als
eigener Tab. Die Leiste bleibt dabei; **Console** und **Flash** bringen Sie zum zuletzt angezeigten Geräte-Tab zurück.

Die App startet immer mit einem Tab **New device** (**Choose a device to connect**); die Tabs der letzten Sitzung
werden nicht wieder geöffnet.

Es läuft jeweils nur ein Fenster der App. Ein erneuter Start holt das geöffnete Fenster in den Vordergrund.

## Seiten

- [Konsole](console.md): Shell und Log des Geräts, Suche, Filter, Verlauf, Batch-Dateien, Konsolendateien.
- [Flashen](flashing.md): Anwendungs- und LTE-Firmware, Löschen, Recover, Reset.

## Einstellungen

Links in den Einstellungen bringt Sie eine Liste der Abschnitte mit einem Klick zu einem Abschnitt und hebt den
Abschnitt hervor, den Sie gerade lesen. Sie listet nur die Abschnitte auf, die der [Modus](#modes) zeigt, und ist in
einem schmalen Fenster (unter 1100 Pixeln) ausgeblendet.

| Abschnitt | Inhalt |
|---|---|
| **General** | **Mode** (Basic, Advanced, Expert), **Language** (System, English, Čeština, Deutsch, Polski, Slovenčina), **Theme** (System, Light, Dark) |
| **Console** | Schriftgröße, Zeitstempel, Zeilenumbruch, Befehlsvorschläge, Befehlsverlauf, Konsolendateien und ihr Ordner |
| **J-Link** | die J-Link-Bibliothek (**Automatic** oder **Custom path**) und die Standard-Verbindungsoptionen |
| **nRF Util** | das Programm nRF Util (**Automatic** oder **Custom path**), nur für die LTE-Modem-Firmware nötig |
| **AI assistants (MCP)** | der [MCP-Server](../en/mcp.md) für KI-Assistenten |
| **Expert** | der [Support-Server](remote-support.md#settings) |
| **About** | die Version (mit **Copy** für den Support), die [Update-Prüfung](privacy.md#update-prüfung), der `hwio`-Befehl dieser Installation, Lizenzen, Links |

Änderungen gelten sofort. In der deutschen Oberfläche heißen die Modi **Einfach**, **Erweitert** und **Experte**.

<a id="modes"></a>
### Modi

Der **Mode** (Modus) bestimmt, wie viel die Einstellungen und die Seite **Flash** zeigen. Beim ersten Start (und einmal nach dem Update von
2.0.0-rc.3 oder älter) fragt der erste Schritt des Einrichtungsassistenten, **Willkommen**, **Wie möchten Sie HARDWARIO
Monitor verwenden?**: Klicken Sie auf einen Modus oder wählen Sie ihn mit <kbd>↑</kbd> / <kbd>↓</kbd>. Vorausgewählt ist
**Advanced**; hatten Sie in einer älteren Version **Show expert maintenance actions** eingeschaltet, ist es **Expert**.
Der gewählte Modus wird gespeichert, egal wie Sie den Schritt verlassen: **Weiter**, **Einrichtung überspringen**,
**Abbrechen**, **×** oder <kbd>Esc</kbd>. Sie können ihn jederzeit unter **Settings › General › Mode** ändern.

| Angezeigt | Basic | Advanced | Expert |
|---|---|---|---|
| **General**: Mode, Language, Theme | ✓ | ✓ | ✓ |
| **Console**: Schriftgröße, Zeitstempel, Zeilenumbruch, Konsolendateien, Log-Ordner | ✓ | ✓ | ✓ |
| **Console**: Befehlsvorschläge, Einlesen der Befehlsliste, **Remember commands**, **Clear history** | | ✓ | ✓ |
| **J-Link**: Library, Default speed, Auto-reconnect | | ✓ | ✓ |
| **J-Link**: RTT latency, Reset on connect | | | ✓ |
| **nRF Util**, **AI assistants (MCP)** | | ✓ | ✓ |
| **Expert**: Support server | | | ✓ |
| **About**, in Advanced und Expert mit **Include pre-releases** | ✓ | ✓ | ✓ |
| **Flash**: **Halt the CPU after flashing**, **Maintenance**, die Anwendungskopien (Backups), der Adressbereich der Firmware | | ✓ | ✓ |
| **Flash › Maintenance**: **Erase everything…**, **Recover…**, die LTE-MCU | | | ✓ |

Ein Modus blendet Einstellungen nur aus: Eine ausgeblendete Einstellung behält ihren Wert und wird weiter verwendet
(zum Beispiel ein eigener Pfad zur J-Link-Bibliothek im Modus Basic). Öffnet ein Fehler oder eine Anleitung eine
Einstellung, die der Modus ausblendet (**Open Settings**), wird sie für diesen Besuch mit dem Hinweis „Shown because it
was needed.“ angezeigt; der Modus ändert sich nicht.

## Hilfe

**Help** (Hilfe) unten in der Leiste:

- **Keyboard shortcuts (F1)**: alle Tastenkürzel der App (auch <kbd>Ctrl</kbd>+<kbd>/</kbd>).
- **Einrichtungsassistent…**: prüft die J-Link Software, den USB-Zugriff (Linux), nRF Util und die Adapter.
- **Gerät verbinden…**: der Verbindungsassistent (Adapter, Kabel, Strom, Live-Prüfung, Verbinden).
- **Verbindungsprobleme beheben…**: Problem wählen; der Assistent führt Prüfungen aus und führt Sie Schritt für
  Schritt.
- **Firmware flashen (mit Assistent)…**: flasht Anwendungsfirmware Schritt für Schritt ([Flashen](flashing.md)).

Diese drei arbeiten mit dem aktuellen Geräte-Tab (vom Tab der Einstellungen aus: mit dem zuletzt angezeigten
Geräte-Tab). Sie arbeiten mit einem Gerät, das an diesen Computer angeschlossen ist: Auf dem Tab einer
[Support-Sitzung](remote-support.md#join-a-session) öffnen sie sich nicht und weisen darauf hin.
- **Create diagnostic report…**: eine ZIP-Datei für den HARDWARIO-Support
  ([Datenschutz](privacy.md#diagnosebericht)).
- **Documentation ↗**: diese Seiten auf GitHub, passend zur installierten Version der App und in der Sprache der App
  (Englisch, wenn eine Seite nicht übersetzt ist).

<a id="guides-and-views"></a>
<a id="assistenten-und-weitere-ansichten"></a>
### Assistenten und weitere Ansichten

Assistenten (der Einrichtungs-, der Verbindungs- und der Fehlerbehebungsassistent, das geführte Flashen und das
LTE-Firmware-Update), der Diagnosebericht, die Tastenkürzel, das Update der J-Link-Firmware, **Join support session…** und
**Share with support…** öffnen sich im Seitenbereich des Tabs neben der Leiste; die Tabs und die Leiste bleiben
sichtbar. **×** oder <kbd>Esc</kbd> schließt sie, und die vorherige Seite erscheint wieder. Auch der Wechsel zu einem
anderen Tab schließt sie, außer während sie arbeiten (der Bericht wird gesammelt, die J-Link-Firmware wird geschrieben).

Während ein Assistent läuft, können Sie die anderen Seiten des Tabs öffnen, zum Beispiel die Konsole: **Wizard**
(Assistent) oben in der Leiste (und ein kleines Symbol am Geräte-Tab) zeigt den Assistenten wieder dort, wo er war.
Jeder Geräte-Tab kann seinen eigenen Assistenten ausführen.
Solange der Verbindungs- oder der Fehlerbehebungsassistent oder das geführte Flashen geöffnet ist, wartet **Anderes
Gerät wählen** dieses Tabs, bis Sie den Assistenten schließen: Der Assistent wählt das Gerät des Tabs. Verbinden und
Trennen bleiben verfügbar, und der Assistent folgt ihnen.

Der Einrichtungsassistent verdeckt, solange er geöffnet ist, den Seitenbereich aller Tabs. Ein Assistent, der in einem
Tab läuft, arbeitet darunter weiter (sein Symbol bleibt) und erscheint wieder, wenn der Einrichtungsassistent
geschlossen wird. Andere Assistenten starten erst, wenn der Einrichtungsassistent geschlossen ist (**Beenden oder
schließen Sie zuerst den Einrichtungsassistenten.**).

Wenn etwas fehlschlägt, zeigt die App, was passiert ist, die wahrscheinliche Ursache (**Probably:**) und was zu tun
ist (**What to do:**). **Details** zeigt den Fehlercode; [Fehlerbehebung](troubleshooting.md) listet alle Codes auf.
**Learn more ↗** öffnet den Eintrag des Fehlercodes auf dieser Seite im Browser.

## Kommandozeile

Alles, was die App mit einem J-Link tut, ist auch ein Befehl:

```sh
hwio jlink list                       # the connected probes
hwio chester app console              # the console of the application MCU
hwio chester app flash firmware.hex
hwio doctor                           # check the installation
```

Siehe [Kommandozeile](../en/cli.md).

`hwio-monitor --version` gibt die Version der Desktop-App aus und `hwio-monitor --help` ihre Optionen; beides öffnet
kein Fenster. Unter Windows erscheint der Text im Fenster der Eingabeaufforderung oder von PowerShell, aus dem Sie sie
gestartet haben.
