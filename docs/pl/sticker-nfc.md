# STICKER przez NFC

[Dokumentacja](index.md) › STICKER przez NFC

HARDWARIO Monitor konfiguruje HARDWARIO STICKER przez czytnik NFC podłączony do komputera, oferując funkcje aplikacji
mobilnej HARDWARIO Manager: informacje o urządzeniu, polecenia, konfigurację, historię, sloty 1-Wire, klucze LoRaWAN i
zmiany kluczy. Komunikuje się z firmware STICKER 2.0 przez jego skrzynkę NFC (mailbox). Firmware nie można
zaktualizować przez NFC (STICKER nie ma do tego bootloadera); wgraj go przez J-Link.

Ta wersja udostępnia STICKER przez NFC w wierszu poleceń (`hwio sticker`, `hwio nfc`) oraz jako narzędzia MCP tylko do
odczytu; aplikacja desktopowa otrzyma tę funkcję w jednej z kolejnych wersji.

<a id="nfc-reader"></a>
## Czytnik NFC

Potrzebny jest czytnik PC/SC obsługujący ISO 15693 (NFC-V) z „wymianą transparentną” (transparent exchange) PC/SC.
Przetestowany jest **ACS ACR1552**; inne czytniki mogą działać i są oznaczone w `hwio nfc readers` jako **untested**
(nieprzetestowany).

- **Windows, macOS:** usługa kart inteligentnych jest częścią systemu. Podłącz czytnik.
- **Linux:** zainstaluj usługę kart inteligentnych i sterownik CCID, a następnie odłącz i ponownie podłącz czytnik:

  ```sh
  sudo apt install pcscd libccid
  ```

  Pakiet Debian HARDWARIO Monitor instaluje je automatycznie. Jeśli `hwio doctor` zgłasza **NFC reader access**
  (dostęp do czytnika NFC), odłącz czytnik i podłącz go ponownie (usługa otrzymuje potrzebne uprawnienia dostępu tylko
  przy nowym połączeniu).

Sprawdź czytnik:

```sh
hwio nfc readers
```

ACR1552 pokazuje dwie pozycje; ta z **PICC** to slot NFC (slot **SAM** służy do modułów kart inteligentnych). Połóż
STICKER płasko na czytniku, stroną z anteną NFC w dół. STICKER potrzebuje baterii: skrzynka NFC działa tylko wtedy,
gdy urządzenie jest zasilane.

<a id="lift-and-replace"></a>
Firmware STICKER budzi się, gdy pojawia się pole NFC czytnika, dlatego Monitor musi czasem uruchomić pole ponownie: po
restarcie urządzenia STICKER (`--save`, polecenia restartu, resetu i zmiany kluczy) oraz po około dwóch minutach bez
odpowiedzi. Tylko w ACR1552 Monitor wyłącza i włącza w tym celu pole; w innych czytnikach może to spowodować, że
czytnik straci tag, dopóki nie zostanie odłączony (zaobserwowano w ACS ACR1581). W takich czytnikach wiersz poleceń
zamiast tego prosi: gdy wypisze **Lift the STICKER and place it back.**, podnieś na chwilę STICKER i połóż go
z powrotem na czytniku. `hwio nfc readers` pokazuje metodę w kolumnie **FIELD RECOVERY** (`rf-off-on` lub `ask-user`).

<a id="key-file"></a>
## Plik kluczy

Wszystko poza numerem seryjnym i wersją firmware jest szyfrowane kluczem tajnym urządzenia. Monitor odczytuje klucze z
pliku CSV w formacie aplikacji HARDWARIO Manager:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (dziesiętnie) jest wymagany; `name`, `secret_key`, `vendor_key` (każdy po 32 cyfry szesnastkowe; dozwolone
  są `0x`, spacje, `:` i `-`) oraz `tags` (rozdzielone `;`) są opcjonalne. Pozostałe kolumny są zachowywane.
- Wskaż plik opcją `--keys FILE` lub zmienną środowiskową `HWIO_STICKER_KEYS`.
- Gdy Monitor zmienia klucz (`hwio sticker set-key`, `vendor-reset`), zapisuje plik **przed** wysłaniem polecenia:
  kopię zapasową `FILE.bak`, nowy klucz w `secret_key` i stary w kolumnie `previous_secret_key`. Poprzedni klucz jest
  usuwany, gdy tylko STICKER odpowie z nowym kluczem. Jeśli nie można zapisać pliku, polecenie nie jest wysyłane.

<a id="key-file-security"></a>
**Plik kluczy zawiera klucze tajne w postaci jawnego tekstu.** Każdy, kto ma ten plik, może konfigurować lub resetować
Twoje urządzenia. Przechowuj go na zaszyfrowanym dysku, nie wysyłaj go e-mailem i przekazuj go tylko osobom, które
zarządzają urządzeniami. Monitor nigdzie indziej nie zapisuje kluczy: ani w logach, ani w raportach diagnostycznych,
ani w wyjściu `--json`, ani w narzędziach MCP.

<a id="command-line"></a>
## Wiersz poleceń

```sh
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info --keys ~/stickers.csv                  # status, battery, alarms
hwio sticker config get --keys ~/stickers.csv
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save --keys ~/stickers.csv
hwio sticker history --keys ~/stickers.csv
hwio sticker command sample --keys ~/stickers.csv
```

Ustawienia mają nazwy `<section>.<name>` jak w firmware STICKER (`hwio sticker config get` je wyświetla). Bez `--save`
zmiany pozostają przygotowane do następnego restartu; `--save` je zapisuje, a STICKER się restartuje. Monitor czeka,
aż znów odpowie (do około dwóch minut); pozostaw STICKER na czytniku albo podnieś go i połóż z powrotem, gdy wiersz
poleceń o to poprosi ([dlaczego](#lift-and-replace)).

Polecenia, które restartują, resetują lub zmieniają klucze, pytają o potwierdzenie przed wykonaniem; w skryptach dodaj
`--yes`. Wszystkie polecenia opisuje [Wiersz poleceń](../en/cli.md#sticker-over-nfc-hwio-sticker).

<a id="trouble"></a>
## Gdy coś nie działa

| Komunikat | Co zrobić |
|---|---|
| The smart-card service (PC/SC) is not available. | Linux: zainstaluj `pcscd` i `libccid`, odłącz i ponownie podłącz czytnik, uruchom `hwio doctor`. |
| No NFC reader is connected. | Podłącz czytnik; w systemie Linux odłącz go i podłącz ponownie po zainstalowaniu `libccid`. |
| No STICKER on the reader. | Połóż STICKER płasko na czytniku, anteną w dół; odczekaj kilka sekund. |
| The STICKER does not respond. | Sprawdź baterię; po jej włożeniu odczekaj kilka sekund. |
| This STICKER runs firmware 1.4 … | Zaktualizuj firmware przez J-Link lub użyj aplikacji Manager na Androidzie. |
| The STICKER firmware does not answer. | Firmware 2.0 się zawiesił: wyjmij baterię, włóż ją ponownie i połóż STICKER z powrotem na czytniku. |
| The STICKER was not lifted and placed back. | Podnieś STICKER, gdy wiersz poleceń o to poprosi, połóż go z powrotem i spróbuj ponownie. |
| The STICKER was moved away from the reader. | Pozostaw go na czytniku. Jeśli leżał na nim cały czas, odłącz czytnik i podłącz go ponownie. |
| The STICKER rejected the command. | Klucz w pliku kluczy nie jest kluczem urządzenia. Sprawdź, czy plik jest aktualny. |
| The STICKER did not answer. | Spróbuj ponownie; jeśli to się powtarza, sprawdź klucz. |
