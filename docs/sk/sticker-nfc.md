# STICKER cez NFC

[Dokumentácia](index.md) › STICKER cez NFC

HARDWARIO Monitor konfiguruje HARDWARIO STICKER cez čítačku NFC pripojenú k počítaču a ponúka pritom funkcie mobilnej
aplikácie HARDWARIO Manager: informácie o zariadení, príkazy, konfiguráciu, históriu, sloty 1-Wire, kľúče LoRaWAN a
zmeny kľúčov. S firmvérom STICKER 2.0 komunikuje cez jeho schránku NFC (mailbox). Firmvér sa cez NFC nedá
aktualizovať (STICKER na to nemá bootloader); nahrajte ho cez J-Link.

Táto verzia ponúka STICKER cez NFC v príkazovom riadku (`hwio sticker`, `hwio nfc`) a ako nástroje MCP len na čítanie;
desktopová aplikácia ho bude podporovať v niektorej z ďalších verzií.

<a id="nfc-reader"></a>
## Čítačka NFC

Potrebujete čítačku PC/SC, ktorá podporuje ISO 15693 (NFC-V) s „transparentnou výmenou“ (transparent exchange) PC/SC.
Otestovaná je **ACS ACR1552**; iné čítačky môžu fungovať a v `hwio nfc readers` sa zobrazia ako **untested**
(neotestované).

- **Windows, macOS:** služba čipových kariet je súčasťou systému. Pripojte čítačku.
- **Linux:** nainštalujte službu čipových kariet a ovládač CCID a potom čítačku odpojte a znova pripojte:

  ```sh
  sudo apt install pcscd libccid
  ```

  Balík HARDWARIO Monitor pre Debian ich nainštaluje za vás. Ak `hwio doctor` hlási **NFC reader access** (prístup k
  čítačke NFC), odpojte čítačku a znova ju pripojte (služba dostane potrebné prístupové práva len pri novom
  pripojení).

Skontrolujte čítačku:

```sh
hwio nfc readers
```

ACR1552 sa zobrazí dvakrát; položka s **PICC** je slot NFC (slot **SAM** je pre moduly čipových kariet). Položte
STICKER naplocho na čítačku, stranou s anténou NFC nadol. STICKER potrebuje batériu: schránka NFC funguje len vtedy,
keď je zariadenie napájané.

<a id="lift-and-replace"></a>
Firmvér zariadenia STICKER sa prebúdza, keď sa objaví pole NFC čítačky, preto musí Monitor niekedy pole reštartovať:
po reštarte zariadenia STICKER (`--save`, príkazy na reštart, reset a zmenu kľúčov) a asi po dvoch minútach bez
odpovede. Pole kvôli tomu vypína a zapína len pri ACR1552; pri iných čítačkách to môže spôsobiť, že čítačka tag
stratí, kým ju neodpojíte (stalo sa pri ACS ACR1581). Pri takých čítačkách sa príkazový riadok namiesto toho opýta:
keď vypíše **Lift the STICKER and place it back.**, na chvíľu STICKER zdvihnite a položte ho späť na čítačku. `hwio nfc
readers` ukazuje spôsob v stĺpci **FIELD RECOVERY** (`rf-off-on` alebo `ask-user`).

<a id="key-file"></a>
## Súbor s kľúčmi

Všetko okrem sériového čísla a verzie firmvéru je šifrované tajným kľúčom zariadenia. Monitor číta kľúče zo súboru CSV
vo formáte aplikácie HARDWARIO Manager:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (desiatkovo) je povinný; `name`, `secret_key`, `vendor_key` (každý 32 šestnástkových číslic; povolené sú
  `0x`, medzery, `:` a `-`) a `tags` (oddelené `;`) sú nepovinné. Ostatné stĺpce sa zachovajú.
- Súbor zadajte voľbou `--keys FILE` alebo premennou prostredia `HWIO_STICKER_KEYS`.
- Keď Monitor mení kľúč (`hwio sticker set-key`, `vendor-reset`), zapíše súbor **skôr**, než odošle príkaz: zálohu
  `FILE.bak`, nový kľúč do `secret_key` a starý do stĺpca `previous_secret_key`. Predchádzajúci kľúč sa odstráni, len
  čo STICKER odpovie s novým kľúčom. Ak sa súbor nedá zapísať, príkaz sa neodošle.

<a id="key-file-security"></a>
**Súbor s kľúčmi obsahuje tajné kľúče ako obyčajný text.** Ktokoľvek, kto má súbor, môže vaše zariadenia konfigurovať
alebo resetovať. Uchovávajte ho na šifrovanom disku, neposielajte ho e-mailom a dávajte ho len ľuďom, ktorí zariadenia
spravujú. Monitor kľúče nikam inam nezapisuje: do logov, diagnostických správ, výstupu `--json` ani do nástrojov MCP.

<a id="command-line"></a>
## Príkazový riadok

```sh
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info --keys ~/stickers.csv                  # status, battery, alarms
hwio sticker config get --keys ~/stickers.csv
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save --keys ~/stickers.csv
hwio sticker history --keys ~/stickers.csv
hwio sticker command sample --keys ~/stickers.csv
```

Nastavenia sa volajú `<section>.<name>` ako vo firmvéri STICKER (`hwio sticker config get` ich vypíše). Bez `--save`
zostanú zmeny pripravené do ďalšieho reštartu; `--save` ich uloží a STICKER sa reštartuje. Monitor čaká, kým znova
odpovie (najviac asi dve minúty); nechajte STICKER na čítačke, alebo ho zdvihnite a položte späť, keď o to príkazový
riadok požiada ([prečo](#lift-and-replace)).

Príkazy, ktoré reštartujú, resetujú alebo menia kľúče, sa pred spustením opýtajú; v skriptoch pridajte `--yes`. Všetky
príkazy opisuje [Príkazový riadok](../en/cli.md#sticker-over-nfc-hwio-sticker).

<a id="trouble"></a>
## Keď niečo nefunguje

| Správa | Čo robiť |
|---|---|
| The smart-card service (PC/SC) is not available. | Linux: nainštalujte `pcscd` a `libccid`, odpojte a znova pripojte čítačku, spustite `hwio doctor`. |
| No NFC reader is connected. | Pripojte čítačku; v Linuxe ju po inštalácii `libccid` odpojte a znova pripojte. |
| No STICKER on the reader. | Položte STICKER naplocho na čítačku, anténou nadol; dajte mu niekoľko sekúnd. |
| The STICKER does not respond. | Skontrolujte batériu; po jej vložení počkajte niekoľko sekúnd. |
| This STICKER runs firmware 1.4 … | Aktualizujte firmvér cez J-Link alebo použite aplikáciu Manager v Androide. |
| The STICKER firmware does not answer. | Firmvér 2.0 zamrzol: vyberte batériu, vložte ju znova a položte STICKER späť na čítačku. |
| The STICKER was not lifted and placed back. | Zdvihnite STICKER, keď o to príkazový riadok požiada, položte ho späť a skúste to znova. |
| The STICKER was moved away from the reader. | Nechajte ho na čítačke. Ak bol na nej celý čas, odpojte čítačku a znova ju pripojte. |
| The STICKER rejected the command. | Kľúč v súbore s kľúčmi nie je kľúčom zariadenia. Skontrolujte, či je súbor aktuálny. |
| The STICKER did not answer. | Skúste to znova; ak sa to opakuje, skontrolujte kľúč. |
