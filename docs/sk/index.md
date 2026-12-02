# Dokumentácia HARDWARIO Monitor

HARDWARIO Monitor je nástroj na konzolu, log a nahrávanie firmvéru pre zariadenia HARDWARIO CHESTER: desktopová
aplikácia (`hwio-monitor`) a nástroj pre príkazový riadok (`hwio`) pre Windows, macOS a Linux. So zariadením
komunikuje cez sondu SEGGER J-Link a cez Bluetooth LE a HARDWARIO STICKER konfiguruje cez čítačku NFC.

Ďalšie jazyky: [English](../en/index.md) · [Čeština](../cs/index.md) · [Deutsch](../de/index.md) ·
[Polski](../pl/index.md)

## Používateľská príručka

1. [Inštalácia](install.md): balíky, SEGGER J-Link Software, nRF Util, prístup k USB v Linuxe
2. [Začíname](getting-started.md): pripojenie zariadenia CHESTER, karty, nastavenia, pomocník
3. [Konzola](console.md): shell a log, vyhľadávanie a filter, história, dávkové súbory, súbory konzoly
4. [Nahrávanie firmvéru](flashing.md): aplikačný a LTE firmvér, ID z katalógu, UICR, vymazanie, obnovenie
5. [Bluetooth LE](bluetooth.md): konzola cez Bluetooth, párovanie
6. [Vzdialená podpora](remote-support.md): zdieľanie konzoly s podporou HARDWARIO, pripojenie k relácii
7. [STICKER cez NFC](sticker-nfc.md): konfigurácia STICKER cez čítačku NFC, nástroje a šablóny, súbor s kľúčmi
   (k dispozícii od HARDWARIO Monitor 2.1)
8. [Aktualizácia firmvéru STICKER](sticker-firmware.md): nahrávanie STICKER cez J-Link, aktualizácia z firmvéru 1.4
   (k dispozícii od HARDWARIO Monitor 2.1)
9. [Riešenie problémov](troubleshooting.md): časté problémy a všetky kódy chýb
10. [Súkromie a uložené údaje](privacy.md): kontrola aktualizácií, diagnostická správa, kde sú uložené údaje

## Referenčná príručka (len v angličtine)

- [Príkazový riadok](../en/cli.md): všetky príkazy `hwio`, výstup JSON, návratové kódy
- [Prechod z py-hardwario](../en/cli-migration.md): `hardwario` → `hwio`
- [MCP server](../en/mcp.md): `hwio mcp` pre AI asistentov

Táto dokumentácia opisuje HARDWARIO Monitor 2.0.
