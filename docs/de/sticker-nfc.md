# STICKER über NFC

[Dokumentation](index.md) › STICKER über NFC

> Verfügbar ab HARDWARIO Monitor 2.1.

HARDWARIO Monitor konfiguriert HARDWARIO STICKER über ein NFC-Lesegerät, das am Computer angeschlossen ist, mit den
Funktionen der mobilen App HARDWARIO Manager. Mit der STICKER-Firmware 2.0 kommuniziert es über ihre NFC-Mailbox. Die
Firmware lässt sich nicht über NFC aktualisieren (STICKER hat dafür keinen Bootloader); flashen Sie sie über den
J-Link: siehe [STICKER-Firmware aktualisieren](sticker-firmware.md).

- Die **Desktop-App** zeigt die Geräteinformationen, führt Befehle aus und bearbeitet die Konfiguration, einschließlich
  der Alarme ([In der Desktop-App](#desktop-app)). Ihre Seite **Tools** (Werkzeuge) liest den Verlauf, verwaltet die
  1-Wire-Slots, die LoRaWAN-Schlüssel und Schlüsseländerungen, wendet Konfigurationsvorlagen an und liest oder
  ändert viele STICKER nacheinander ([Werkzeuge](#tools), [STICKER-Vorlagen](#templates)).
- **Saved STICKERs** (Gespeicherte STICKER) bewahrt die STICKER, die Monitor gelesen hat, und ihre geheimen Schlüssel
  geschützt auf diesem Computer auf; CSV-Dateien im Format der App HARDWARIO Manager importieren und exportieren sie
  ([Gespeicherte STICKER](#saved-stickers)).
- Die **Kommandozeile** (`hwio sticker`, `hwio nfc`) tut dasselbe aus einem Terminal oder einem Skript
  ([Kommandozeile](#command-line)).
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
  (Zugriff auf NFC-Lesegerät), ziehen Sie das Lesegerät ab und stecken Sie es wieder ein (der Dienst erhält die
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

Der Tab ist nach dem STICKER benannt (sein Name unter [„Gespeicherte STICKER“](#saved-stickers), zum Beispiel
**STICKER · Front door**). Seine Seiten sind **Info**, **Commands** (Befehle), **Configuration** (Konfiguration) und **Tools**
(Werkzeuge) (<kbd>Ctrl</kbd>+<kbd>1</kbd> bis <kbd>Ctrl</kbd>+<kbd>4</kbd>).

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
  [STICKER-Firmware aktualisieren](sticker-firmware.md) in einem neuen Tab; **Show in Saved STICKERs** (In
  „Gespeicherte STICKER“ anzeigen) öffnet seine Zeile unter [„Gespeicherte STICKER“](#saved-stickers).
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
- **Export…** (Exportieren…) speichert die vom STICKER gelesene Konfiguration (nicht die ungespeicherten Änderungen)
  in eine JSON- oder CSV-Datei im Format der App HARDWARIO Manager. **Import…** (Importieren…) lädt eine solche Datei
  in das Formular (den Eintrag dieses STICKER oder den einzigen Eintrag der Datei); es ändert nur das Formular, prüfen
  Sie also die Änderungen und drücken Sie **Save to device**. Eine Datei aus älterer Firmware wird umgewandelt, und die
  Seite listet auf, was umgewandelt wurde.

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

<a id="tools"></a>
### Werkzeuge

Die Seite **Tools** (Werkzeuge) listet die Werkzeuge des STICKER-Tabs. **Batch**, **History** (Verlauf), **1-Wire
slots** (1-Wire-Slots), **LoRaWAN keys** (LoRaWAN-Schlüssel) und **Debug tools** (Debug-Werkzeuge) öffnen sich als
eigene Seiten mit **Back** (Zurück); **Apply template** (Vorlage anwenden), **Change secret key** (Geheimen Schlüssel
ändern) und **Vendor reset** (Hersteller-Reset) öffnen einen Assistenten im Tab. Ein laufender Batch oder ein
laufendes Herunterladen des Verlaufs läuft weiter, wenn Sie auf eine andere Seite oder in einen anderen Tab wechseln.

- **Batch** bearbeitet viele STICKER, die nacheinander auf das Lesegerät gelegt werden, in zwei Modi: **Read** (Lesen)
  und **Change** (Ändern). Jeder STICKER wird einmal nach seiner Seriennummer aufgeführt (wird er erneut aufgelegt, wird
  seine Zeile aktualisiert), mit **Name**, **Firmware** und **Result** (Ergebnis). **Stop** (Stopp) beendet den Batch;
  **Clear list** (Liste leeren) leert die Liste (sie fasst höchstens 1000 STICKER). Während der Batch läuft, öffnen
  STICKER, die auf das Lesegerät gelegt werden, keine Tabs.
  - **Read** liest jeden STICKER: Drücken Sie **Start reading** (Lesen starten) und legen Sie die STICKER dann auf das
    Lesegerät. Jeder gelesene STICKER wird zu [„Gespeicherte STICKER“](#saved-stickers) hinzugefügt. Ein STICKER ohne
    gespeicherten Schlüssel wird aufgeführt, aber seine Konfiguration lässt sich nicht lesen. **Export all…** (Alle
    exportieren…) speichert die Konfigurationen der Liste in eine JSON- oder CSV-Datei (nie Schlüssel).
  - **Change** ändert ausgewählte Einstellungen auf jedem STICKER. Es beginnt mit einem leeren Konfigurationsformular:
    Füllen Sie nur aus, was sich ändern soll. Eine ausgefüllte Einstellung ist angehakt (einen Schalter oder eine
    Auswahl wählen Sie durch Anhaken aus); entfernen Sie den Haken, um eine Einstellung wegzulassen. **Fill from
    template** (Aus Vorlage füllen; mit der daneben gewählten Vorlage) und **Fill from file…** (Aus Datei füllen…; eine
    JSON- oder CSV-Konfigurationsdatei) füllen das Formular; Einstellungen, die im Batch nicht geändert werden können,
    werden als ausgelassen aufgeführt. Die Alarmtabelle ist eine Einstellung: **Replace all alarms with the ones below
    (N)** (Alle Alarme durch die folgenden ersetzen) ersetzt alle Alarme jedes STICKER durch die aufgeführten, die mit
    demselben Assistenten hinzugefügt und bearbeitet werden wie auf der Seite **Configuration**. 1-Wire-Sensoradressen
    und Slot-Typen lassen sich nicht auswählen; stellen Sie sie mit **1-Wire slots** für jeden STICKER einzeln ein.
    DevEUI, JoinEUI, DevAddr und die vier LoRaWAN-Schlüssel gehören zu einem einzelnen STICKER, deshalb sind auch sie
    nicht im Formular: **Fill from template** und **Fill from file…** lassen sie weg und nennen sie (**Not taken over,
    they belong to one STICKER: …**, Nicht übernommen, sie gehören zu einem einzelnen STICKER: …); ändern Sie sie für
    jeden STICKER einzeln auf der Seite **Configuration**. Das Formular zeigt **Settings to change on every STICKER: N** (Zu ändernde Einstellungen auf jedem STICKER); **Start**
    (Starten) beginnt den Batch; nach **Stop** kehrt **Change the selection** (Auswahl ändern) zum Formular zurück.

    Legen Sie dann die STICKER nacheinander auf das Lesegerät und heben Sie jeden vor dem nächsten ab. Jeder STICKER
    wird zuerst gelesen, und nur die abweichenden Einstellungen werden geschrieben; der STICKER speichert sie und
    startet neu (das Werkzeug wartet nicht auf den Neustart). Die Zeile und ein farbiges Signal zeigen das Ergebnis:
    - **Settings changed: N. The STICKER restarts.** (Geänderte Einstellungen: N. Der STICKER startet neu.)
    - **Already has these settings.** (Hat diese Einstellungen bereits; nichts geschrieben). Legen Sie einen STICKER
      erneut auf, um zu prüfen, ob er die Einstellungen hat.
    - **Not confirmed — place it again to check.** (Nicht bestätigt — legen Sie ihn zur Prüfung erneut auf.)
    - Eine fehlgeschlagene Zeile nennt, was schiefging, und **What to do: …** (Was zu tun ist: …), zum Beispiel wenn der
      Schlüssel des STICKER nicht gespeichert oder falsch ist, er Firmware 1.4 oder eine nicht
      unterstützte Konfigurationsversion hat oder einen Wert ablehnt. Der Batch läuft mit dem nächsten STICKER weiter;
      nur ein Fehler des Lesegeräts hält ihn an.

    Die Zähler zeigen **Changed N · Already set N · Failed N** (Geändert · Bereits gesetzt · Fehlgeschlagen; ein nicht
    bestätigter STICKER zählt als fehlgeschlagen). Mit eingeschaltetem **Batch sound** (Batch-Ton; **Settings ›
    STICKER**, standardmäßig aus) spielt jedes Ergebnis zusätzlich einen kurzen Ton ab, einen, wenn der STICKER fertig
    ist (geändert oder bereits gesetzt), und einen anderen, wenn er fehlgeschlagen ist, sodass Sie nicht auf den
    Bildschirm schauen müssen. Jedes Ergebnis wird unter [„Gespeicherte STICKER“](#saved-stickers) festgehalten (das
    letzte Ergebnis des STICKER und sein Änderungsprotokoll). **Export report…** (Bericht exportieren…) speichert eine CSV-Datei
    mit Seriennummer, Name, Ergebnis, den Namen der geänderten Einstellungen, Fehler-ID und Zeit jedes STICKER; sie
    enthält nie Schlüssel oder Einstellungswerte.
- **Apply template** schreibt eine [Vorlage](#templates) in fünf Schritten auf den STICKER auf dem Lesegerät:
  **Template** (Vorlage; wählen Sie sie), **Read** (Lesen; die Konfiguration des STICKER), **Review** (Prüfen; jede
  Einstellung der Vorlage, **On the STICKER**, Auf dem STICKER, und in der **Template**, die geänderten zuerst),
  **Write** (Schreiben) und **Result** (Ergebnis). **Write to the STICKER** (Auf den STICKER schreiben) speichert die
  geänderten Einstellungen, und der STICKER startet neu; ändert sich nichts, gibt es nichts zu schreiben. Lehnt der
  STICKER eine Einstellung ab, nennt das Ergebnis sie.
- **History** liest den Messverlauf des STICKER: **Read history** (Verlauf lesen; danach **Read again**, Erneut lesen)
  liest ihn Seite für Seite mit Fortschritt; **Cancel** (Abbrechen) stoppt und behält die bis dahin gelesenen Seiten.
  Das Lesen des ganzen Verlaufs kann einige Minuten dauern; lassen Sie den STICKER auf dem Lesegerät. Die Seite zeigt
  eine **Summary** (Übersicht; Datensätze, Intervall, ältester und neuester Datensatz, ob die Uhr synchronisiert war),
  ein Diagramm für jeden aufgezeichneten Wert und eine Tabelle, die neuesten zuerst (höchstens 4000 Datensätze).
  **Export CSV…** (CSV exportieren…) speichert sie.
- **1-Wire slots** zeigt die vier Slots der 1-Wire-Sensoren: **Read slots** (Slots lesen) liest sie, **Scan the bus**
  (Bus scannen) listet die 1-Wire-Geräte, die am STICKER angeschlossen sind. **To N** (In N) weist ein gefundenes
  Gerät dem Slot N zu (aus einem anderen Slot, in dem es war, wird es entfernt), **Clear** (Leeren) leert einen Slot,
  **Swap with N** (Mit N tauschen) tauscht zwei benachbarte Slots. **Save to device** (Auf Gerät speichern) schreibt
  die geänderten Slots, und der STICKER startet neu; **Revert** (Rückgängig) verwirft die Änderungen. Ungespeicherte
  Slots gehen nicht unbemerkt verloren: **Back**, **Read slots**, das Schließen des Tabs, **Choose another device**
  und das Beenden von HARDWARIO Monitor fragen zuerst **Discard** (Verwerfen) oder **Stay** (Bleiben).
- **LoRaWAN keys** liest die LoRaWAN-Schlüssel des STICKER auf dem Lesegerät (**Read keys**, Schlüssel lesen) und
  sammelt mehrere STICKER in einer Liste (höchstens 100; wird ein STICKER erneut gelesen, ersetzt das seinen Eintrag).
  Die Schlüssel sind maskiert, bis Sie **Show** (Anzeigen) drücken. **Copy** (Kopieren) kopiert alle, **Export…**
  (Exportieren…) speichert sie in eine JSON-, CSV- oder Textdatei, **Clear list** (Liste leeren) leert die Liste. Die
  Schlüssel geben Zugriff auf den LoRaWAN-Verkehr der STICKER: Exportieren oder kopieren Sie sie nur, um sie an Ihren
  Netzwerkserver zu übergeben ([Sicherheit der Schlüssel](#key-file-security)).
- **Change secret key** gibt dem STICKER einen neuen geheimen Schlüssel; verwenden Sie es, wenn der aktuelle Schlüssel
  anderen bekannt sein könnte.
- **Vendor reset** löscht alles außer der Seriennummer und dem Hersteller-Token, gibt dem STICKER einen neuen geheimen
  Schlüssel und startet ihn neu; verwenden Sie es, wenn der geheime Schlüssel verloren ist oder der STICKER an einen
  neuen Besitzer geht. Es braucht den Herstellerschlüssel des STICKER unter
  [„Gespeicherte STICKER“](#saved-stickers).

  Beide Assistenten durchlaufen **About** (Info), **Confirm** (Bestätigen), **Progress** (Fortschritt) und **Result**
  (Ergebnis). Der neue Schlüssel wird unter [„Gespeicherte STICKER“](#saved-stickers) gespeichert, **bevor** er
  gesendet wird; lässt er sich nicht speichern, wird nichts an den STICKER gesendet. Das Ergebnis sagt, welcher
  Schlüssel jetzt gilt: der neue, der alte oder noch unbekannt („Gespeicherte STICKER“ behält dann beide Schlüssel und
  zeigt **Key change not finished**, Schlüsselwechsel nicht abgeschlossen; **Read device info**, Geräteinformationen
  lesen, prüft den STICKER). Während der Schlüssel gesendet wird, lässt sich der Assistent nicht abbrechen. Exportieren
  Sie die Schlüssel nach einem Schlüsselwechsel [erneut](#backup).
- **Debug tools** werden nur im [Modus](getting-started.md#modes) Expert aufgeführt. **Re-arm claim** (Claim neu
  öffnen) öffnet das Claim-Zeitfenster des STICKER erneut, und **Write claim code** (Claim-Code schreiben) schreibt
  einen Claim-Code (32 Hexadezimalziffern); beide fragen zuerst nach, und der STICKER startet neu. **Raw NFC console**
  (NFC-Rohkonsole; **Open console**, Konsole öffnen) beendet die STICKER-Sitzung und sendet rohe ISO-15693-Frames
  (**Frame to send**, Zu sendender Frame, **Send**, Senden); Sperrbefehle werden abgelehnt, weil sie den Tag für immer
  schreibgeschützt machen. **Close console** (Konsole schließen) liest den STICKER erneut.

<a id="templates"></a>
### STICKER-Vorlagen

Eine Vorlage ist ein Teil einer STICKER-Konfiguration (LoRaWAN-Grundeinstellungen, Intervalle, Sensoren, Verlauf,
Alarme; nie Schlüssel), den Sie auf andere STICKER anwenden. Die Dateien sind mit der App HARDWARIO Manager
kompatibel. Die Seite **STICKER templates** (STICKER-Vorlagen) befindet sich in der Leiste links (auch ohne
STICKER) und öffnet sich wie die Einstellungen.

- **Folder** (Ordner) zeigt, wo die Vorlagen aufbewahrt werden; **Change…** (Ändern…) wählt einen anderen Ordner,
  **Default** (Standard) kehrt zum Standardordner zurück (auch unter **Settings › STICKER**, Einstellungen › STICKER).
- **New template** (Neue Vorlage): Geben Sie einen **Name** ein und wählen Sie, woher die Werte kommen: **From the
  STICKER** (Vom STICKER; liest die Konfiguration des STICKER eines geöffneten Tabs), **From its configuration form**
  (Aus seinem Konfigurationsformular; die Werte der Seite **Configuration** dieses Tabs, auch die noch nicht
  gespeicherten), **Empty** (Leer) oder ein **Hex string** (Hex-String), der aus der Manager-App geteilt wurde
  (**Add from hex**, Aus Hex hinzufügen). **Import…** (Importieren…) fügt eine Vorlagendatei hinzu; eine Vorlage mit
  demselben Namen wird nach Ihrer Bestätigung ersetzt.
- Jede Vorlage hat **Edit** (Bearbeiten), **Rename** (Umbenennen), **Export…** (Exportieren…), **Copy hex** (Hex
  kopieren) und **Delete** (Löschen; fragt zuerst nach, die Datei wird aus dem Ordner gelöscht).
- **Edit** öffnet die Vorlage mit den Abschnitten der Seite **Configuration**. Eine Vorlage enthält nur die Werte, die
  in ihr gesetzt sind: Leeren Sie eine Zahl, um sie wegzulassen; das Anwenden der Vorlage ändert nur diese
  Einstellungen. Alarme werden mit demselben Assistenten hinzugefügt und geändert wie auf der Seite **Configuration**.
  **Save template** (Vorlage speichern) speichert sie, **Revert** (Rückgängig) verwirft die Änderungen; **Back**
  (Zurück) mit ungespeicherten Änderungen fragt **Discard** (Verwerfen) oder **Stay** (Bleiben).
- Eine Vorlage aus älterer Firmware wird umgewandelt; die Seite listet auf, was umgewandelt wurde.

Um eine Vorlage auf einen STICKER zu schreiben, verwenden Sie **Apply template** auf der Seite [Werkzeuge](#tools);
für viele STICKER verwenden Sie **Batch** im Modus **Change** mit **Fill from template**.

<a id="unknown-sticker"></a>
### Ein STICKER ohne gespeicherten Schlüssel

Ohne seinen geheimen Schlüssel zeigt der Tab **No key of STICKER N is saved** (Kein Schlüssel des STICKER N
gespeichert) und das, was sich ohne Schlüssel lesen lässt: **Serial number**, **Firmware**, **Configuration version**
und **Claim** (mit dem Claim-Token, solange das Claim-Zeitfenster offen ist). **Add its key…** (Seinen Schlüssel
hinzufügen…) öffnet [„Gespeicherte STICKER“](#saved-stickers) mit bereits eingetragener Seriennummer; Sie können auch
eine Datei importieren, die den STICKER enthält. Danach öffnet **Read again** (Erneut lesen) die Seiten des Tabs.

<a id="saved-stickers"></a>
<a id="key-file"></a>
## Gespeicherte STICKER

Alles außer der Seriennummer und der Firmware-Version ist mit dem geheimen Schlüssel des Geräts verschlüsselt.
HARDWARIO Monitor bewahrt die STICKER, die es gelesen hat oder die Sie hinzugefügt haben, mit ihren Schlüsseln in einer
eigenen Datenbank auf diesem Computer auf. Die Seite **Saved STICKERs** (Gespeicherte STICKER) befindet sich in der
Leiste links (auch ohne STICKER), neben **STICKER templates** (STICKER-Vorlagen).

- Die Tabelle zeigt **Name**, **Serial number** (Seriennummer), **Tags**, **Firmware**, **Last seen** (Zuletzt
  gesehen) und **Key** (Schlüssel): **Key saved** (Schlüssel gespeichert), **No key** (Kein Schlüssel) oder **Key
  change not finished** (Schlüsselwechsel nicht abgeschlossen). Suchen Sie nach Name, Seriennummer oder Tag; ein Klick
  auf einen Spaltenkopf sortiert.
- Jeder STICKER, der in der App, auf der Kommandozeile oder von einem KI-Assistenten gelesen wird, wird hinzugefügt,
  auch einer ohne Schlüssel, damit Sie ihn finden und ihm später seinen Schlüssel geben können.
- **Add…** (Hinzufügen…) speichert einen STICKER: seine Seriennummer, einen Namen, Tags und den geheimen Schlüssel
  (32 Hexadezimalziffern), optional den Herstellerschlüssel. Schlüssel werden verschlüsselt gespeichert und nie wieder
  angezeigt; sie lassen sich nur ersetzen.
- **Rename** (Umbenennen), **Tags** und **Delete…** (Löschen…) ändern die ausgewählten STICKER. Das Löschen fragt
  zuerst nach: Die Schlüssel werden mitgelöscht, und ohne seinen Schlüssel lässt sich ein STICKER nicht über NFC
  konfigurieren. Exportieren Sie sie vorher, wenn Sie sie noch brauchen könnten.
- **Change log** (Änderungsprotokoll) listet, was Monitor vom ausgewählten STICKER gelesen oder auf ihn geschrieben
  hat: die Firmware und die geänderten Einstellungen, nie Schlüssel. **Settings › STICKER › Change log** legt fest, wie
  lange Einträge aufbewahrt werden (**30 days**, 30 Tage, **60 days**, 60 Tage, **90 days**, 90 Tage, oder **Off (no
  age limit)**, Aus (keine Altersgrenze); höchstens 200 Einträge pro STICKER).

**Settings › STICKER** (Einstellungen › STICKER) zeigt, wie viele STICKER gespeichert sind und wie viele einen
Schlüssel haben (**Open**, Öffnen, öffnet die Seite), wie die Schlüssel geschützt sind und den letzten Export mit
Schlüsseln.

<a id="key-protection"></a>
### Wie die Schlüssel geschützt sind

Die Schlüssel in der Datenbank sind mit einem Hauptschlüssel verschlüsselt. Monitor bewahrt den Hauptschlüssel im
**Schlüsselbund des Systems** auf (Windows-Anmeldeinformationsverwaltung, macOS-Schlüsselbund, der Secret Service des
Linux-Desktops, zum Beispiel GNOME Keyring oder KWallet). Ist beim Anlegen der Datenbank kein Schlüsselbund verfügbar,
bewahrt es den Hauptschlüssel in einer Schlüsseldatei im Datenordner von Monitor auf, die nur Ihr Benutzerkonto lesen
kann; die Einstellungen und `hwio doctor` melden dann **less protected** (schwächer geschützt). **Protect with the
system keychain** (Mit dem Schlüsselbund des Systems schützen) unter **Settings › STICKER** verschiebt ihn in den
Schlüsselbund, sobald einer verfügbar ist.

Die Schlüssel lassen sich nur dort verwenden, wo der Hauptschlüssel gelesen werden kann: in Ihrer Desktop-Sitzung auf
diesem Computer. In einer SSH-Sitzung oder unter einem anderen Benutzerkonto ist der Schlüsselbund möglicherweise nicht
erreichbar; Monitor meldet dann **The saved STICKER keys cannot be unlocked.** (Die gespeicherten STICKER-Schlüssel
können nicht entsperrt werden.) und liest weiterhin, was keinen Schlüssel braucht. Ein neuer Computer, ein neu
installiertes System oder ein gelöschter Eintrag im Schlüsselbund machen die gespeicherten Schlüssel unlesbar: Dann
bleibt nur Ihr Export ([Sicherung](#backup)).

<a id="import-export"></a>
### Import und Export

**Import…** (Importieren…) liest eine CSV-Datei im Format der App HARDWARIO Manager, zum Beispiel deren Export oder
eine Schlüsseldatei, die Sie früher verwendet haben:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (dezimal) ist erforderlich; `name`, `secret_key`, `vendor_key` (jeweils 32 Hexadezimalziffern; `0x`,
  Leerzeichen, `:` und `-` sind erlaubt) und `tags` (getrennt durch `;`) sind optional. Andere Spalten werden
  ignoriert.
- Bevor etwas geändert wird, zeigt der Import, was er tun würde: **New: N · Updated: N · Unchanged: N · Skipped: N**
  (Neu · Aktualisiert · Unverändert · Übersprungen), die Zeilen, die er nicht verwenden kann, und warum, sowie die
  gespeicherten STICKER, für die die Datei einen anderen Schlüssel enthält. Für diese wählen Sie einmal für den ganzen
  Import: **Keep the saved keys** (Gespeicherte Schlüssel behalten; vorausgewählt) oder **Use the file's keys**
  (Schlüssel aus der Datei verwenden; der ersetzte Schlüssel wird als vorheriger Schlüssel behalten). Ein Name oder ein
  Schlüssel, der in der Datei fehlt, entfernt nie einen gespeicherten; Tags werden hinzugefügt.
- **Export…** (Exportieren…) schreibt eine CSV-Datei `saved-stickers-<date>.csv`, die die Manager-App importieren kann:
  **Without keys** (Ohne Schlüssel; Standard) oder **With keys** (Mit Schlüsseln), **Vendor keys**
  (Herstellerschlüssel; aus) und **Tags** (ein), aller gespeicherten STICKER oder nur der ausgewählten.

Wenn HARDWARIO Monitor 2.1 zum ersten Mal startet und in einer früheren Version eine Schlüsseldatei gewählt war,
importiert es diese Datei einmalig in die leere Datenbank und meldet das. Die Datei selbst wird nicht geändert; Sie
können sie löschen, sobald Sie einen Export mit Schlüsseln an einem sicheren Ort haben.

<a id="backup"></a>
### Sicherung

Die Datenbank ist die einzige Kopie der Schlüssel auf diesem Computer. Bewahren Sie eine Kopie auf: **Export…** mit
angehakten **With keys** und **Vendor keys** und allen gespeicherten STICKER. Die Einstellungen und `hwio doctor`
erinnern Sie daran, wenn seit dem letzten solchen Export Schlüssel hinzugefügt oder geändert wurden. Zum
Wiederherstellen importieren Sie die Datei auf dem neuen Computer.

<a id="key-file-security"></a>
**Ein Export mit Schlüsseln enthält die geheimen Schlüssel im Klartext.** Wer die Datei hat, kann Ihre Geräte
konfigurieren oder zurücksetzen. Bewahren Sie sie auf einem verschlüsselten Datenträger auf, senden Sie sie nicht per
E-Mail und geben Sie sie nur Personen, die die Geräte verwalten. Monitor schreibt die Schlüssel nirgendwo anders hin:
nicht in Logs, Diagnoseberichte, das Änderungsprotokoll, die `--json`-Ausgabe oder die MCP-Tools.

Dieselbe Sorgfalt gilt für die Dateien von **LoRaWAN keys** (LoRaWAN-Schlüssel; **Export…**, Exportieren…,
**Copy**, Kopieren): Sie enthalten die LoRaWAN-Schlüssel im Klartext. Vorlagen und die Konfigurationsexporte der App
lassen die Schlüssel weg. Auf der Kommandozeile verbirgt `hwio sticker config get` die LoRaWAN-Schlüssel, außer mit
`--with-keys`; `--out FILE` schreibt sie in den Konfigurationsexport, damit `hwio sticker config set --from FILE` die
Datei wieder anwenden kann. Schützen Sie eine solche Datei wie die Schlüssel selbst.

<a id="command-line"></a>
## Kommandozeile

```sh
hwio sticker db import ~/stickers.csv                    # once: the keys into Saved STICKERs
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info                                        # status, battery, alarms
hwio sticker config get
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save
hwio sticker history
hwio sticker command sample
hwio sticker batch change application.interval_report=900 --report report.csv
hwio sticker db list                                     # the saved STICKERs, never keys
hwio sticker db export backup.csv --with-keys --vendor-keys
```

Die Kommandozeile verwendet dieselben [gespeicherten STICKER](#saved-stickers) wie die App. Schlüssel werden nie als
Argumente angegeben (der Shell-Verlauf würde sie behalten): `hwio sticker db add SERIAL --secret-key-file FILE` liest
einen Schlüssel aus einer Datei oder, mit `-`, aus der Standardeingabe.

Einstellungen heißen `<section>.<name>` wie in der STICKER-Firmware (`hwio sticker config get` listet sie auf). Ohne
`--save` bleiben die Änderungen bis zum nächsten Neustart vorgemerkt; `--save` speichert sie, und der STICKER startet
neu. Monitor wartet, bis er wieder antwortet (bis zu etwa zwei Minuten); lassen Sie den STICKER auf dem Lesegerät,
oder heben Sie ihn an und legen Sie ihn zurück, wenn die Befehlszeile oder die App danach fragt
([warum](#lift-and-replace)).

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
| The STICKER was not lifted and placed back. | Heben Sie den STICKER an, wenn die App oder die Befehlszeile danach fragt, legen Sie ihn zurück und versuchen Sie es erneut. |
| The STICKER was moved away from the reader. | Lassen Sie ihn auf dem Lesegerät. Lag er die ganze Zeit darauf, ziehen Sie das Lesegerät ab und stecken Sie es wieder an. |
| The STICKER rejected the command. | Der gespeicherte Schlüssel ist nicht der Schlüssel des Geräts. Prüfen Sie den Schlüssel unter [„Gespeicherte STICKER“](#saved-stickers). |
| The STICKER did not answer. | Versuchen Sie es erneut; wiederholt es sich, prüfen Sie den Schlüssel. |
| There is no key for this STICKER. | Fügen Sie seinen Schlüssel unter [„Gespeicherte STICKER“](#saved-stickers) hinzu oder importieren Sie eine Datei, die ihn enthält. |
| The database of saved STICKERs cannot be opened. | Führen Sie `hwio doctor` aus (**Saved STICKERs**, Gespeicherte STICKER). Stellen Sie Ihren letzten [Export mit Schlüsseln](#backup) wieder her. |
| The saved STICKER keys cannot be unlocked. | Starten Sie Monitor in Ihrer Desktop-Sitzung; oder importieren Sie Ihre exportierten Schlüssel erneut ([wie die Schlüssel geschützt sind](#key-protection)). |
