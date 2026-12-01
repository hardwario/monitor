# STICKER cez NFC

[Dokumentácia](index.md) › STICKER cez NFC

HARDWARIO Monitor konfiguruje HARDWARIO STICKER cez čítačku NFC pripojenú k počítaču a ponúka pritom funkcie mobilnej
aplikácie HARDWARIO Manager. S firmvérom STICKER 2.0 komunikuje cez jeho schránku NFC (mailbox). Firmvér sa cez NFC
nedá aktualizovať (STICKER na to nemá bootloader); nahrajte ho cez J-Link: pozrite si
[Aktualizácia firmvéru STICKER](sticker-firmware.md).

- **Desktopová aplikácia** zobrazuje informácie o zariadení, spúšťa príkazy a upravuje konfiguráciu vrátane alarmov
  ([V desktopovej aplikácii](#desktop-app)).
- **Príkazový riadok** (`hwio sticker`, `hwio nfc`) okrem toho číta históriu a spravuje sloty 1-Wire, kľúče LoRaWAN
  a zmeny kľúčov ([Príkazový riadok](#command-line)).
- **AI asistenti** dostanú nástroje MCP len na čítanie ([MCP server](../en/mcp.md)).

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
stratí, kým ju neodpojíte (stalo sa pri ACS ACR1581). Pri takých čítačkách sa Monitor namiesto toho opýta: keď
aplikácia (v lište zariadenia karty a v priebehu bežiaceho príkazu) alebo príkazový riadok zobrazí **Lift the STICKER
and place it back.** (zdvihnite STICKER a položte ho späť), na chvíľu STICKER zdvihnite a položte ho späť na čítačku.
`hwio nfc readers` ukazuje spôsob v stĺpci **FIELD RECOVERY** (`rf-off-on` alebo `ask-user`).

<a id="desktop-app"></a>
## V desktopovej aplikácii

<a id="connect-via-nfc"></a>
### Pripojenie cez NFC

1. Na karte **New device** (nové zariadenie) zvoľte **Connect via** (pripojiť cez) › **NFC**. **Read a STICKER**
   (prečítať STICKER) zobrazuje čítačky NFC pripojené k tomuto počítaču s označením **Tag present** (tag je na
   čítačke) alebo **No tag** (žiadny tag); zoznam sa obnovuje sám. Jediná čítačka sa vyberie automaticky; čítačka,
   ktorú používa iná karta, má označenie **In use (tab N)** (používa sa, karta N).
2. Položte STICKER na čítačku. Stavový riadok sa zmení z **Place the STICKER on the reader.** (položte STICKER na
   čítačku) na **Reading STICKER…** (číta sa STICKER…) a STICKER sa otvorí v karte.

Bez čítačky stránka zobrazí **No NFC reader** (žiadna čítačka NFC) s tlačidlom **Run checks** (spustiť kontroly),
ktoré otvorí diagnostickú správu (tá skontroluje aj službu čipových kariet). STICKER, ktorý položíte na čítačku
neskôr, sa otvorí vo vlastnej karte; STICKER, ktorý už kartu má, sa vráti do tejto karty.

<a id="sticker-tab"></a>
### Karta STICKER

Karta sa volá podľa zariadenia STICKER (jeho názov zo [súboru s kľúčmi](#key-file), napríklad **STICKER · Front
door**). Jej stránky sú **Info** (informácie), **Commands** (príkazy) a **Configuration** (konfigurácia)
(<kbd>Ctrl</kbd>+<kbd>1</kbd>, <kbd>Ctrl</kbd>+<kbd>2</kbd>, <kbd>Ctrl</kbd>+<kbd>3</kbd>).

**Lišta zariadenia** v hornej časti zobrazuje čítačku a stav zariadenia STICKER: **On the reader** (na čítačke),
**Reading STICKER…** (číta sa STICKER…), **Waiting for the STICKER to restart (up to 2 min)…** (čaká sa na reštart
zariadenia STICKER, najviac 2 min), **Lift the STICKER and place it back.** ([prečo](#lift-and-replace)), **Not on the
reader — place it back to continue** (nie je na čítačke — položte ho späť a pokračujte) alebo **Stopped — read the
STICKER again** (zastavené — prečítajte STICKER znova). Má dve tlačidlá:

- **Read again** (prečítať znova) znova prečíta STICKER na čítačke; stránky zobrazia nové hodnoty.
- **Choose another device** (vybrať iné zariadenie) vráti kartu na **Choose a device** (vyberte zariadenie).

Keď STICKER z čítačky zdvihnete, karta si ponechá prečítané údaje a zobrazí ich len na čítanie. Položte rovnaký
STICKER späť a karta ho sama prečíta znova, aj po zrušenom príkaze. Iný STICKER položený na čítačku sa otvorí vo
vlastnej karte.

<a id="info-page"></a>
### Informácie

- Prvá karta zobrazuje **Name** (názov), **Serial number** (sériové číslo), **Firmware** (firmvér), **Configuration
  version** (verzia konfigurácie), **Claim** (prevzatie: **Open for claiming**, otvorené na prevzatie, alebo **Not
  open for claiming**, nie je otvorené na prevzatie), **Battery** (batéria) a **Last fault** (posledná chyba) a
  stavové príznaky zariadenia STICKER ako štítky (napríklad **Low battery**, slabá batéria, alebo **Time not set**,
  čas nie je nastavený). **Read again** ju prečíta znova; **Update firmware over J-Link…** (aktualizovať firmvér cez
  J-Link…) otvorí [Aktualizáciu firmvéru STICKER](sticker-firmware.md) v novej karte.
- **Radio** (rádio) zobrazuje stav spojenia LoRaWAN a jeho počítadlá.
- **Sensors** (senzory) zobrazuje hodnoty po **Measure now** (zmerať teraz). STICKER prečíta všetky senzory a hodnoty
  zároveň odošle cez LoRaWAN.

<a id="commands-page"></a>
### Príkazy

Príkazy sú v troch skupinách:

| Skupina | Príkazy |
|---|---|
| **Tools** (nástroje) | **Sync time** (synchronizovať čas), **Sample data** (odobrať vzorku), **LoRaWAN join** (pripojiť k LoRaWAN), **Buzzer** (bzučiak) |
| **Maintenance** (údržba) | **Save settings** (uložiť nastavenia), **Reboot** (reštartovať), **Reset counters** (vynulovať počítadlá), **Calibration mode** (kalibračný režim) |
| **Reset** | **Device reset** (reset zariadenia), **LoRaWAN reset** (reset LoRaWAN), **Factory reset** (obnovenie výrobných nastavení) |

Každý riadok uvádza, čo príkaz robí. Príkazy skupín **Maintenance** a **Reset** sa najprv opýtajú a uvedú následok,
napríklad **The STICKER restarts and loses its LoRaWAN session.** (STICKER sa reštartuje a stratí reláciu LoRaWAN)
pri **LoRaWAN reset**. Výsledok sa zobrazí pod príkazom. Po príkaze, ktorý STICKER reštartuje, stránka čaká asi dve
minúty, kým znova odpovie (**Waiting for the STICKER to restart (up to 2 min)…**, s tlačidlom **Cancel**). Kým príkaz
beží, zatvorenie karty sa najprv opýta.

<a id="configuration-page"></a>
### Konfigurácia

Stránka prečíta konfiguráciu zariadenia STICKER, keď sa karta otvorí; **Read from device** (prečítať zo zariadenia)
ju prečíta znova. Nastavenia sú v sekciách **LoRaWAN**, **Measurement & reporting** (meranie a odosielanie),
**Sensors** (senzory), **History** (história), **Alarms** (alarmy) a **Keys** (kľúče).

- Zmenené nastavenie je zvýraznené a zobrazuje hodnotu v zariadení STICKER (**On the device: 900 s**, v zariadení:
  900 s). Neplatná hodnota ukáže, čo je povolené (napríklad **Enter a whole number from 60 to 86400.**, zadajte celé
  číslo od 60 do 86400), a zablokuje uloženie.
- **History** vyberá **Recorded values** (zaznamenávané hodnoty, najviac 24) a odhaduje, ako dlho ich STICKER
  uchová (**The STICKER keeps about … of history.**, STICKER uchová históriu asi za …).
- **Keys** zobrazuje kľúče LoRaWAN zamaskované; **Show** (zobraziť) kľúč na tejto stránke odkryje a umožní ho upraviť.
- Lišta v dolnej časti zobrazuje **No changes** (žiadne zmeny) alebo **Changed settings: N** (zmenené nastavenia: N)
  a **NFC messages to write: N** (správy NFC na zápis: N). **Revert to read values** (vrátiť prečítané hodnoty) zmeny
  zahodí. **Save to device** (uložiť do zariadenia) zapíše len zmenené nastavenia; STICKER ich uloží a reštartuje sa.
  Pred **Save to device** sa do zariadenia STICKER nič neodošle.

<a id="alarms"></a>
**Alarms** zobrazuje pravidlá alarmov zariadenia STICKER (najviac 16), každé s prepínačom, ktorý ho zapína alebo
vypína, a tlačidlami **Edit** (upraviť) a **Delete** (odstrániť). **Add alarm** (pridať alarm) a **Edit** otvoria v
karte sprievodcu s tromi krokmi: **Sensor** (senzor: vstavaný senzor alebo slot 1-Wire), **Value** (hodnota:
meraná veličina, ktorá sa sleduje) a **Condition** (podmienka: napríklad dolná a horná hranica a ako dlho musí hodnota
zostať mimo nich). Jeho posledné tlačidlo, **Add alarm** alebo **Apply changes** (použiť zmeny), zmení len formulár;
alarm sa zapíše tlačidlom **Save to device**. Kým je sprievodca otvorený, ostatné stránky karty si môžete naďalej
prezerať. **Delete** sa najprv opýta; STICKER si alarm ponechá do **Save to device**.

<a id="unsaved-changes"></a>
Neuložené zmeny (aj otvorený sprievodca alarmom) sa nestratia potichu. **Read from device**, **Revert to read
values**, zatvorenie karty, **Choose another device** a ukončenie HARDWARIO Monitor sa najprv opýtajú **Discard**
(zahodiť) alebo **Stay** (zostať). Odchod zo stránky **Configuration** sa opýta len vtedy, keď sa zmenili nastavenia.
Prepnutie na inú kartu alebo do nastavení (Settings) zmeny ponechá a nepýta sa.

<a id="unknown-sticker"></a>
### STICKER, ktorý nie je v súbore s kľúčmi

Bez tajného kľúča zobrazí karta **STICKER N is not in the key file** (STICKER N nie je v súbore s kľúčmi) s tlačidlom
**Choose key file…** (vybrať súbor s kľúčmi…) a to, čo sa dá prečítať bez kľúča: **Serial number**, **Firmware**,
**Configuration version** a **Claim** (s tokenom na prevzatie, kým je otvorené okno na prevzatie). Keď vyberiete
súbor s kľúčmi, ktorý tento STICKER obsahuje, karta otvorí svoje stránky.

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
- V desktopovej aplikácii vyberte súbor v **Settings › STICKER** (**Key file**, súbor s kľúčmi, **Browse…**; zobrazuje
  sa v každom režime). Sekcia zobrazuje **Devices in the key file: N** (zariadenia v súbore s kľúčmi: N) a riadky,
  ktoré sa nedali použiť. HARDWARIO Monitor súbor načíta znova, keď sa na disku zmení; **Load again** (načítať znova)
  to urobí okamžite.
- V príkazovom riadku zadajte súbor voľbou `--keys FILE` alebo premennou prostredia `HWIO_STICKER_KEYS`.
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
| This STICKER runs firmware 1.4 … | [Aktualizujte firmvér cez J-Link](sticker-firmware.md) (v aplikácii **Update over J-Link…**, aktualizovať cez J-Link…) alebo použite aplikáciu Manager v Androide. |
| The STICKER firmware does not answer. | Firmvér 2.0 zamrzol: vyberte batériu, vložte ju znova a položte STICKER späť na čítačku. |
| The STICKER was not lifted and placed back. | Zdvihnite STICKER, keď o to príkazový riadok požiada, položte ho späť a skúste to znova. |
| The STICKER was moved away from the reader. | Nechajte ho na čítačke. Ak bol na nej celý čas, odpojte čítačku a znova ju pripojte. |
| The STICKER rejected the command. | Kľúč v súbore s kľúčmi nie je kľúčom zariadenia. Skontrolujte, či je súbor aktuálny. |
| The STICKER did not answer. | Skúste to znova; ak sa to opakuje, skontrolujte kľúč. |
