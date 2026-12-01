# STICKER přes NFC

[Dokumentace](index.md) › STICKER přes NFC

HARDWARIO Monitor konfiguruje HARDWARIO STICKER přes čtečku NFC připojenou k počítači a nabízí přitom funkce mobilní
aplikace HARDWARIO Manager: informace o zařízení, příkazy, konfiguraci, historii, sloty 1-Wire, klíče LoRaWAN a změny
klíčů. S firmwarem STICKER 2.0 komunikuje přes jeho schránku NFC (mailbox). Firmware nelze přes NFC aktualizovat
(STICKER pro to nemá bootloader); nahrajte ho přes J-Link.

Tato verze nabízí STICKER přes NFC v příkazové řádce (`hwio sticker`, `hwio nfc`) a jako nástroje MCP jen pro čtení;
desktopová aplikace ho bude podporovat v některé z dalších verzí.

<a id="nfc-reader"></a>
## Čtečka NFC

Potřebujete čtečku PC/SC, která podporuje ISO 15693 (NFC-V) s „transparentní výměnou“ (transparent exchange) PC/SC.
Otestovaná je **ACS ACR1552**; jiné čtečky mohou fungovat a v `hwio nfc readers` se zobrazí jako **untested**
(neotestováno).

- **Windows, macOS:** služba čipových karet je součástí systému. Připojte čtečku.
- **Linux:** nainstalujte službu čipových karet a ovladač CCID a potom čtečku odpojte a znovu připojte:

  ```sh
  sudo apt install pcscd libccid
  ```

  Balíček HARDWARIO Monitor pro Debian je nainstaluje za vás. Pokud `hwio doctor` hlásí **NFC reader access**
  (přístup ke čtečce NFC), odpojte čtečku a znovu ji připojte (služba získá potřebná přístupová práva jen při novém
  připojení).

Zkontrolujte čtečku:

```sh
hwio nfc readers
```

ACR1552 se zobrazí dvakrát; položka s **PICC** je slot NFC (slot **SAM** je pro moduly čipových karet). Položte
STICKER naplocho na čtečku, stranou s anténou NFC dolů. STICKER potřebuje baterii: schránka NFC funguje jen tehdy,
když je zařízení napájené.

<a id="lift-and-replace"></a>
Firmware zařízení STICKER se probouzí, když se objeví pole NFC čtečky, proto musí Monitor někdy pole restartovat: po
restartu zařízení STICKER (`--save`, příkazy pro restart, reset a změnu klíčů) a asi po dvou minutách bez odpovědi.
Pole kvůli tomu vypíná a zapíná jen u ACR1552; u jiných čteček to může způsobit, že čtečka tag ztratí, dokud ji
neodpojíte (stalo se u ACS ACR1581). U takových čteček se příkazová řádka místo toho zeptá: když vypíše **Lift the
STICKER and place it back.**, na chvíli STICKER zvedněte a položte ho zpět na čtečku. `hwio nfc readers` ukazuje
způsob ve sloupci **FIELD RECOVERY** (`rf-off-on` nebo `ask-user`).

<a id="key-file"></a>
## Soubor s klíči

Všechno kromě sériového čísla a verze firmwaru je šifrované tajným klíčem zařízení. Monitor čte klíče ze souboru CSV
ve formátu aplikace HARDWARIO Manager:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (desítkově) je povinný; `name`, `secret_key`, `vendor_key` (každý 32 šestnáctkových číslic; povolené jsou
  `0x`, mezery, `:` a `-`) a `tags` (oddělené `;`) jsou nepovinné. Ostatní sloupce se zachovají.
- Soubor zadejte volbou `--keys FILE` nebo proměnnou prostředí `HWIO_STICKER_KEYS`.
- Když Monitor mění klíč (`hwio sticker set-key`, `vendor-reset`), zapíše soubor **dřív**, než odešle příkaz: zálohu
  `FILE.bak`, nový klíč do `secret_key` a starý do sloupce `previous_secret_key`. Předchozí klíč se odstraní, jakmile
  STICKER odpoví s novým klíčem. Pokud soubor nelze zapsat, příkaz se neodešle.

<a id="key-file-security"></a>
**Soubor s klíči obsahuje tajné klíče jako prostý text.** Kdokoli, kdo soubor má, může vaše zařízení konfigurovat nebo
resetovat. Uchovávejte ho na šifrovaném disku, neposílejte ho e-mailem a dávejte ho jen lidem, kteří zařízení
spravují. Monitor klíče nikam jinam nezapisuje: do logů, diagnostických zpráv, výstupu `--json` ani do nástrojů MCP.

<a id="command-line"></a>
## Příkazová řádka

```sh
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info --keys ~/stickers.csv                  # status, battery, alarms
hwio sticker config get --keys ~/stickers.csv
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save --keys ~/stickers.csv
hwio sticker history --keys ~/stickers.csv
hwio sticker command sample --keys ~/stickers.csv
```

Nastavení se jmenují `<section>.<name>` jako ve firmwaru STICKER (`hwio sticker config get` je vypíše). Bez `--save`
zůstanou změny připravené do dalšího restartu; `--save` je uloží a STICKER se restartuje. Monitor čeká, až znovu
odpoví (nejvýše asi dvě minuty); nechte STICKER na čtečce, nebo ho zvedněte a položte zpět, když o to příkazová
řádka požádá ([proč](#lift-and-replace)).

Příkazy, které restartují, resetují nebo mění klíče, se před spuštěním zeptají; ve skriptech přidejte `--yes`. Všechny
příkazy popisuje [Příkazová řádka](../en/cli.md#sticker-over-nfc-hwio-sticker).

<a id="trouble"></a>
## Když něco nefunguje

| Zpráva | Co dělat |
|---|---|
| Služba čipových karet (PC/SC) není dostupná. | Linux: nainstalujte `pcscd` a `libccid`, odpojte a znovu připojte čtečku, spusťte `hwio doctor`. |
| Není připojena žádná čtečka NFC. | Připojte čtečku; v Linuxu ji po instalaci `libccid` odpojte a znovu připojte. |
| Na čtečce není žádný STICKER. | Položte STICKER naplocho na čtečku, anténou dolů; dejte mu několik sekund. |
| STICKER neodpovídá. | Zkontrolujte baterii; po jejím vložení počkejte několik sekund. |
| Tento STICKER má firmware 1.4 … | Aktualizujte firmware přes J-Link, nebo použijte aplikaci Manager v Androidu. |
| Firmware zařízení STICKER neodpovídá. | Firmware 2.0 se zasekl: vyjměte baterii, vložte ji znovu a položte STICKER zpět na čtečku. |
| STICKER nebyl zvednut a položen zpět. | Zvedněte STICKER, když o to příkazová řádka požádá, položte ho zpět a zkuste to znovu. |
| STICKER byl odsunut ze čtečky. | Nechte ho na čtečce. Pokud na ní ležel celou dobu, odpojte čtečku a znovu ji připojte. |
| STICKER příkaz odmítl. | Klíč v souboru s klíči není klíčem zařízení. Zkontrolujte, zda je soubor aktuální. |
| STICKER neodpověděl. | Zkuste to znovu; pokud se to opakuje, zkontrolujte klíč. |
