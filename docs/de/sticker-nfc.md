# STICKER über NFC

[Dokumentation](index.md) › STICKER über NFC

HARDWARIO Monitor konfiguriert HARDWARIO STICKER über ein NFC-Lesegerät, das am Computer angeschlossen ist, mit den
Funktionen der mobilen App HARDWARIO Manager. Mit der STICKER-Firmware 2.0 kommuniziert es über ihre NFC-Mailbox. Die
Firmware lässt sich nicht über NFC aktualisieren (STICKER hat dafür keinen Bootloader); flashen Sie sie über den
J-Link: siehe [STICKER-Firmware aktualisieren](sticker-firmware.md).

- Die **Desktop-App** zeigt die Geräteinformationen, führt Befehle aus und bearbeitet die Konfiguration, einschließlich
  der Alarme ([In der Desktop-App](#desktop-app)).
- Die **Kommandozeile** (`hwio sticker`, `hwio nfc`) liest außerdem den Verlauf und verwaltet die 1-Wire-Slots, die
  LoRaWAN-Schlüssel und Schlüsseländerungen ([Kommandozeile](#command-line)).
- **KI-Assistenten** erhalten schreibgeschützte MCP-Tools ([MCP-Server](../en/mcp.md)).

<a id="nfc-reader"></a>
## Das NFC-Lesegerät

Sie brauchen ein PC/SC-Lesegerät, das ISO 15693 (NFC-V) mit dem PC/SC-„Transparent Exchange“ unterstützt. Getestet
ist das **ACS ACR1552**; andere Lesegeräte können funktionieren und erscheinen in `hwio nfc readers` als **untested**
(nicht getestet).

- **Windows, macOS:** Der Smartcard-Dienst ist Teil des Systems. Schließen Sie das Lesegerät an.
- **Linux:** Installieren Sie den Smartcard-Dienst und den CCID-Treiber und stecken Sie das Lesegerät dann neu ein:

  ```sh
  sudo apt install pcscd libccid
  ```

  Das Debian-Paket von HARDWARIO Monitor installiert sie für Sie. Meldet `hwio doctor` **NFC reader access**
  (Zugriff auf das NFC-Lesegerät), ziehen Sie das Lesegerät ab und stecken Sie es wieder ein (der Dienst erhält die
  nötigen Zugriffsrechte nur bei einer neuen Verbindung).

Prüfen Sie das Lesegerät:

```sh
hwio nfc readers
```

Das ACR1552 erscheint mit zwei Einträgen; der mit **PICC** ist der NFC-Slot (der **SAM**-Slot ist für
Smartcard-Module). Legen Sie den STICKER flach auf das Lesegerät, mit der Seite der NFC-Antenne nach unten. STICKER
braucht eine Batterie: Die NFC-Mailbox funktioniert nur, solange das Gerät mit Strom versorgt ist.

<a id="lift-and-replace"></a>
Die STICKER-Firmware wacht auf, wenn das NFC-Feld des Lesegeräts erscheint; Monitor muss das Feld deshalb manchmal
neu starten: nach einem Neustart des STICKER (`--save`, Befehle für Neustart, Zurücksetzen und Schlüsselwechsel) und
nach etwa zwei Minuten ohne Antwort. Nur beim ACR1552 schaltet Monitor dafür das Feld aus und wieder ein; bei anderen
Lesegeräten kann das Lesegerät dadurch den Tag verlieren, bis es neu eingesteckt wird (beobachtet beim ACS ACR1581).
Bei diesen Lesegeräten fragt Monitor stattdessen: Wenn die App (in der Geräteleiste des Tabs und im Fortschritt des
laufenden Befehls) oder die Befehlszeile **Lift the STICKER and place it back.** (Heben Sie den STICKER an und legen
Sie ihn zurück.) anzeigt, heben Sie den STICKER kurz an und legen Sie ihn wieder auf das Lesegerät. `hwio nfc readers`
zeigt das Verfahren in der Spalte **FIELD RECOVERY** (`rf-off-on` oder `ask-user`).

<a id="desktop-app"></a>
## In der Desktop-App

<a id="connect-via-nfc"></a>
### Über NFC verbinden

1. Wählen Sie in einem Tab **New device** (Neues Gerät) **Connect via** › **NFC** (Verbinden über › NFC). **Read a
   STICKER** (STICKER lesen) listet die NFC-Lesegeräte, die an diesen Computer angeschlossen sind, mit **Tag present**
   (Tag vorhanden) oder **No tag** (Kein Tag); die Liste aktualisiert sich von selbst. Ein einzelnes Lesegerät wird für
   Sie ausgewählt; ein Lesegerät, das ein anderer Tab verwendet, zeigt **In use (tab N)** (In Verwendung (Tab N)).
2. Legen Sie den STICKER auf das Lesegerät. Die Statuszeile wechselt von **Place the STICKER on the reader.** (Legen
   Sie den STICKER auf das Lesegerät.) zu **Reading STICKER…** (STICKER wird gelesen…), und der STICKER öffnet sich im
   Tab.

Ohne Lesegerät zeigt die Seite **No NFC reader** (Kein NFC-Lesegerät) mit **Run checks** (Prüfungen ausführen), das den
Diagnosebericht öffnet (er prüft auch den Smartcard-Dienst). Ein STICKER, der später auf das Lesegerät gelegt wird,
öffnet einen eigenen Tab; ein STICKER, der bereits einen Tab hat, kehrt in diesen Tab zurück.

<a id="sticker-tab"></a>
### Der STICKER-Tab

Der Tab ist nach dem STICKER benannt (sein Name aus der [Schlüsseldatei](#key-file), zum Beispiel **STICKER · Front
door**). Seine Seiten sind **Info**, **Commands** (Befehle) und **Configuration** (Konfiguration)
(<kbd>Ctrl</kbd>+<kbd>1</kbd>, <kbd>Ctrl</kbd>+<kbd>2</kbd>, <kbd>Ctrl</kbd>+<kbd>3</kbd>).

Die **Geräteleiste** oben zeigt das Lesegerät und den Zustand des STICKER: **On the reader** (Auf dem Lesegerät),
**Reading STICKER…** (STICKER wird gelesen…), **Waiting for the STICKER to restart (up to 2 min)…** (Warten auf den
Neustart des STICKER (bis zu 2 min)…), **Lift the STICKER and place it back.** ([warum](#lift-and-replace)), **Not on
the reader — place it back to continue** (Nicht auf dem Lesegerät — zum Fortfahren zurücklegen) oder **Stopped — read
the STICKER again** (Gestoppt — STICKER erneut lesen). Sie hat zwei Schaltflächen:

- **Read again** (Erneut lesen) liest den STICKER auf dem Lesegerät erneut; die Seiten zeigen die neuen Werte.
- **Choose another device** (Anderes Gerät wählen) bringt den Tab zurück zu **Choose a device** (Gerät wählen).

Wenn Sie den STICKER vom Lesegerät nehmen, behält der Tab die gelesenen Daten und zeigt sie schreibgeschützt an. Legen
Sie denselben STICKER zurück, liest der Tab ihn von selbst erneut, auch nach einem abgebrochenen Befehl. Ein anderer
STICKER, der auf das Lesegerät gelegt wird, öffnet sich in einem eigenen Tab.

<a id="info-page"></a>
### Info

- Die erste Karte zeigt **Name**, **Serial number** (Seriennummer), **Firmware**, **Configuration version**
  (Konfigurationsversion), **Claim** (**Open for claiming**, Offen für Claim, oder **Not open for claiming**, Nicht
  offen für Claim), **Battery** (Batterie) und **Last fault** (Letzter Fehler) sowie die Statusflags des STICKER als
  Chips (zum Beispiel **Low battery**, Batterie schwach, oder **Time not set**, Zeit nicht eingestellt). **Read again**
  liest sie erneut; **Update firmware over J-Link…** (Firmware über J-Link aktualisieren…) öffnet
  [STICKER-Firmware aktualisieren](sticker-firmware.md) in einem neuen Tab.
- **Radio** (Funk) zeigt den Zustand der LoRaWAN-Verbindung und ihre Zähler.
- **Sensors** (Sensoren) zeigt die Werte nach **Measure now** (Jetzt messen). Der STICKER liest jeden Sensor und
  sendet die Werte auch über LoRaWAN.

<a id="commands-page"></a>
### Befehle

Die Befehle sind in drei Gruppen eingeteilt:

| Gruppe | Befehle |
|---|---|
| **Tools** (Werkzeuge) | **Sync time** (Zeit synchronisieren), **Sample data** (Daten erfassen), **LoRaWAN join** (LoRaWAN-Join), **Buzzer** (Summer) |
| **Maintenance** (Wartung) | **Save settings** (Einstellungen speichern), **Reboot** (Neustart), **Reset counters** (Zähler zurücksetzen), **Calibration mode** (Kalibriermodus) |
| **Reset** | **Device reset** (Gerät zurücksetzen), **LoRaWAN reset** (LoRaWAN zurücksetzen), **Factory reset** (Werkseinstellungen) |

Jede Zeile sagt, was der Befehl tut. Die Befehle von **Maintenance** und **Reset** fragen zuerst nach und nennen die
Folge, zum Beispiel **The STICKER restarts and loses its LoRaWAN session.** (Der STICKER startet neu und verliert seine
LoRaWAN-Sitzung.) bei **LoRaWAN reset**. Das Ergebnis erscheint unter dem Befehl. Nach einem Befehl, der den STICKER
neu startet, wartet die Seite bis zu etwa zwei Minuten, bis er wieder antwortet (**Waiting for the STICKER to restart
(up to 2 min)…**, mit **Cancel**, Abbrechen). Während ein Befehl läuft, fragt das Schließen des Tabs zuerst nach.

<a id="configuration-page"></a>
### Konfiguration

Die Seite liest die Konfiguration des STICKER, wenn sich der Tab öffnet; **Read from device** (Vom Gerät lesen) liest
sie erneut. Die Einstellungen sind in den Abschnitten **LoRaWAN**, **Measurement & reporting** (Messung und Berichte),
**Sensors** (Sensoren), **History** (Verlauf), **Alarms** (Alarme) und **Keys** (Schlüssel).

- Eine geänderte Einstellung ist hervorgehoben und zeigt den Wert auf dem STICKER (**On the device: 900 s**, Auf dem
  Gerät: 900 s). Ein ungültiger Wert zeigt, was erlaubt ist (zum Beispiel **Enter a whole number from 60 to 86400.**,
  Geben Sie eine ganze Zahl von 60 bis 86400 ein.), und verhindert das Speichern.
- **History** wählt die **Recorded values** (Aufgezeichnete Werte, bis zu 24) und schätzt, wie lange der STICKER sie
  aufbewahrt (**The STICKER keeps about … of history.**, Der STICKER bewahrt etwa … Verlauf auf.).
- **Keys** zeigt die LoRaWAN-Schlüssel maskiert; **Show** (Anzeigen) macht einen Schlüssel auf dieser Seite sichtbar
  und bearbeitbar.
- Die Leiste unten zeigt **No changes** (Keine Änderungen) oder **Changed settings: N** (Geänderte Einstellungen: N)
  und **NFC messages to write: N** (Zu schreibende NFC-Nachrichten: N). **Revert to read values** (Gelesene Werte
  wiederherstellen) verwirft die Änderungen. **Save to device** (Auf Gerät speichern) schreibt nur die geänderten
  Einstellungen; der STICKER speichert sie und startet neu. Vor **Save to device** wird nichts an den STICKER gesendet.

<a id="alarms"></a>
**Alarms** listet die Alarmregeln des STICKER (bis zu 16), jede mit einem Schalter, der sie ein- oder ausschaltet,
**Edit** (Bearbeiten) und **Delete** (Löschen). **Add alarm** (Alarm hinzufügen) und **Edit** öffnen im Tab einen
Assistenten mit drei Schritten: **Sensor** (ein eingebauter Sensor oder ein 1-Wire-Slot), **Value** (Wert; der
gemessene Wert, der überwacht wird) und **Condition** (Bedingung; zum Beispiel die untere und obere Grenze und wie
lange der Wert außerhalb davon bleiben muss). Seine letzte Schaltfläche, **Add alarm** oder **Apply changes**
(Änderungen übernehmen), ändert nur das Formular; der Alarm wird mit **Save to device** geschrieben. Solange der
Assistent geöffnet ist, lassen sich die anderen Seiten des Tabs weiterhin ansehen. **Delete** fragt zuerst nach; der
STICKER behält den Alarm bis **Save to device**.

<a id="unsaved-changes"></a>
Ungespeicherte Änderungen (auch ein geöffneter Alarm-Assistent) gehen nicht unbemerkt verloren. **Read from device**,
**Revert to read values**, das Schließen des Tabs, **Choose another device** und das Beenden von HARDWARIO Monitor
fragen zuerst **Discard** (Verwerfen) oder **Stay** (Bleiben). Das Verlassen der Seite **Configuration** fragt nur,
wenn Einstellungen geändert wurden. Der Wechsel in einen anderen Tab oder in die Einstellungen behält die Änderungen und
fragt nicht.

<a id="unknown-sticker"></a>
### Ein STICKER, der nicht in der Schlüsseldatei steht

Ohne seinen geheimen Schlüssel zeigt der Tab **STICKER N is not in the key file** (STICKER N ist nicht in der
Schlüsseldatei) mit **Choose key file…** (Schlüsseldatei wählen…) und das, was sich ohne Schlüssel lesen lässt:
**Serial number**, **Firmware**, **Configuration version** und **Claim** (mit dem Claim-Token, solange das
Claim-Zeitfenster offen ist). Sobald Sie eine Schlüsseldatei wählen, die den STICKER enthält, öffnet der Tab seine
Seiten.

<a id="key-file"></a>
## Die Schlüsseldatei

Alles außer der Seriennummer und der Firmware-Version ist mit dem geheimen Schlüssel des Geräts verschlüsselt. Monitor
liest die Schlüssel aus einer CSV-Datei im Format der App HARDWARIO Manager:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (dezimal) ist erforderlich; `name`, `secret_key`, `vendor_key` (jeweils 32 Hexadezimalziffern; `0x`,
  Leerzeichen, `:` und `-` sind erlaubt) und `tags` (getrennt durch `;`) sind optional. Andere Spalten bleiben
  erhalten.
- Wählen Sie die Datei in der Desktop-App unter **Settings › STICKER** (Einstellungen › STICKER; **Key file**,
  Schlüsseldatei, **Browse…**, Durchsuchen…; in jedem Modus angezeigt). Der Abschnitt zeigt **Devices in the key file:
  N** (Geräte in der Schlüsseldatei: N) und die Zeilen, die er nicht verwenden konnte. HARDWARIO Monitor lädt die Datei
  erneut, wenn sie sich auf dem Datenträger ändert; **Load again** (Erneut laden) tut das sofort.
- Auf der Kommandozeile geben Sie die Datei mit `--keys FILE` oder der Umgebungsvariablen `HWIO_STICKER_KEYS` an.
- Wenn Monitor einen Schlüssel ändert (`hwio sticker set-key`, `vendor-reset`), schreibt es die Datei, **bevor** es den
  Befehl sendet: eine Sicherung `FILE.bak`, den neuen Schlüssel in `secret_key` und den alten in eine Spalte
  `previous_secret_key`. Der vorherige Schlüssel wird entfernt, sobald der STICKER mit dem neuen Schlüssel antwortet.
  Lässt sich die Datei nicht schreiben, wird der Befehl nicht gesendet.

<a id="key-file-security"></a>
**Die Schlüsseldatei enthält geheime Schlüssel im Klartext.** Wer die Datei hat, kann Ihre Geräte konfigurieren oder
zurücksetzen. Bewahren Sie sie auf einem verschlüsselten Datenträger auf, senden Sie sie nicht per E-Mail und geben Sie
sie nur Personen, die die Geräte verwalten. Monitor schreibt die Schlüssel nirgendwo anders hin: nicht in Logs,
Diagnoseberichte, die `--json`-Ausgabe oder die MCP-Tools.

<a id="command-line"></a>
## Kommandozeile

```sh
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info --keys ~/stickers.csv                  # status, battery, alarms
hwio sticker config get --keys ~/stickers.csv
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save --keys ~/stickers.csv
hwio sticker history --keys ~/stickers.csv
hwio sticker command sample --keys ~/stickers.csv
```

Einstellungen heißen `<section>.<name>` wie in der STICKER-Firmware (`hwio sticker config get` listet sie auf). Ohne
`--save` bleiben die Änderungen bis zum nächsten Neustart vorgemerkt; `--save` speichert sie, und der STICKER startet
neu. Monitor wartet, bis er wieder antwortet (bis zu etwa zwei Minuten); lassen Sie den STICKER auf dem Lesegerät,
oder heben Sie ihn an und legen Sie ihn zurück, wenn die Befehlszeile danach fragt ([warum](#lift-and-replace)).

Befehle, die neu starten, zurücksetzen oder Schlüssel ändern, fragen vor der Ausführung nach; fügen Sie in Skripten
`--yes` hinzu. Alle Befehle beschreibt [Kommandozeile](../en/cli.md#sticker-over-nfc-hwio-sticker).

<a id="trouble"></a>
## Wenn etwas nicht funktioniert

| Meldung | Was zu tun ist |
|---|---|
| The smart-card service (PC/SC) is not available. | Linux: Installieren Sie `pcscd` und `libccid`, stecken Sie das Lesegerät neu ein, führen Sie `hwio doctor` aus. |
| No NFC reader is connected. | Schließen Sie das Lesegerät an; unter Linux stecken Sie es nach der Installation von `libccid` neu ein. |
| No STICKER on the reader. | Legen Sie den STICKER flach auf das Lesegerät, die Antennenseite nach unten; warten Sie einige Sekunden. |
| The STICKER does not respond. | Prüfen Sie die Batterie; warten Sie nach dem Einlegen einige Sekunden. |
| This STICKER runs firmware 1.4 … | [Aktualisieren Sie die Firmware über den J-Link](sticker-firmware.md) (**Update over J-Link…**, Über J-Link aktualisieren…, in der App), oder verwenden Sie die Manager-App unter Android. |
| The STICKER firmware does not answer. | Die Firmware 2.0 hängt: Nehmen Sie die Batterie heraus, setzen Sie sie wieder ein und legen Sie den STICKER zurück auf das Lesegerät. |
| The STICKER was not lifted and placed back. | Heben Sie den STICKER an, wenn die Befehlszeile danach fragt, legen Sie ihn zurück und versuchen Sie es erneut. |
| The STICKER was moved away from the reader. | Lassen Sie ihn auf dem Lesegerät. Lag er die ganze Zeit darauf, ziehen Sie das Lesegerät ab und stecken Sie es wieder an. |
| The STICKER rejected the command. | Der Schlüssel in der Schlüsseldatei ist nicht der Schlüssel des Geräts. Prüfen Sie, ob die Datei aktuell ist. |
| The STICKER did not answer. | Versuchen Sie es erneut; wiederholt es sich, prüfen Sie den Schlüssel. |
