# Dokumentacja HARDWARIO Monitor

HARDWARIO Monitor to narzędzie do obsługi konsoli, logów i wgrywania firmware w urządzeniach HARDWARIO CHESTER:
aplikacja desktopowa (`hwio-monitor`) i narzędzie wiersza poleceń (`hwio`) dla systemów Windows, macOS i Linux.
Komunikuje się z urządzeniem przez sondę SEGGER J-Link i przez Bluetooth LE, a HARDWARIO STICKER konfiguruje przez
czytnik NFC.

Inne języki: [Čeština](../cs/index.md) · [Deutsch](../de/index.md) · [Slovenčina](../sk/index.md) ·
[English](../en/index.md)

## Podręcznik użytkownika

1. [Instalacja](install.md): pakiety, SEGGER J-Link Software, nRF Util, dostęp USB w systemie Linux
2. [Pierwsze kroki](getting-started.md): podłączanie CHESTER, karty, ustawienia, pomoc
3. [Konsola](console.md): powłoka i log, wyszukiwanie i filtrowanie, historia, pliki wsadowe, pliki konsoli
4. [Wgrywanie firmware](flashing.md): firmware aplikacji i LTE, identyfikatory z katalogu, UICR, kasowanie, recover
5. [Bluetooth LE](bluetooth.md): konsola przez Bluetooth, parowanie
6. [Zdalne wsparcie](remote-support.md): udostępnianie konsoli wsparciu HARDWARIO, dołączanie do sesji
7. [STICKER przez NFC](sticker-nfc.md): konfiguracja STICKER przez czytnik NFC, narzędzia i szablony, plik kluczy
   (dostępne od HARDWARIO Monitor 2.1)
8. [Aktualizacja firmware STICKER](sticker-firmware.md): wgrywanie firmware do STICKER przez J-Link, aktualizacja
   z firmware 1.4 (dostępne od HARDWARIO Monitor 2.1)
9. [Rozwiązywanie problemów](troubleshooting.md): typowe problemy i wszystkie kody błędów
10. [Prywatność i przechowywane dane](privacy.md): sprawdzanie aktualizacji, raport diagnostyczny, miejsca przechowywania danych

## Dokumentacja referencyjna (tylko po angielsku)

- [Wiersz poleceń](../en/cli.md): wszystkie polecenia `hwio`, wyjście JSON, kody wyjścia
- [Migracja z py-hardwario](../en/cli-migration.md): `hardwario` → `hwio`
- [Serwer MCP](../en/mcp.md): `hwio mcp` dla asystentów AI

Ta dokumentacja opisuje HARDWARIO Monitor 2.0.
