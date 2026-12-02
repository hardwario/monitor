# Dokumentation zu HARDWARIO Monitor

HARDWARIO Monitor ist das Konsolen-, Log- und Flash-Werkzeug für HARDWARIO-CHESTER-Geräte: eine Desktop-App
(`hwio-monitor`) und ein Kommandozeilenwerkzeug (`hwio`) für Windows, macOS und Linux. Es kommuniziert mit dem Gerät
über eine SEGGER-J-Link-Probe und über Bluetooth LE und konfiguriert HARDWARIO STICKER über ein NFC-Lesegerät.

Andere Sprachen: [English](../en/index.md) · [Čeština](../cs/index.md) · [Slovenčina](../sk/index.md) ·
[Polski](../pl/index.md)

## Benutzerhandbuch

1. [Installation](install.md): Pakete, SEGGER J-Link Software, nRF Util, USB-Zugriff unter Linux
2. [Erste Schritte](getting-started.md): einen CHESTER verbinden, Tabs, Einstellungen, Hilfe
3. [Konsole](console.md): Shell und Log, Suchen und Filtern, Verlauf, Batch-Dateien, Konsolendateien
4. [Flashen](flashing.md): Anwendungs- und LTE-Firmware, Katalog-IDs, UICR, Löschen, Recover
5. [Bluetooth LE](bluetooth.md): die Konsole über Bluetooth, Kopplung
6. [Fernsupport](remote-support.md): die Konsole für den HARDWARIO-Support freigeben, einer Sitzung beitreten
7. [STICKER über NFC](sticker-nfc.md): STICKER über ein NFC-Lesegerät konfigurieren, Werkzeuge und Vorlagen, die
   Schlüsseldatei (verfügbar ab HARDWARIO Monitor 2.1)
8. [STICKER-Firmware aktualisieren](sticker-firmware.md): STICKER über J-Link flashen, Update von Firmware 1.4
   (verfügbar ab HARDWARIO Monitor 2.1)
9. [Fehlerbehebung](troubleshooting.md): häufige Probleme und alle Fehlercodes
10. [Datenschutz und gespeicherte Daten](privacy.md): Update-Prüfung, Diagnosebericht, wo Daten gespeichert werden

## Referenz (nur auf Englisch)

- [Kommandozeile](../en/cli.md): alle `hwio`-Befehle, JSON-Ausgabe, Exit-Codes
- [Umstieg von py-hardwario](../en/cli-migration.md): `hardwario` → `hwio`
- [MCP-Server](../en/mcp.md): `hwio mcp` für KI-Assistenten

Diese Dokumentation beschreibt HARDWARIO Monitor 2.0.
