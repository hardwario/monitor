# STICKER über NFC

[Dokumentation](index.md) › STICKER über NFC

HARDWARIO Monitor konfiguriert HARDWARIO STICKER über ein NFC-Lesegerät, das am Computer angeschlossen ist, mit den
Funktionen der mobilen App HARDWARIO Manager: Geräteinformationen, Befehle, die Konfiguration, der Verlauf,
1-Wire-Slots, LoRaWAN-Schlüssel und Schlüsseländerungen. Mit der STICKER-Firmware 2.0 kommuniziert es über ihre
NFC-Mailbox. Die Firmware lässt sich nicht über NFC aktualisieren (STICKER hat dafür keinen Bootloader); flashen Sie
sie über den J-Link.

Diese Version bietet STICKER über NFC auf der Kommandozeile an (`hwio sticker`, `hwio nfc`) und als schreibgeschützte
MCP-Tools; die Desktop-App folgt in einer späteren Version.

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
Bei diesen Lesegeräten fragt die Befehlszeile stattdessen: Wenn sie **Lift the STICKER and place it back.** ausgibt,
heben Sie den STICKER kurz an und legen Sie ihn wieder auf das Lesegerät. `hwio nfc readers` zeigt das Verfahren in
der Spalte **FIELD RECOVERY** (`rf-off-on` oder `ask-user`).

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
- Geben Sie die Datei mit `--keys FILE` oder der Umgebungsvariablen `HWIO_STICKER_KEYS` an.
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
| This STICKER runs firmware 1.4 … | Aktualisieren Sie die Firmware über den J-Link, oder verwenden Sie die Manager-App unter Android. |
| The STICKER firmware does not answer. | Die Firmware 2.0 hängt: Nehmen Sie die Batterie heraus, setzen Sie sie wieder ein und legen Sie den STICKER zurück auf das Lesegerät. |
| The STICKER was not lifted and placed back. | Heben Sie den STICKER an, wenn die Befehlszeile danach fragt, legen Sie ihn zurück und versuchen Sie es erneut. |
| The STICKER was moved away from the reader. | Lassen Sie ihn auf dem Lesegerät. Lag er die ganze Zeit darauf, ziehen Sie das Lesegerät ab und stecken Sie es wieder an. |
| The STICKER rejected the command. | Der Schlüssel in der Schlüsseldatei ist nicht der Schlüssel des Geräts. Prüfen Sie, ob die Datei aktuell ist. |
| The STICKER did not answer. | Versuchen Sie es erneut; wiederholt es sich, prüfen Sie den Schlüssel. |
