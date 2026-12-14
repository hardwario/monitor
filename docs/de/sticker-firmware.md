# STICKER-Firmware aktualisieren

[Dokumentation](index.md) › STICKER-Firmware aktualisieren

> Verfügbar ab HARDWARIO Monitor 2.1.

STICKER hat keinen Bootloader, daher lässt sich seine Firmware weder über NFC noch über Funk aktualisieren. HARDWARIO
Monitor flasht sie über einen SEGGER J-Link, der am SWD-Anschluss des STICKER angeschlossen ist. Das Flashen behält
die Seriennummer, die Schlüssel und die Konfiguration des STICKER.

Um einen STICKER zu konfigurieren (Info, Befehle, Konfiguration), verwenden Sie stattdessen ein NFC-Lesegerät: siehe
[STICKER über NFC](sticker-nfc.md).

<a id="not-verified"></a>
> **Noch nicht an einem echten STICKER geprüft.** Das Flashen von STICKER in HARDWARIO Monitor wurde nur mit
> simulierter Hardware getestet. Noch nicht an einem echten STICKER bestätigt sind: der zweite Verbindungsversuch, bei
> dem der J-Link die Reset-Leitung hält („connect under reset“), das 60-Sekunden-Zeitfenster zum Aufwecken eines
> schlafenden STICKER ([unten](#sleeping-sticker)) und dass ein Flashen aus HARDWARIO Monitor die Seriennummer und die
> Schlüssel behält (HARDWARIO hat das für das Flashen mit J-Link Commander bestätigt).

<a id="what-you-need"></a>
## Was Sie brauchen

- Einen SEGGER J-Link und die J-Link Software ([Installation](install.md#segger-j-link-software)).
- Ein Kabel zum **10-poligen SWD-Anschluss JP1** des STICKER (Rastermaß 1,27 mm, Pin 1 = VDD).
- Eine **geladene Batterie** im STICKER: Der J-Link übernimmt die Versorgungsspannung des STICKER von Pin 1, daher
  muss der STICKER mit Strom versorgt sein.

Schließen Sie andere Programme, die den J-Link verwenden (zum Beispiel J-Link Commander), bevor Sie flashen: Nur ein
Programm kann ihn zur selben Zeit verwenden.

<a id="flash-in-the-app"></a>
## Flashen in der Desktop-App

1. Wählen Sie in einem Tab **New device** (Neues Gerät) **Connect via** › **J-Link** (Verbinden über › J-Link),
   wählen Sie die Probe, unter **Device** (Gerät) **STICKER**, und drücken Sie **Connect** (Verbinden). Der Tab hat
   die Seiten **Console** (Konsole) und **Flash** (Flashen). Fehlt **J-Link** unter **Connect via**, schalten Sie ihn
   unter **Settings › General › J-Link** ein ([J-Link ein- oder ausschalten](getting-started.md#jlink)).

   Aus einem STICKER-Tab des [NFC-Lesegeräts](sticker-nfc.md#sticker-tab) öffnet **Update firmware over J-Link…**
   (Firmware über J-Link aktualisieren…) auf der Seite **Info** (oder **Update over J-Link…**, Über J-Link
   aktualisieren…, wenn der STICKER die Firmware 1.4 hat) einen neuen Tab auf **Connect via J-Link** (Verbinden über
   J-Link) mit vorausgewähltem **STICKER** und dem Verbindungsassistenten, dessen Schritt **Cable** (Kabel) den
   Anschluss des STICKER zeigt.
2. Öffnen Sie die Seite **Flash**. Schritt 1 hat eine einzige Karte, **STICKER firmware** (STICKER-Firmware):
   - **STICKER 2.0.0 (recommended)** (empfohlen) ist vorausgewählt: die Release-Firmware aus
     [hardwario/sticker-firmware](https://github.com/hardwario/sticker-firmware). Sie wird bei der ersten Verwendung
     heruntergeladen, gegen ihre SHA-256-Prüfsumme geprüft und im Cache aufbewahrt.
   - Im [Modus](getting-started.md#modes) **Expert** bietet die Liste auch **STICKER debug 2.0.0** (mit einer Konsole
     über J-Link) und **STICKER provisioning 2.0.0** an.
   - **Use your own file…** (Eigene Datei verwenden…) nimmt eine `.hex`-Datei an oder eine `.bin`-Datei mit ihrer
     Startadresse (Standard `0x08000000`).

   Die Karte sagt immer **Flashing keeps the serial number, keys and configuration of the STICKER.** (Das Flashen
   behält die Seriennummer, die Schlüssel und die Konfiguration des STICKER.), und der Link **Updating from firmware
   1.4? ↗** (Update von Firmware 1.4? ↗) führt zur [Checkliste unten](#updating-from-firmware-1-4).
3. Drücken Sie **Flash**. Der Fortschritt zeigt die Schritte; wenn der STICKER schläft, siehe
   [Ein schlafender STICKER](#sleeping-sticker).
4. Das Ergebnis lautet zum Beispiel **STICKER flashed with 2.0.0.** (STICKER mit 2.0.0 geflasht.) und **Disconnect the
   J-Link and reinsert the battery: with the probe attached the STICKER cannot sleep and drains its battery.** (Trennen
   Sie den J-Link und setzen Sie die Batterie neu ein: Mit angeschlossenem Programmieradapter kann der STICKER nicht
   schlafen und entlädt seine Batterie.)

Das Flashen löscht nur die Flash-Seiten, in die die neue Firmware geschrieben wird. Die letzten 16 KiB des Flash
(`0x0803C000`–`0x0803FFFF`) enthalten die Seriennummer, den geheimen Schlüssel, den Claim-Token, die
LoRaWAN-Schlüssel und die Konfiguration; HARDWARIO Monitor beschreibt sie beim Flashen nie. Eine Datei mit Daten in
diesem Bereich wird abgelehnt mit „This file would overwrite the STICKER's identity and settings
(0x0803C000-0x0803FFFF). Use a STICKER firmware image.“ (Diese Datei würde die Identität und die Einstellungen des
STICKER überschreiben (0x0803C000-0x0803FFFF). Verwenden Sie ein STICKER-Firmware-Image.;
[`firmware.out_of_range`](troubleshooting.md#firmware.out_of_range)). Eine Option **Erase the whole chip first**
(Zuerst den ganzen Chip löschen) gibt es für einen STICKER nicht.

Eine Firmware-Datei enthält keine Versionsangabe, daher kann HARDWARIO Monitor eine ältere Firmware nicht von einer
neueren unterscheiden. Flashen Sie nur Firmware, die für Ihren STICKER bestimmt ist; die Rückkehr von 2.0.0 zu einer
älteren Version wird nicht unterstützt.

Die Release-Firmware hat keine Konsole. Nur die Debug- und die Provisioning-Firmware haben eine, auf der Seite
**Console**; dort verbirgt HARDWARIO Monitor die geheimen Werte (Schlüssel und Tokens), die die Firmware ausgibt.

<a id="sleeping-sticker"></a>
## Ein schlafender STICKER

Ein STICKER mit der Release-Firmware schläft die meiste Zeit und antwortet dann dem J-Link nicht. Schlägt die erste
Verbindung fehl, versucht es HARDWARIO Monitor noch einmal, wobei der J-Link die Reset-Leitung hält. Antwortet der
STICKER weiterhin nicht, zeigt die Seite:

**The STICKER is asleep. Remove the battery and insert it again — Monitor keeps trying for 60 seconds.** (Der STICKER
schläft. Nehmen Sie die Batterie heraus und setzen Sie sie wieder ein — Monitor versucht es 60 Sekunden lang weiter.)

mit **Still trying for N s** (Weitere Versuche noch N s) und **Cancel** (Abbrechen). Nehmen Sie die Batterie heraus,
setzen Sie sie wieder ein, und das Flashen beginnt, sobald der STICKER antwortet. Vergehen die 60 Sekunden ohne
Antwort, schlägt das Flashen mit [`target.connect_failed`](troubleshooting.md#target.connect_failed) fehl: Prüfen Sie
das Kabel und die Batterie und versuchen Sie es erneut.

Derselbe Weg hilft bei einem STICKER, dessen Firmware hängt (er reagiert nicht mehr über NFC oder Funk): Flashen Sie
ihn erneut. Die Seriennummer, die Schlüssel und die Konfiguration bleiben erhalten.

Nach dem Flashen **trennen Sie den J-Link und setzen Sie die Batterie neu ein**. Solange die Probe angeschlossen ist,
kann der STICKER nicht schlafen und entlädt seine Batterie.

<a id="updating-from-firmware-1-4"></a>
## Update von Firmware 1.4

Die Firmware 2.0 ändert, wie der STICKER konfiguriert wird. Bevor Sie einen STICKER von Firmware 1.4 aktualisieren,
gehen Sie diese Liste durch:

- [ ] **Aktualisieren Sie die App HARDWARIO Manager** auf Ihrem Telefon zusammen mit der Firmware. HARDWARIO Monitor
      liest und konfiguriert einen STICKER über NFC nur mit Firmware 2.0 oder neuer.
- [ ] **Bleibt erhalten:** die Seriennummer, der geheime Schlüssel und die LoRaWAN-Identität und -Schlüssel (DevEUI,
      AppKey). Der STICKER muss nicht erneut provisioniert werden.
- [ ] **Zurück auf ihre Standardwerte:** die Einstellungen der Funk-Verbindungsprüfung (Link-Check) und die
      Fähigkeiten der GP-Pins. Stellen Sie sie auf der [Seite Configuration](sticker-nfc.md#configuration-page) erneut
      ein.
- [ ] **Erneut einstellen:** die Alarmregeln, die Typen der 1-Wire-Sensoren und die Verlaufskanäle (**Recorded
      values**, Aufgezeichnete Werte).
- [ ] **Der gespeicherte Verlauf geht verloren:** Der Verlauf beginnt nach dem Update leer. Lesen Sie vor dem Update
      aus, was Sie brauchen.
- [ ] **Alte NFC-Records:** Der NFC-Speicher enthält weiterhin die Records, die die Firmware 1.4 geschrieben hat,
      einschließlich des Claim-Tokens im Klartext, bis sie gelöscht werden. Die Firmware 2.0 entfernt sie nicht von
      selbst. Auf der Debug-Firmware löscht sie der Konsolenbefehl `nfc clear`; HARDWARIO Monitor hat dafür keine
      eigene Funktion.
- [ ] **Kein Weg zurück:** Die Rückkehr von 2.0.0 zu 1.4 wird nicht unterstützt.

<a id="maintenance"></a>
## Wartung

**Maintenance — STICKER** (Wartung — STICKER) unten auf der Seite **Flash** bietet je nach
[Modus](getting-started.md#modes):

| Aktion | Funktion | Modus | Fragt zuerst |
|---|---|---|---|
| **Reset** | Startet den STICKER neu | jeder Modus | nein |
| **Erase firmware (keeps identity)** (Firmware löschen (Identität bleibt)) | Löscht die Firmware (`0x08000000`–`0x0803BFFF`); die Seriennummer, die Schlüssel und die Konfiguration bleiben erhalten | Advanced, Expert | nein |
| **Erase everything (factory-blank)…** (Alles löschen (Werkszustand)…) | Löscht den ganzen Chip | Expert | ja, mit Eingabe |

**Erase everything (factory-blank)…** versetzt den STICKER in den leeren Werkszustand. Es löscht die
**Seriennummer**, den **geheimen Schlüssel**, den **Claim-Token**, die **LoRaWAN-Schlüssel**, die **Konfiguration**
und die **Firmware**. Nur HARDWARIO kann den STICKER erneut provisionieren; das lässt sich nicht rückgängig machen. Die
Rückfrage verlangt, dass Sie ein Wort eingeben, bevor **Erase everything** (Alles löschen) gedrückt werden kann: in
der deutschen App **löschen**, in der englischen App **erase** (in einer anderen Sprache der App das Wort in dieser
Sprache; die Rückfrage zeigt es).

Einen STICKER mit Ausleseschutz kann HARDWARIO Monitor noch nicht entsperren: Das Entsperren eines STM32WL-Chips wurde
an echten Chips noch nicht geprüft. Die App bietet **Unlock** (Entsperren) nicht an, und die Kommandozeile bricht mit
[`target.unlock_not_available`](troubleshooting.md#target.unlock_not_available) ab. Die Firmware 2.0.0 schaltet den
Ausleseschutz nicht ein; ist Ihr STICKER trotzdem geschützt, wenden Sie sich an den HARDWARIO-Support.

<a id="command-line"></a>
## Kommandozeile

Dasselbe auf der Kommandozeile, mit `hwio sticker app` (die J-Link-Befehle; `hwio sticker` ohne `app` kommuniziert
mit dem STICKER über NFC):

```sh
hwio sticker app info                           # chip ID, flash size, read-out protection level
hwio sticker app flash                          # STICKER 2.0.0 release (downloaded, SHA-256 checked)
hwio sticker app flash my-firmware.hex
hwio sticker app flash --wait-for-wake 120      # keep trying up to 120 s while the STICKER sleeps
hwio sticker app reset
hwio sticker app erase                          # firmware only, the identity stays
hwio sticker app erase --all                    # factory-blank; asks and says what is lost
hwio sticker app console                        # debug or provisioning firmware only
```

`--wait-for-wake` nimmt 0 bis 300 Sekunden an (Standard 60). Alle Optionen beschreibt
[Kommandozeile](../en/cli.md#sticker-app).

<a id="ai-assistants-mcp"></a>
## KI-Assistenten (MCP)

Ein KI-Assistent, der über [MCP](../en/mcp.md) verbunden ist, kann einen STICKER über J-Link flashen (auch mit dem
vorbereiteten Release STICKER 2.0.0), ihn zurücksetzen und seine Firmware unter Beibehaltung der Identität löschen,
jeweils nach Ihrer Zustimmung wie bei einem CHESTER. Er kann nicht:

- den ganzen Chip löschen oder ihn entsperren: Diese Anfragen werden abgelehnt, bevor eine Frage gestellt wird;
- die letzten 16 KiB des Flash lesen, in denen der STICKER seine Seriennummer, seine Schlüssel und seine Konfiguration
  aufbewahrt;
- die geheimen Werte auf der Konsole der Debug-Firmware sehen: Sie sind verborgen, und Befehle, die einen Schlüssel,
  ein Token oder die Seriennummer setzen oder die Einstellungen des STICKER löschen, werden nicht gesendet.

Einzelheiten beschreibt [MCP-Server](../en/mcp.md#allowing-changes).
