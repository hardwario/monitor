# Řešení problémů

[Dokumentace](index.md) › Řešení problémů

Tato stránka vám pomůže, když něco nefunguje. Začíná nejčastějšími problémy a potom uvádí všechny kódy chyb.

## Jak se chyby zobrazují

Každá chyba má krátkou zprávu, pravděpodobnou příčinu a doporučení.

- **Desktopová aplikace (`hwio-monitor`):** panel chyby ukazuje zprávu, **Pravděpodobně:** (příčinu) a **Co dělat:** (doporučení) a tlačítko pro další krok, například **Znovu připojit**, **Otevřít nastavení** nebo **Zkusit znovu**. **Podrobnosti** ukážou kód chyby (například `probe.not_found`) a technické podrobnosti; **Kopírovat** je zkopíruje. **Další informace ↗** otevře popis kódu chyby na této stránce.
- **Pomozte mi to vyřešit** v panelu chyby otevře průvodce pro danou chybu: průvodce připojením, průvodce nastavením,
  nahrávání s průvodcem nebo téma řešení potíží pro danou chybu. **Nápověda** › **Řešit potíže s připojením…** nabídne
  časté problémy. Průvodci se otevřou v ploše stránky karty ([Průvodci a další
  zobrazení](getting-started.md#guides-and-views)); na kartě relace podpory nejsou průvodce připojením, průvodce řešením
  potíží a nahrávání s průvodcem k dispozici.
- **CLI (`hwio`):** chyba se vypíše na stderr. CLI vypisuje vždy anglicky:

  ```text
  Error: No J-Link probe found.
  Cause: The USB cable is disconnected or the J-Link is not powered.
  What to do: Check the USB cable between the J-Link and the computer.
  Details: <technical details>
  ```

  Příkaz skončí [návratovým kódem](../en/cli.md#exit-codes) podle kategorie chyby.
- **CLI s `--json`:** výstupem je jeden řádek s `"ok":false` a objektem `error`. Jeho pole jsou `code` (kód chyby), `category`, `message`, `cause`, `suggestion` a `detail`. Viz [JSON output](../en/cli.md#json-output).

Každý kód chyby níže má kotvu shodnou s kódem, takže na něj můžete odkázat přímo, například `troubleshooting.md#probe.not_found`.

**Než požádáte o pomoc:**

- Spusťte `hwio doctor`. Zkontroluje J-Link Software, nRF Util, přístup k J-Linku přes USB (Linux), jiné programy, které J-Link používají, připojené sondy a jejich firmware, složky nastavení a logů a Bluetooth.
- Vytvořte diagnostickou zprávu: v desktopové aplikaci zvolte **Nápověda** › **Vytvořit diagnostickou zprávu…**, nebo spusťte `hwio diag report`. Zpráva je soubor zip se souhrnem, nedávnými logy a nastavením. Co obsahuje, popisuje [Diagnostická zpráva](privacy.md#diagnostická-zpráva).

## Časté problémy

<a id="no-j-link-found"></a>
### Nenalezen žádný J-Link

- Pokud desktopová aplikace nemá zobrazení J-Link, stránku **Nahrát FW** ani **Nastavení › J-Link**, je J-Link vypnutý: zapněte ho v **Nastavení › Obecné › J-Link** ([Zapnutí a vypnutí J-Linku](getting-started.md#jlink)).
- Zkontrolujte kabel USB mezi J-Linkem a počítačem. Zkuste jiný port USB nebo kabel.
- Sondy zobrazíte příkazem `hwio jlink list`. Pokud jste zadali sériové číslo (`-n <serial>`), zkontrolujte ho.
- V Linuxu zkontrolujte [oprávnění USB](#oprávnění-usb-v-linuxu).
- Pokud je J-Link připojený, ale v seznamu není, ukončete ostatní programy, které J-Link používají, odpojte ho a znovu připojte a zkontrolujte ho programem SEGGER J-Link Commander. Chybějící ovladač ve Windows popisuje část [Ovladač USB pro J-Link (Windows)](#j-link-usb-driver-windows). Pokud počítač J-Link vůbec nevidí, použijte kabel, který přenáší data, a připojte J-Link přímo k počítači (ne přes rozbočovač).

Kódy chyb: [`probe.not_found`](#probe.not_found), [`probe.open_failed`](#probe.open_failed), [`probe.io_failed`](#probe.io_failed).

<a id="j-link-usb-driver-windows"></a>
### Ovladač USB pro J-Link (Windows)

Windows J-Link vidí, ale ovladač USB od firmy SEGGER chybí nebo nefunguje. `hwio doctor` zobrazí kontrolu **J-Link USB driver** jako **Driver missing**.

- Spusťte znovu instalátor J-Link Software se zaškrtnutou volbou **Install USB Driver for J-Link**, pak J-Link odpojte a znovu připojte.
- Ve Správci zařízení se takový J-Link zobrazí v části **Zařízení USB (Universal Serial Bus)** nebo **Jiná zařízení** s výstražným symbolem.

Kódy chyb: [`probe.driver_missing`](#probe.driver_missing).

### J-Link Software nenalezen nebo je příliš starý

HARDWARIO Monitor neobsahuje SEGGER J-Link Software. Nainstalujte verzi 8.00 nebo novější; viz [SEGGER J-Link Software](install.md#segger-j-link-software). Pokud je nainstalovaný na neobvyklém místě, nastavte knihovnu v **Nastavení** › **J-Link** › **Knihovna**, nebo v CLI použijte `--jlink-library PATH` (či `$HWIO_JLINK_LIBRARY`). Zkontrolujete to příkazem `hwio doctor`.

Kódy chyb: [`dependency.jlink_not_found`](#dependency.jlink_not_found), [`dependency.jlink_load_failed`](#dependency.jlink_load_failed), [`dependency.jlink_too_old`](#dependency.jlink_too_old), [`dependency.jlink_function_missing`](#dependency.jlink_function_missing).

### Oprávnění USB v Linuxu

V Linuxu potřebuje váš uživatelský účet přístup k J-Linku přes USB. Balíček `.deb` k tomu instaluje pravidlo udev; u jiných instalací ho nainstalujte sami podle [Přístup k J-Linku přes USB](install.md#přístup-k-j-linku-přes-usb). Potom J-Link odpojte a znovu připojte a spusťte `hwio doctor`. V desktopové aplikaci použijte **Nápověda** › **Průvodce nastavením…**: zkontroluje přístup přes USB a ukáže příkazy pro pravidlo.

Kódy chyb: [`usb.access_denied`](#usb.access_denied), [`usb.world_accessible`](#usb.world_accessible).

<a id="the-j-link-is-used-by-another-program"></a>
### J-Link používá jiný program

J-Link může současně používat jen jeden program. Zavřete druhé okno HARDWARIO Monitor, druhý příkaz `hwio` nebo jiné ladicí nástroje (například nástroje SEGGER). V desktopové aplikaci je sonda, kterou používá jiný program, v seznamu zařízení označená **Používá jiný program**. `hwio doctor` vypíše programy, které mohou sondu držet.

Kódy chyb: [`probe.in_use_by_other_process`](#probe.in_use_by_other_process), [`probe.held_by_program`](#probe.held_by_program), [`probe.open_failed`](#probe.open_failed).

<a id="the-device-has-no-power-or-does-not-respond"></a>
### Zařízení nemá napájení nebo neodpovídá

- CHESTER musí mít vlastní napájení: baterie nebo napájecí vstup USB-C.
- Zkontrolujte plochý kabel mezi J-Linkem a zařízením CHESTER a to, zda je v konektoru požadovaného MCU (app nebo LTE).
- Pokud je MCU chráněný proti čtení, viz [Flashování selhává](#flashování-selhává-nebo-je-mcu-chráněný).

Kódy chyb: [`target.no_power`](#target.no_power), [`target.connect_failed`](#target.connect_failed), [`target.wrong_family`](#target.wrong_family).

<a id="no-console-rtt-found"></a>
### Konzole (RTT) nebyla nalezena

Konzole potřebuje firmware s konzolí RTT. Resetujte zařízení, nebo takový firmware nahrajte. Příčinou může být také velmi nízká rychlost J-Linku: použijte **Automatická rychlost**. LTE MCU zařízení CHESTER nemá konzoli; použijte aplikační MCU. Viz [Konzole](console.md).

Kódy chyb: [`target.rtt_not_found`](#target.rtt_not_found), [`target.rtt_buffer_not_found`](#target.rtt_buffer_not_found), [`target.rtt_write_timeout`](#target.rtt_write_timeout), [`target.not_connected`](#target.not_connected).

<a id="flashing-fails-or-the-mcu-is-protected"></a>
### Flashování selhává nebo je MCU chráněný

- Zkontrolujte kabely a napájení a potom flashujte znovu.
- Pokud ověření selhává opakovaně, nastavte nižší rychlost J-Linku.
- Pokud je MCU chráněný proti čtení, obnovte ho (recover). Obnovení smaže celý MCU, včetně UICR a bloku informací o produktu. Viz [Obnovení (recover)](flashing.md#obnovení-recover).
- U čipu STM32: pokud je čip chráněný proti čtení (RDP úroveň 1), odemkněte ho; odemčení smaže celý čip, včetně datové EEPROM. Zkontrolujte, že jste zvolili správný čip. Viz [Flashování čipů STM32](flashing.md#stm32-chips).
- U zařízení STICKER: STICKER s produkčním firmwarem spí a J-Linku neodpovídá; vyjměte jeho baterii a vložte ji znovu, zatímco to HARDWARIO Monitor dál zkouší. Viz [Aktualizace firmwaru STICKER](sticker-firmware.md#sleeping-sticker).
- Pokud firmware zapisuje také do UICR, povolte to záměrně: **Povolit zápis UICR** na stránce **Nahrát FW**, nebo `--allow-uicr` v CLI. Viz [UICR a blok informací o produktu](flashing.md#uicr-a-blok-informací-o-produktu).

Kódy chyb: [`target.protected`](#target.protected), [`target.program_failed`](#target.program_failed), [`firmware.verify_failed`](#firmware.verify_failed), [`firmware.uicr_in_image`](#firmware.uicr_in_image), [`firmware.out_of_range`](#firmware.out_of_range), [`target.recover_failed`](#target.recover_failed), [`target.wrong_chip`](#target.wrong_chip), [`target.permanently_protected`](#target.permanently_protected), [`target.unlock_failed`](#target.unlock_failed), [`target.unlock_not_available`](#target.unlock_not_available), [`firmware.bin_address_required`](#firmware.bin_address_required), [`target.unknown_part`](#target.unknown_part), [`target.family_not_supported`](#target.family_not_supported).

<a id="the-j-link-is-on-the-lte-connector"></a>
### J-Link je na konektoru LTE

Karta pracuje s aplikačním MCU. Když J-Link odpovídá z LTE MCU, karta místo konzole ukáže **J-Link je připojen k MCU LTE.** a sama se znovu nepřipojí. Přepojte kabel ke konektoru APP a stiskněte **Zkusit znovu**, nebo stiskněte **Aktualizovat firmware LTE…** a spusťte [aktualizaci firmwaru LTE](flashing.md#aktualizace-firmwaru-lte).

Kód chyby: [`target.other_connector`](#target.other_connector).

<a id="the-lte-update-fails-the-lte-mcu-was-reset"></a>
### Aktualizace LTE selže: MCU LTE byl resetován

Obyčejná aktualizace LTE (`hwio chester lte flash`, nebo balíček, firmware modemu či aplikace pro MCU LTE) nechá aplikaci na aplikačním MCU běžet. Když MCU LTE chvíli neodpovídá, aplikační firmware CHESTER ho resetuje přes jeho resetovací pin a aktualizace se přeruší. Aplikace pak přečte důvod resetu MCU LTE a nahlásí **MCU LTE byl během aktualizace resetován.** Použijte místo toho průvodce: **Aktualizovat firmware LTE…** na stránce **Nahrát FW**, nebo `hwio chester lte flash --guided`. Průvodce uloží kopii aplikace, smaže ji, aktualizuje MCU LTE a aplikaci zapíše zpět. Viz [aktualizace firmwaru LTE](flashing.md#aktualizace-firmwaru-lte).

V průvodci aktualizací se aplikace nejdřív smaže, takže MCU LTE resetovat nemůže: neúspěšný krok tam ponechá svou
vlastní chybu (důvod resetu se jen zapíše do logu). Když nRF Util ohlásí **LOW_VOLTAGE** (například „Failed to
configure Coresight: LOW_VOLTAGE“), chyba je [`target.low_voltage`](#target.low_voltage): zkontrolujte napájení nebo
baterie zařízení CHESTER a kabel J-Linku na konektoru LTE a potom klikněte na **Zkusit znovu**.

Kódy chyb: [`target.reset_during_update`](#target.reset_during_update), [`target.low_voltage`](#target.low_voltage).

<a id="remote-support-session-problems"></a>
### Problémy s relací vzdálené podpory

HARDWARIO Monitor se k serveru podpory `terminal.hardwario.com` připojuje přes `wss` (HTTPS, port 443). Firewall nebo proxy, které blokují WebSockety, znemožní sdílení i připojení k relaci. Pokud stejný kód relace používá někdo jiný (velmi vzácné), sdílení se z bezpečnostních důvodů ukončí: zahajte ho znovu a dostanete nový kód. Kdo se připojí a do 2 minut nedostane povolení (nebo je odmítnut), musí zákazníka požádat, aby sdílení zahájil znovu. Viz [Vzdálená podpora](remote-support.md).

Kódy chyb: [`remote.relay_unreachable`](#remote.relay_unreachable), [`remote.code_invalid`](#remote.code_invalid), [`remote.code_collision`](#remote.code_collision), [`remote.join_not_allowed`](#remote.join_not_allowed), [`remote.host_ended`](#remote.host_ended), [`remote.operation_denied`](#remote.operation_denied), [`remote.operation_unsupported_peer`](#remote.operation_unsupported_peer), [`remote.firmware_not_in_catalog`](#remote.firmware_not_in_catalog), [`remote.protocol_error`](#remote.protocol_error), [`remote.application_not_restored`](#remote.application_not_restored), [`remote.target_unsupported`](#remote.target_unsupported), [`remote.command_refused`](#remote.command_refused), [`remote.command_not_delivered`](#remote.command_not_delivered), [`remote.waiting_for_customer`](#remote.waiting_for_customer).

<a id="lte-modem-firmware-needs-nrf-util"></a>
### Firmware modemu LTE potřebuje nRF Util

Aktualizace firmwaru modemu LTE používá Nordic nRF Util s příkazem `device`. Nic jiného ho nepotřebuje. Nainstalujte ho podle [Nordic nRF Util](install.md#nordic-nrf-util-jen-firmware-modemu-lte), nebo nastavte jeho cestu v **Nastavení** › **nRF Util**, případně v CLI volbou `--nrfutil PATH`.

Kódy chyb: [`dependency.nrfutil_not_found`](#dependency.nrfutil_not_found), [`dependency.nrfutil_device_missing`](#dependency.nrfutil_device_missing), [`dependency.nrfutil_too_old`](#dependency.nrfutil_too_old), [`firmware.modem_update_failed`](#firmware.modem_update_failed).

<a id="bluetooth-device-not-found-or-pairing-fails"></a>
### Zařízení Bluetooth nenalezeno nebo párování selhává

- Zapněte Bluetooth a otevřete zobrazení Bluetooth v aplikaci, nebo spusťte `hwio ble scan`. Zobrazí se jen zařízení, jejichž název obsahuje `CHESTER`; **Zobrazit všechna zařízení** v aplikaci a `--all` ukážou všechna zařízení.
- Přibližte zařízení a odpojte ho od jiných telefonů nebo počítačů.
- Pokud párování selže, zkontrolujte přístupový klíč a spárujte zařízení znovu; pokud bylo zařízení dříve spárované s jiným počítačem, odeberte ho tam nebo resetujte jeho spárování. V Linuxu se HARDWARIO Monitor ptá na přístupový klíč sám (okno v aplikaci, dotaz v terminálu nebo `--passkey N`). Viz [Párování](bluetooth.md#párování).

Kódy chyb: [`ble.adapter_off`](#ble.adapter_off), [`ble.device_not_found`](#ble.device_not_found), [`ble.connect_failed`](#ble.connect_failed), [`ble.not_paired`](#ble.not_paired), [`ble.pairing_failed`](#ble.pairing_failed), [`ble.no_pairing_agent`](#ble.no_pairing_agent).

### STICKER přes NFC

Většinu problémů způsobuje čtečka, baterie nebo uložené klíče; viz [STICKER přes NFC](sticker-nfc.md#trouble).
Kódy chyb: [`dependency.pcsc_not_found`](#dependency.pcsc_not_found), [`nfc.no_reader`](#nfc.no_reader),
[`nfc.no_tag`](#nfc.no_tag), [`sticker.no_power`](#sticker.no_power), [`sticker.rejected`](#sticker.rejected),
[`sticker.legacy_firmware`](#sticker.legacy_firmware),
[`sticker.firmware_not_answering`](#sticker.firmware_not_answering).

### Nastavení je jen pro čtení

Pokud jste použili novější verzi HARDWARIO Monitor a potom spustíte starší, otevře starší verze nastavení jen pro čtení a ukáže banner „Nastavení vytvořila novější verze a jsou jen pro čtení.“ Změny se neukládají. Aktualizujte HARDWARIO Monitor na novější verzi.

Kód chyby: [`settings.newer_schema`](#settings.newer_schema).

## Kódy chyb

Kódy chyb jsou seskupené podle kategorií. Kategorie určuje [návratový kód](../en/cli.md#exit-codes) příkazu `hwio`:

| Kategorie | Význam | Návratový kód |
|---|---|---|
| [`dependency`](#category-dependency) | Chybí potřebný program nebo systémová služba: J-Link Software, nRF Util, Bluetooth | 4 |
| [`probe`](#category-probe) | Sonda J-Link nebo její připojení přes USB | 5 |
| [`target`](#category-target) | Zařízení: napájení, kabel, MCU, konzole, spojení Bluetooth | 6 |
| [`firmware`](#category-firmware) | Soubor s firmwarem nebo jeho stažení | 7 |
| [`network`](#category-network) | Připojení k internetu: katalog firmwaru, kontrola aktualizací | 8 |
| [`io`](#category-io) | Soubory, složky a nastavení | 3 |
| [`usage`](#category-usage) | Chybný argument, volba nebo vstup | 2 |
| [`timeout`](#category-timeout) | Něco neodpovědělo včas | 9 |
| [`cancelled`](#category-cancelled) | Operace byla zastavena | 130 |
| [`internal`](#category-internal) | Vnitřní problém aplikace HARDWARIO Monitor | 1 |

Úspěšný příkaz skončí návratovým kódem 0. Texty níže jsou výchozí texty, které aplikace zobrazuje v češtině (CLI je vypisuje anglicky). Na mnoha místech se zobrazí přesnější zpráva, například taková, která uvádí MCU nebo soubor; tyto varianty jsou popsané u jednotlivých kódů. Hodnoty ve špičatých závorkách, například `<serial>`, se nahrazují skutečnými hodnotami.

<a id="category-dependency"></a>
### Závislosti (návratový kód 4)

<a id="dependency.jlink_not_found"></a>
#### `dependency.jlink_not_found`

**Software SEGGER J-Link nebyl nalezen.**

- **Pravděpodobně:** Není nainstalován, nebo je nainstalován v nestandardním umístění.
- **Co dělat:** Nainstalujte J-Link Software 8.00 nebo novější, nebo zadejte jeho cestu volbou --jlink-library.

Zobrazí se, když HARDWARIO Monitor nemůže najít knihovnu J-Link, například hned po instalaci. V desktopové aplikaci nastavte cestu v **Nastavení** › **J-Link** › **Knihovna** (**Vlastní cesta**); v CLI použijte `--jlink-library PATH` nebo `$HWIO_JLINK_LIBRARY`. Viz [SEGGER J-Link Software](install.md#segger-j-link-software).

<a id="dependency.jlink_load_failed"></a>
#### `dependency.jlink_load_failed`

**Knihovnu J-Link se nepodařilo načíst.**

- **Pravděpodobně:** Instalace je poškozená, je určena pro jinou architekturu procesoru, nebo v ní chybí potřebná funkce.
- **Co dělat:** Přeinstalujte J-Link Software.

Soubor knihovny byl nalezen, ale nelze ho použít, například 32bitová knihovna nebo knihovna pro x86 na počítači ARM. Zkontrolujte cestu v **Nastavení** › **J-Link** › **Knihovna**, nebo `--jlink-library`.

<a id="dependency.jlink_too_old"></a>
#### `dependency.jlink_too_old`

**J-Link Software je příliš starý.**

- **Pravděpodobně:** HARDWARIO Monitor potřebuje J-Link Software 8.00 nebo novější.
- **Co dělat:** Nainstalujte aktuální J-Link Software.

Zpráva může uvádět verzi, například „J-Link Software `<version>` je příliš starý.“ Viz [SEGGER J-Link Software](install.md#segger-j-link-software).

<a id="dependency.nrfutil_not_found"></a>
#### `dependency.nrfutil_not_found`

**nRF Util nebyl nalezen.**

- **Pravděpodobně:** Není nainstalován; je potřeba jen pro firmware modemu.
- **Co dělat:** Nainstalujte nRF Util a jeho příkaz device, nebo zadejte jeho cestu volbou --nrfutil.

nRF Util je potřeba jen pro aktualizaci firmwaru modemu LTE. V desktopové aplikaci nastavte cestu v **Nastavení** › **nRF Util** › **Cesta** (**Vlastní cesta**); v CLI použijte `--nrfutil PATH`. Viz [Nordic nRF Util](install.md#nordic-nrf-util-jen-firmware-modemu-lte).

<a id="dependency.nrfutil_device_missing"></a>
#### `dependency.nrfutil_device_missing`

**Příkaz device programu nRF Util není nainstalován.**

- **Pravděpodobně:** nRF Util je nainstalován bez příkazu device.
- **Co dělat:** Spusťte `nrfutil install device`.

Viz [Nordic nRF Util](install.md#nordic-nrf-util-jen-firmware-modemu-lte).

<a id="dependency.nrfutil_too_old"></a>
#### `dependency.nrfutil_too_old`

**nRF Util je příliš starý.**

- **Pravděpodobně:** HARDWARIO Monitor potřebuje novější nRF Util nebo příkaz device.
- **Co dělat:** Spusťte `nrfutil self-upgrade` a `nrfutil upgrade device`.

Zpráva může uvádět verzi, například „nRF Util `<version>` je příliš starý.“

<a id="ble.adapter_not_found"></a>
#### `ble.adapter_not_found`

**Nebyl nalezen žádný adaptér Bluetooth.**

- **Pravděpodobně:** Počítač nemá Bluetooth nebo je v systému zakázané.
- **Co dělat:** Povolte Bluetooth nebo připojte USB adaptér Bluetooth.

V aplikaci chyba nahradí seznam zařízení Bluetooth, dokud není adaptér připravený. `hwio doctor` to hlásí také jako varování. Viz [Bluetooth](bluetooth.md).

<a id="ble.adapter_off"></a>
#### `ble.adapter_off`

**Bluetooth je vypnuté.**

- **Pravděpodobně:** Bluetooth je vypnuté v nastavení systému nebo hardwarovým vypínačem.
- **Co dělat:** Zapněte Bluetooth v nastavení systému.

V aplikaci chyba nahradí seznam zařízení Bluetooth, dokud není Bluetooth zapnuté.

<a id="ble.permission_denied"></a>
#### `ble.permission_denied`

**HARDWARIO Monitor nemá povoleno používat Bluetooth.**

- **Pravděpodobně:** Přístup k Bluetooth byl zamítnut v nastavení soukromí.
- **Co dělat:** Povolte Bluetooth pro HARDWARIO Monitor (nebo pro svůj terminál) v Nastavení systému → Soukromí a zabezpečení → Bluetooth.

Nastává v macOS, když byla žádost o oprávnění k Bluetooth odmítnuta. Když `hwio` spouštíte z terminálu, povolte Bluetooth pro aplikaci terminálu.

<a id="ble.stack_unavailable"></a>
#### `ble.stack_unavailable`

**Systémová služba Bluetooth není dostupná.**

- **Pravděpodobně:** Systémová služba Bluetooth (v Linuxu BlueZ) neběží.
- **Co dělat:** Spusťte službu Bluetooth: `sudo systemctl start bluetooth`.

V Linuxu musí běžet služba BlueZ. Chyba se zobrazí také při neznámé chybě systémového zásobníku Bluetooth během vyhledávání.

<a id="ble.no_pairing_agent"></a>
#### `ble.no_pairing_agent`

**Žádný program není připraven vyžádat si přístupový klíč Bluetooth.**

- **Pravděpodobně:** Neběží žádný párovací agent (v prostředí GNOME může být agent aktivní jen v Nastavení → Bluetooth).
- **Co dělat:** Spárujte zařízení v systémovém nastavení Bluetooth, nebo pomocí bluetoothctl: `agent KeyboardOnly`, `default-agent`, `pair <id>`.

Jen Linux: párování bylo okamžitě zrušeno, protože žádný program nemohl zobrazit dialog pro přístupový klíč. HARDWARIO Monitor se na přístupový klíč běžně ptá sám; k tomu dojde, jen když se jeho vlastního párovacího agenta nepodařilo zaregistrovat v BlueZ (chybí systémová D-Bus, například v sandboxu). Viz [Párování](bluetooth.md#párování).

<a id="dependency.jlink_function_missing"></a>
#### `dependency.jlink_function_missing`

**Nainstalovaný software J-Link neposkytuje funkci, kterou tato operace potřebuje.**

- **Pravděpodobně:** Knihovna J-Link je starší než verze, se kterými byl HARDWARIO Monitor testován, nebo se od nich liší.
- **Co dělat:** Nainstalujte nejnovější J-Link Software and Documentation Pack.

Některé příkazy pro cílové zařízení (například registry nebo 16bitový přístup do paměti) potřebují funkce, které poskytují jen novější knihovny J-Link. Viz [SEGGER J-Link Software](install.md#segger-j-link-software).

<a id="category-probe"></a>
<a id="dependency.pcsc_not_found"></a>
#### `dependency.pcsc_not_found`

**Služba čipových karet (PC/SC) není dostupná.**

- **Pravděpodobně:** V Linuxu není nainstalovaná nebo nespuštěná služba pcscd nebo knihovna libpcsclite.
- **Co dělat:** Nainstalujte pcscd a libccid a potom čtečku znovu připojte. Spusťte `hwio doctor`.

Viz [Čtečka NFC](sticker-nfc.md#nfc-reader).

<a id="dependency.crypto_not_found"></a>
#### `dependency.crypto_not_found`

**Chybí šifrovací knihovna.**

- **Pravděpodobně:** Knihovnu libcrypto z OpenSSL 3 se nepodařilo načíst.
- **Co dělat:** Přeinstalujte HARDWARIO Monitor (Windows, macOS) nebo nainstalujte OpenSSL 3 (Linux).

STICKER přes NFC ji potřebuje pro šifrované příkazy; `hwio sticker basic-info` funguje i bez ní.

<a id="stickerdb.key_unavailable"></a>
#### `stickerdb.key_unavailable`

**Uložené klíče zařízení STICKER nelze odemknout.**

- **Pravděpodobně:** Databáze byla chráněna systémovou klíčenkou, která zde není dostupná (nebo její položka chybí).
- **Co dělat:** Spusťte Monitor ve svém přihlášení k ploše; nebo znovu importujte exportované klíče.

Klíče uložených zařízení STICKER jsou zašifrované hlavním klíčem uloženým v systémové klíčence. V relaci SSH, pod jiným
uživatelským účtem nebo po smazání položky v klíčence ho nelze přečíst. Funkce, které klíč nepotřebují (základní
informace, výpis uložených zařízení STICKER), fungují dál. `hwio doctor` ukazuje stav u kontroly **STICKER key protection** (v aplikaci **Ochrana klíčů STICKER**).
Viz [Jak jsou klíče chráněné](sticker-nfc.md#key-protection).

### Sonda (návratový kód 5)

<a id="probe.not_found"></a>
#### `probe.not_found`

**Nebyla nalezena žádná sonda J-Link.**

- **Pravděpodobně:** Kabel USB je odpojený nebo J-Link není napájený.
- **Co dělat:** Zkontrolujte kabel USB mezi J-Linkem a počítačem.

Zobrazí se, když není připojený žádný J-Link nebo když zvolené sériové číslo (`-n <serial>`) v seznamu není. Varianty: „Sonda J-Link se sériovým číslem `<serial>` nebyla nalezena.“ a pro J-Link připojený přes síť „J-Link `<serial>` je síťový J-Link; síťové J-Linky zatím nejsou pro relace podporované.“ Použijte J-Link připojený přes USB. Když jsou připojené jiné J-Linky, zpráva je „Programátor J-Link se sériovým číslem `<serial>` není připojený.“, příčina vypíše jejich sériová čísla („Připojené J-Linky: …“, nejvýše osm) a doporučení je „Použijte jedno z těchto sériových čísel, nebo připojte J-Link `<serial>`.“ Když není vidět vůbec žádné zařízení USB od firmy SEGGER, přidá se rada „Použijte kabel, který přenáší data, a připojte J-Link přímo k počítači.“ Když je J-Link připojený, ale J-Link Software ho nevypisuje, příčina je „J-Link je připojený, ale J-Link Software ho nevypisuje.“ a doporučení „Ukončete ostatní programy, které J-Link používají, odpojte ho a znovu připojte. Pokud problém trvá, zkontrolujte ho programem SEGGER J-Link Commander.“

<a id="probe.driver_missing"></a>
#### `probe.driver_missing`

**Windows vidí J-Link, ale ovladač USB od firmy SEGGER nefunguje.**

- **Pravděpodobně:** Ovladač USB pro J-Link nebyl nainstalován s J-Link Software, nebo Windows hlásí problém s ním (%1).
- **Co dělat:** Spusťte znovu instalátor J-Link Software se zaškrtnutou volbou „Install USB Driver for J-Link“, pak J-Link odpojte a znovu připojte.

Zobrazí se ve Windows, když je J-Link vidět na USB, ale jeho ovladač od firmy SEGGER chybí nebo hlásí problém. `%1` je krátký důvod, například „žádný ovladač“, „ovladač je zakázaný“ nebo „kód problému Windows 28“. Viz [Ovladač USB pro J-Link (Windows)](#j-link-usb-driver-windows).

<a id="probe.in_use_by_other_process"></a>
#### `probe.in_use_by_other_process`

**J-Link používá jiný program.**

- **Pravděpodobně:** Používá ho jiné okno aplikace HARDWARIO Monitor nebo příkaz hwio.
- **Co dělat:** Ukončete druhý program, nebo zvolte jiný J-Link.

HARDWARIO Monitor a `hwio` J-Link během používání zamykají. Zpráva může uvádět druhý program, například „J-Link `<serial>` používá jiný program (`<app>`, PID `<pid>`).“ Pokud program není známý, doporučení radí smazat soubor zámku `<lockfile>`, když neběží žádný jiný program HARDWARIO. Poté, co desktopová aplikace J-Link uvolnila, může být příčinou také „Po uvolnění J-Linku jej otevřel jiný program.“

<a id="probe.open_failed"></a>
#### `probe.open_failed`

**Sondu J-Link se nepodařilo otevřít.**

- **Pravděpodobně:** Používá ji jiný program nebo relace, nebo chybí oprávnění k USB (pravidla udev v Linuxu).
- **Co dělat:** Ukončete ostatní programy, které J-Link používají, a zkuste to znovu.

V Linuxu jsou častou příčinou chybějící oprávnění k USB; viz [Přístup k J-Linku přes USB](install.md#přístup-k-j-linku-přes-usb). Varianta „J-Link `<serial>` už tato aplikace používá.“ znamená, že ho má otevřený jiná karta nebo relace téhož programu.

<a id="probe.firmware_outdated"></a>
#### `probe.firmware_outdated`

**Firmware J-Linku je zastaralý.**

- **Pravděpodobně:** Firmware J-Linku se liší od firmwaru dodávaného s J-Link Software.
- **Co dělat:** Spusťte `hwio jlink update-firmware`.

Jde o varování; J-Link dál funguje. Hlásí to také `hwio doctor`. V HARDWARIO Monitoru nabízí pruh nad konzolí **Odpojit a aktualizovat…**: karta se odpojí, stránka ukáže současný a nový firmware a po **Aktualizovat** se J-Link aktualizuje (asi 10–30 s; neodpojujte ho) a karta se znovu připojí. **Teď ne** skryje pruh pro tento J-Link do zavření aplikace. Když je firmware sondy novější než knihovna, zpráva zní „Firmware J-Linku je novější než knihovna J-Link.“ V takovém případě místo toho aktualizujte J-Link Software.

Když firmware J-Linku nejde porovnat s firmwarem knihovny, `hwio doctor` ukáže „J-Link firmware: Could not be verified“ a diagnostika v HARDWARIO Monitoru **Nelze ověřit**: přeskočená kontrola, ne varování; J-Link dál funguje. `hwio jlink update-firmware` pak nechá rozhodnout knihovnu J-Link; když nemá co zapsat, příkaz napíše, že verzi nešlo porovnat. Když J-Link používá karta HARDWARIO Monitoru, diagnostika ukáže stav, který karta zjistila při připojení, místo „Nezkontrolováno: J-Link se používá“.

<a id="probe.firmware_update_failed"></a>
#### `probe.firmware_update_failed`

**Firmware J-Linku se nepodařilo aktualizovat.**

- **Pravděpodobně:** Aktualizace selhala, nebo sonda stále hlásí jiný firmware, než obsahuje knihovna.
- **Co dělat:** Odpojte a znovu připojte J-Link a pak znovu spusťte `hwio jlink update-firmware`.

Pochází z `hwio jlink update-firmware` a z **Odpojit a aktualizovat…** v HARDWARIO Monitoru; karta pak zůstane odpojená. Pokud se J-Link po přerušené aktualizaci už neobjeví, spusťte J-Link Commander, který umí firmware opravit.

<a id="probe.io_failed"></a>
#### `probe.io_failed`

**Komunikace s J-Linkem selhala.**

- **Pravděpodobně:** J-Link neodpověděl: krátký výpadek USB, nebo byl odpojen kabel USB.
- **Co dělat:** Zkontrolujte kabel USB mezi J-Linkem a počítačem; je-li to zapnuté, konzole se znovu připojí automaticky.

Nastává, když se během běhu konzole ztratí spojení USB s J-Linkem. Automatické opětovné připojení je v desktopové aplikaci ve výchozím stavu zapnuté (**Nastavení** › **J-Link**, nebo **Pokročilé** (⋯) v liště zařízení); v CLI použijte `--auto-reconnect`.

<a id="usb.access_denied"></a>
#### `usb.access_denied`

**Tento počítač nepovoluje přístup k J-Linku (oprávnění USB).**

- **Pravděpodobně:** Chybí pravidlo udev pro zařízení SEGGER.
- **Co dělat:** Nainstalujte pravidlo udev zobrazené v průvodci nastavením a potom J-Link znovu připojte. Pravidlo dává přístup jen uživateli přihlášenému přímo u tohoto počítače; uživatelé připojení jen přes SSH potřebují vlastní pravidlo udev.

Jen Linux. V desktopové aplikaci otevře **Pomozte mi to vyřešit** nebo **Nápověda** › **Průvodce nastavením…** průvodce nastavením v kroku Přístup přes USB s příkazy; bez aplikace nainstalujte pravidlo udev podle [Přístup k J-Linku přes USB](install.md#přístup-k-j-linku-přes-usb) a potom to zkontrolujte příkazem `hwio doctor`.

<a id="probe.held_by_program"></a>
#### `probe.held_by_program`

**Běží jiný program, který může J-Link používat.**

- **Pravděpodobně:** Jiný ladicí nebo programovací nástroj drží J-Link otevřený.
- **Co dělat:** Zavřete druhý program a zkuste to znovu.

Varování z `hwio doctor` a z diagnostické zprávy. Může uvádět program, například „`<program>` (PID `<pid>`) je spuštěn a může používat J-Link.“

<a id="ble.in_use_by_other_process"></a>
#### `ble.in_use_by_other_process`

**Zařízení používá jiný program.**

- **Pravděpodobně:** Je k němu připojené jiné okno HARDWARIO Monitor nebo příkaz `hwio`.
- **Co dělat:** Zavřete druhý program.

Zařízení Bluetooth se zamykají stejně jako J-Linky. Zpráva může uvádět druhý program („Zařízení `<id>` používá jiný program (`<app>`, PID `<pid>`).“) nebo znít „Zařízení `<id>` už tato aplikace používá.“ Pokud program není známý, doporučení radí smazat soubor zámku `<lockfile>`, když neběží žádný jiný program HARDWARIO.

<a id="usb.world_accessible"></a>
#### `usb.world_accessible`

**J-Link může používat každý uživatelský účet na tomto počítači (oprávnění USB).**

- **Pravděpodobně:** Pravidlo udev, obvykle /etc/udev/rules.d/99-jlink.rules ze SEGGER J-Link Software, zpřístupňuje programátor všem účtům.
- **Co dělat:** Odstraňte toto pravidlo (nebo jeho MODE="0666"), nainstalujte pravidlo zobrazené v průvodci nastavením a potom J-Link znovu připojte. Aktualizace J-Link Software může pravidlo nainstalovat znovu.

Varování z `hwio doctor` v Linuxu. V desktopové aplikaci ukáže **Nápověda** › **Průvodce nastavením…** příkazy v kroku Přístup přes USB; bez aplikace nainstalujte pravidlo podle [Přístup k J-Linku přes USB](install.md#přístup-k-j-linku-přes-usb).

<a id="category-target"></a>
<a id="nfc.no_reader"></a>
#### `nfc.no_reader`

**Není připojena žádná čtečka NFC.**

- **Pravděpodobně:** Nebyla nalezena žádná čtečka PC/SC, nebo čtečka nemá přístupová práva.
- **Co dělat:** Připojte čtečku. V Linuxu ji po instalaci libccid odpojte a znovu připojte.

<a id="nfc.reader_unsupported"></a>
#### `nfc.reader_unsupported`

**Tato čtečka NFC neumí komunikovat se STICKER.**

- **Pravděpodobně:** Čtečka nepodporuje přímé příkazy ISO 15693.
- **Co dělat:** Použijte ACS ACR1552 nebo jinou čtečku s podporou transparentního ISO 15693 přes PC/SC.

<a id="nfc.reader_in_use"></a>
#### `nfc.reader_in_use`

**Čtečku NFC používá jiný program.**

- **Pravděpodobně:** Jiná aplikace nebo jiná relace má čtečku výhradně pro sebe.
- **Co dělat:** Zavřete druhý program nebo relaci a zkuste to znovu.

<a id="nfc.reader_failed"></a>
#### `nfc.reader_failed`

**Čtečka NFC ohlásila chybu.**

- **Pravděpodobně:** Služba čipových karet vrátila neočekávanou chybu.
- **Co dělat:** Znovu připojte čtečku a zkuste to znovu. Pokud se to opakuje, spusťte `hwio doctor`.

Podrobnosti uvádějí volání PC/SC a jeho kód chyby.

### Cílové zařízení (návratový kód 6)

<a id="target.no_power"></a>
#### `target.no_power`

**Zařízení nemá napájení.**

- **Pravděpodobně:** Zařízení není napájené nebo je odpojený plochý kabel.
- **Co dělat:** Zapněte napájení zařízení a zkontrolujte plochý kabel.

Zpráva může obsahovat naměřené napětí, například „Zařízení nemá napájení (`<mV>` mV).“ CHESTER potřebuje baterie nebo napájecí vstup USB-C.

<a id="target.connect_failed"></a>
#### `target.connect_failed`

**K zařízení se nepodařilo připojit.**

- **Pravděpodobně:** Plochý kabel je odpojený nebo zapojený do nesprávného konektoru, nebo je MCU v úsporném či chráněném režimu.
- **Co dělat:** Zkontrolujte plochý kabel mezi J-Linkem a zařízením.

J-Link funguje, ale nedosáhne na MCU. Varianty uvádějí MCU, například „K MCU `<device>` zařízení se nepodařilo připojit.“ nebo „Typ MCU `<target>` nelze přečíst.“ Chráněný MCU může potřebovat [obnovení (recover)](flashing.md#obnovení-recover).

U zařízení STICKER přichází chyba po uplynutí 60sekundového okna pro probuzení: STICKER neodpověděl, zatímco to HARDWARIO Monitor dál zkoušel. Během okna baterii vyjměte a znovu vložte a zkontrolujte kabel a baterii. Viz [Spící STICKER](sticker-firmware.md#sleeping-sticker).

<a id="target.rtt_not_found"></a>
#### `target.rtt_not_found`

**Konzole zařízení (RTT) nebyla nalezena.**

- **Pravděpodobně:** Firmware nemá konzoli RTT, ještě startuje, nebo je procesor zastavený.
- **Co dělat:** Resetujte zařízení, nebo nahrajte firmware s podporou konzole RTT.

Konzole nenašla řídicí blok RTT včas. Příčinou může být také velmi nízká rychlost J-Linku: použijte **Automatická rychlost** (**Pokročilé** (⋯) v liště zařízení, nebo **Nastavení** › **J-Link**). LTE MCU zařízení CHESTER nemá konzoli. Viz [Konzole](console.md).

<a id="target.rtt_buffer_not_found"></a>
#### `target.rtt_buffer_not_found`

**Vyrovnávací paměť RTT nebyla nalezena.**

- **Pravděpodobně:** Firmware je starší nebo jiný.
- **Co dělat:** Použijte firmware s shellem CHESTER.

Zpráva uvádí vyrovnávací paměť, například „Vyrovnávací paměť RTT "`<name>`" nebyla nalezena.“ Když chybí jen vyrovnávací paměť logu, jde o varování („…; log zařízení se nezobrazí.“) a konzole dál funguje.

<a id="target.rtt_write_timeout"></a>
#### `target.rtt_write_timeout`

**Zařízení nečte příkazy.**

- **Pravděpodobně:** Firmware se zasekl nebo má vypnutý shell.
- **Co dělat:** Resetujte zařízení.

Zařízení nepřevzalo odeslaný příkaz včas.

<a id="target.rtt_read_failed"></a>
#### `target.rtt_read_failed`

**Čtení ze zařízení selhalo.**

- **Pravděpodobně:** Byl odpojen kabel nebo bylo zařízení resetováno.
- **Co dělat:** Zkontrolujte kabely; je-li to zapnuté, konzole se znovu připojí automaticky.

Automatické opětovné připojení je v desktopové aplikaci ve výchozím stavu zapnuté (**Nastavení** › **J-Link**, nebo **Pokročilé** (⋯) v liště zařízení).

<a id="target.rtt_write_failed"></a>
#### `target.rtt_write_failed`

**Zápis do zařízení selhal.**

- **Pravděpodobně:** Byl odpojen kabel nebo bylo zařízení resetováno.
- **Co dělat:** Zkontrolujte kabely; je-li to zapnuté, konzole se znovu připojí automaticky.

Automatické opětovné připojení je v desktopové aplikaci ve výchozím stavu zapnuté (**Nastavení** › **J-Link**, nebo **Pokročilé** (⋯) v liště zařízení).

<a id="target.not_connected"></a>
#### `target.not_connected`

**Zařízení není připojené.**

- **Pravděpodobně:** Konzole je odpojená, nebo se teprve znovu připojuje.
- **Co dělat:** Připojte konzoli znovu (F4).

Odeslali jste příkaz, když byla konzole odpojená. Se zapnutým automatickým opětovným připojením zní doporučení „Počkejte, až se konzole znovu připojí.“ V CLI spusťte konzoli znovu. Pokud k tomu dojde během dávkového souboru, zpráva zní „Dávka se zastavila po `<done>` z `<total>` příkazů.“

<a id="target.wrong_family"></a>
#### `target.wrong_family`

**J-Link je připojen k jinému MCU.**

- **Pravděpodobně:** J-Link je připojen k druhému konektoru zařízení.
- **Co dělat:** Připojte J-Link ke konektoru MCU, který chcete programovat.

Plochý kabel je v konektoru druhého MCU (například v konektoru LTE, když flashujete aplikační MCU). Zpráva může znít „Očekáván MCU `<target>` (`<part>`), ale nalezen `<found>`.“

<a id="target.other_connector"></a>
#### `target.other_connector`

**J-Link je připojen k jinému MCU zařízení.**

- **Pravděpodobně:** Konzole běží na jiném MCU; kabel J-Linku je na druhém konektoru.
- **Co dělat:** Přepojte kabel J-Linku ke konektoru MCU konzole, nebo aktualizujte firmware LTE.

U CHESTER zní zpráva „J-Link je připojen k MCU LTE.“, příčina „Konzole běží na MCU aplikace; kabel J-Linku je na druhém konektoru.“ a doporučení „Přepojte kabel J-Linku ke konektoru APP, nebo aktualizujte firmware LTE.“ Desktopová aplikace ji ukáže jako banner s tlačítky **Aktualizovat firmware LTE…** a **Zkusit znovu**; relace se sama znovu nepřipojí. Viz [J-Link je na konektoru LTE](#j-link-je-na-konektoru-lte).

<a id="target.reset_during_update"></a>
#### `target.reset_during_update`

**MCU LTE byl během aktualizace resetován.**

- **Pravděpodobně:** Aplikační firmware na aplikačním MCU resetoval MCU LTE přes jeho resetovací pin, zatímco se MCU LTE aktualizoval.
- **Co dělat:** Použijte průvodce aktualizací, který nejdřív zastaví aplikaci: Nahrát FW › Aktualizovat firmware LTE… v desktopové aplikaci, nebo `hwio chester lte flash --guided`.

Po neúspěšném kroku aktualizace LTE byl v registru důvodu resetu MCU LTE nastaven bit resetovacího pinu. Podrobnosti obsahují původní chybu (například `target.program_failed` nebo `firmware.modem_update_failed`) a hodnotu registru. Viz [Aktualizace LTE selže: MCU LTE byl resetován](#the-lte-update-fails-the-lte-mcu-was-reset). Hlásí ji jen obyčejná aktualizace LTE; v průvodci aktualizací zůstane původní chyba.

<a id="target.low_voltage"></a>
#### `target.low_voltage`

**MCU LTE hlásí příliš nízké napájecí napětí.**

- **Pravděpodobně:** Zařízení CHESTER nemá dostatečné napájení (baterie, zdroj) nebo kabel J-Linku nepropojuje referenci napájení.
- **Co dělat:** Zkontrolujte napájení nebo baterie zařízení CHESTER a kabel J-Linku na konektoru a potom to zkuste znovu.

nRF Util při nahrávání firmwaru modemu ohlásil LOW_VOLTAGE („Failed to configure Coresight: LOW_VOLTAGE“); jeho výstup je v **Podrobnosti**. V průvodci aktualizací zní doporučení „Zkontrolujte napájení zařízení CHESTER a kabel J-Linku na konektoru LTE a potom klikněte na Zkusit znovu.“

<a id="target.protected"></a>
#### `target.protected`

**MCU je chráněn proti čtení.**

- **Pravděpodobně:** Je zapnutá ochrana přístupového portu (APPROTECT).
- **Co dělat:** Obnovte MCU (tím se vymaže) a pak do něj nahrajte firmware znovu.

Obnovení (recover) ochranu odstraní, ale MCU úplně smaže, včetně bloku informací o produktu. Viz [Obnovení (recover)](flashing.md#obnovení-recover). U konkrétního MCU zní doporučení „Spusťte `hwio <profile> <target> recover` (vymaže MCU).“; v desktopové aplikaci použijte **Obnovit (recover)…** v části **Údržba** na stránce **Nahrát FW** (zobrazí se v režimu Expertní, **Nastavení › Obecné › Režim**, nebo jednou, když vás tam pošle průvodce řešením problémů).

U čipu STM32 (RDP úroveň 1) zní zpráva „Čip je chráněný proti čtení (RDP úroveň 1). Odemčení smaže celý čip, včetně jeho datové EEPROM.“ a doporučení „Odemkněte čip (tím se smaže): `hwio stm32 unlock --chip <chip>`.“ V desktopové aplikaci stiskněte **Odemknout…** v chybě nebo **Odemknout (smazat)…** v části **Údržba**. Firmware v čipu se ztratí a předem ho nejde zálohovat. Viz [Flashování čipů STM32](flashing.md#stm32-chips).

U zařízení STICKER zní zpráva „Tento STICKER je chráněný proti čtení. Odemčení smaže celý čip, včetně jeho sériového čísla, klíčů a konfigurace; HARDWARIO ho musí znovu zprovoznit.“ s doporučením „Odemčení tohoto čipu zatím není k dispozici; obraťte se na podporu HARDWARIO.“ (stejné doporučení se zobrazí u čipu STM32 `stm32wle5-256k`). Viz [`target.unlock_not_available`](#target.unlock_not_available).

<a id="target.program_failed"></a>
#### `target.program_failed`

**Programování MCU selhalo.**

- **Pravděpodobně:** Spojení bylo přerušeno, napájení je nízké nebo je MCU chráněn.
- **Co dělat:** Zkontrolujte kabely a napájení a zkuste to znovu.

Varianta příčiny „Programování bylo přerušeno; firmware může být zapsán jen zčásti.“ znamená, že firmware musíte nahrát znovu, jinak zařízení nebude fungovat.

<a id="target.erase_failed"></a>
#### `target.erase_failed`

**Mazání MCU selhalo.**

- **Pravděpodobně:** Spojení bylo přerušeno, napájení je nízké nebo je MCU chráněn.
- **Co dělat:** Zkontrolujte kabely a napájení a zkuste to znovu.

Dvě vzácné varianty se týkají bloku informací o produktu po smazání jen firmwaru: „nelze po smazání zkontrolovat“ a „Mazání paměti programu … změnilo také jeho blok informací o produktu (PIB)“. V obou případech znovu nemažte; postupujte podle doporučení a kontaktujte podporu HARDWARIO. Viz [UICR a blok informací o produktu](flashing.md#uicr-a-blok-informací-o-produktu).

<a id="target.recover_failed"></a>
#### `target.recover_failed`

**Obnovení MCU selhalo.**

- **Pravděpodobně:** Zařízení nemá napájení nebo jeho řídicí přístupový port neodpovídá.
- **Co dělat:** Odpojte a znovu připojte napájení zařízení a zkuste to znovu.

Viz [Obnovení (recover)](flashing.md#obnovení-recover).

<a id="pib.invalid"></a>
#### `pib.invalid`

**Blok informací o produktu (PIB) chybí nebo je poškozený.**

- **Pravděpodobně:** Nebyl nikdy zapsán, nebo byl vymazán úplným smazáním či obnovením.
- **Co dělat:** Pro jeho obnovení kontaktujte podporu HARDWARIO.

Blok informací o produktu obsahuje sériové číslo a verzi hardwaru. Zpráva může v závorce uvádět kontrolu, která selhala. Viz [UICR a blok informací o produktu](flashing.md#uicr-a-blok-informací-o-produktu).

<a id="ble.device_not_found"></a>
#### `ble.device_not_found`

**Zařízení Bluetooth nebylo nalezeno.**

- **Pravděpodobně:** Zařízení je mimo dosah, vypnuté nebo má vypnuté Bluetooth.
- **Co dělat:** Přibližte zařízení a ověřte, že má zapnuté Bluetooth.

V aplikaci **Vybrat jiné zařízení** vás vrátí do seznamu zařízení. V příkazové řádce pochází z `hwio ble console` nebo `hwio ble command` s `--name` nebo `-a`; zařízení v dosahu zobrazíte příkazem `hwio ble scan`. Viz [Bluetooth](bluetooth.md).

<a id="ble.connect_failed"></a>
#### `ble.connect_failed`

**K zařízení se nepodařilo připojit přes Bluetooth.**

- **Pravděpodobně:** Signál je slabý nebo je zařízení zaneprázdněné jiným připojením.
- **Co dělat:** Přibližte se, odpojte od zařízení jiné telefony nebo počítače a zkuste to znovu.

Varianta příčiny je „Zařízení odmítlo spustit konzoli: může být stále připojené (k tomuto nebo jinému počítači), nebo párování nebylo dokončeno.“ Potom počkejte několik sekund, nebo zařízení odpojte v systémovém nastavení Bluetooth. Viz [Párování](bluetooth.md#párování).

<a id="ble.service_not_found"></a>
#### `ble.service_not_found`

**Zařízení nenabízí službu konzole (NUS).**

- **Pravděpodobně:** Firmware nemá shell přes Bluetooth.
- **Co dělat:** Použijte firmware se zapnutou konzolí přes Bluetooth.

V zařízení neběží firmware CHESTER s konzolí přes Bluetooth.

<a id="ble.not_paired"></a>
#### `ble.not_paired`

**Zařízení není spárované s tímto počítačem.**

- **Pravděpodobně:** Párování bylo zrušeno, selhalo nebo bylo na jedné straně odstraněno.
- **Co dělat:** Spárujte zařízení: zadejte jeho přístupový klíč, až se systém zeptá.

Stiskněte **Spárovat** v aplikaci nebo spusťte `hwio ble pair` (Linux a Windows); v macOS se systém na přístupový klíč zeptá při připojení. Viz [Párování](bluetooth.md#párování).

<a id="ble.pairing_failed"></a>
#### `ble.pairing_failed`

**Párování se zařízením selhalo.**

- **Pravděpodobně:** Chybný přístupový klíč, vypršení času nebo zastaralé spárování na jedné straně.
- **Co dělat:** Odeberte zařízení v systémovém nastavení Bluetooth a spárujte ho znovu.

Když se HARDWARIO Monitor zeptal na přístupový klíč sám (Linux), příčina zní „Přístupový klíč byl chybný nebo zařízení párování odmítlo.“ a doporučení „Zkontrolujte přístupový klíč a zkuste to znovu tlačítkem Spárovat. Pokud bylo zařízení dříve spárované s jiným počítačem, odeberte ho tam nebo resetujte jeho spárování.“; po **Zrušit** je příčina „Párování bylo zrušeno.“. Spojení se zařízením, které se během párování přeruší, se hlásí také zde, ne jako [`ble.connect_failed`](#ble.connect_failed), a neopakuje se. Na příkazové řádce bez terminálu nebo s `--json` je doporučení „Run again with --passkey N.“. V Linuxu bez vlastního párovacího agenta aplikace může být příčinou také to, že se neobjevil dialog pro přístupový klíč, protože neběží žádný párovací agent. Viz [Párování](bluetooth.md#párování).

<a id="ble.write_failed"></a>
#### `ble.write_failed`

**Odeslání do zařízení přes Bluetooth selhalo.**

- **Pravděpodobně:** Spojení bylo během zápisu ztraceno.
- **Co dělat:** Připojte se znovu.

Spojení Bluetooth se ztratilo během odesílání příkazu.

<a id="ble.write_timeout"></a>
#### `ble.write_timeout`

**Zařízení nečte příkazy.**

- **Pravděpodobně:** Firmware je zaneprázdněný nebo spojení vázne.
- **Co dělat:** Připojte se znovu; pokud se to opakuje, restartujte zařízení.

Zařízení nepotvrdilo příkaz odeslaný přes Bluetooth včas.

<a id="ble.disconnected"></a>
#### `ble.disconnected`

**Spojení Bluetooth se zařízením bylo ztraceno.**

- **Pravděpodobně:** Zařízení je mimo dosah, bylo restartováno nebo vypnuto.
- **Co dělat:** Přibližte zařízení; konzole se znovu připojí automaticky, pokud je to zapnuté.

Zpráva může uvádět zařízení, například „Spojení Bluetooth s `<name>` bylo ztraceno.“

<a id="target.not_halted"></a>
#### `target.not_halted`

**Procesor běží.**

- **Pravděpodobně:** Registry lze číst jen při zastaveném jádru.
- **Co dělat:** Nejprve zastavte jádro.

Pochází z `hwio chester app regs` (nebo `lte regs`) a ze serveru MCP (`hwio mcp`). Použijte `hwio chester app regs --halt`: zastaví CPU jen na dobu čtení a pak ho nechá znovu běžet (v MCP `read_registers` s `halt: true`). Předchozí `hwio chester app halt` nepomůže, protože při připojení dalšího příkazu CPU opět běží.

<a id="target.address_out_of_range"></a>
#### `target.address_out_of_range`

**Rozsah adres není pro tuto operaci povolen.**

- **Pravděpodobně:** Zápis do paměti je povolen jen v rozsazích RAM a periferií cílového MCU.
- **Co dělat:** Použijte adresu uvnitř rozsahů RAM nebo periferií cílového MCU.

Pochází z `mem read`, `mem write` a ze serveru MCP (`hwio mcp`). Příčina může také uvádět, že rozsah přesahuje konec adresního prostoru, nebo že zasahuje do systémových či ladicích registrů procesoru nebo do registrů řadiče paměti flash, do kterých se nikdy nezapisuje.

<a id="target.memory_access_failed"></a>
#### `target.memory_access_failed`

**Čtení nebo zápis paměti cílového MCU selhal.**

- **Pravděpodobně:** Adresa není namapovaná, nebo je jádro ve stavu chyby.
- **Co dělat:** Zkontrolujte adresu a zkuste to znovu po resetu.

Pochází z `mem read`, `mem write` a ze serveru MCP (`hwio mcp`).

<a id="target.wrong_chip"></a>
#### `target.wrong_chip`

**Připojený čip není ten zvolený.**

- **Pravděpodobně:** Programátor je připojený k jinému čipu, nebo byl zvolen jiný čip.
- **Co dělat:** Zkontrolujte, že je kabel na správném konektoru, nebo zvolte nalezený čip.

Čip STM32: jeho ID nebo velikost paměti flash neodpovídá zvolenému čipu. Zpráva uvádí nalezený čip, například „Připojený čip je `<found>` (ID `<0x447>`), ne zvolený `<chip>`.“, a doporučení uvádí jeho ID pro `--chip`. Když je nalezený čip v seznamu, desktopová aplikace nabídne **Použít &lt;nalezený čip&gt;**, které přepne čip karty. Viz [Flashování čipů STM32](flashing.md#stm32-chips).

<a id="target.unknown_part"></a>
#### `target.unknown_part`

**Čip hlásí číslo součástky, které tato verze HARDWARIO Monitor nezná.**

- **Pravděpodobně:** Čip je novější než tato verze HARDWARIO Monitor.
- **Co dělat:** Aktualizujte HARDWARIO Monitor, nebo nahlaste číslo součástky společnosti HARDWARIO.

Čip Nordic zvolené rodiny, jehož součástku HARDWARIO Monitor nezná. Zpráva součástku jmenuje, například „Čip hlásí součástku 0x52850, kterou tato verze HARDWARIO Monitor nezná.“; v **Podrobnostech** je surové číslo součástky a varianta z FICR.

<a id="target.family_not_supported"></a>
#### `target.family_not_supported`

**HARDWARIO Monitor zatím neumí programovat tuto rodinu čipů.**

- **Pravděpodobně:** Tato verze HARDWARIO Monitor ji nepodporuje.
- **Co dělat:** Pro tyto čipy použijte nRF Util.

Zpráva jmenuje rodinu, například „HARDWARIO Monitor zatím neumí programovat čipy nRF54H.“; pro tyto čipy použijte nRF Util (`nrfutil device`).

<a id="target.permanently_protected"></a>
#### `target.permanently_protected`

**Tento čip je trvale zamčený (RDP úroveň 2) a nelze ho přeprogramovat.**

- **Pravděpodobně:** Jeho ochrana proti čtení byla nastavena na úroveň 2, kterou nelze vrátit.
- **Co dělat:** Vyměňte čip nebo modul.

RDP úroveň 2 čipu STM32 natrvalo vypne ladicí přístup; nemůže ji odstranit HARDWARIO Monitor ani žádný jiný nástroj.

<a id="target.unlock_failed"></a>
#### `target.unlock_failed`

**Odemčení čipu selhalo.**

- **Pravděpodobně:** Ochrana proti čtení nebyla odstraněna včas, nebo se ztratilo spojení.
- **Co dělat:** Vypněte a zapněte napájení desky, zkontrolujte připojení a odemkněte čip znovu.

Odemčení čeká až 60 s, než se čip smaže a vrátí se na RDP úroveň 0. Použijte **Odemknout (smazat)…** v části **Údržba** na stránce **Nahrát FW**, nebo `hwio stm32 unlock`. Viz [Flashování čipů STM32](flashing.md#stm32-chips).

<a id="target.unlock_not_available"></a>
#### `target.unlock_not_available`

**Odemčení tohoto čipu zatím není k dispozici.**

- **Pravděpodobně:** Postup odemčení čipů STM32WL nebyl ověřen na hardwaru.
- **Co dělat:** Obraťte se na podporu HARDWARIO.

HARDWARIO Monitor neodemkne čip STM32WL chráněný proti čtení (STICKER nebo čip STM32 `stm32wle5-256k`), dokud nebude postup otestován na skutečných čipech. `hwio sticker app unlock` a `hwio stm32 unlock` skončí touto chybou dřív, než se čipu dotknou, a desktopová aplikace u takového čipu **Odemknout** nenabízí. Firmware STICKER 2.0.0 ochranu proti čtení nezapíná. Viz [Aktualizace firmwaru STICKER](sticker-firmware.md#maintenance).

<a id="category-firmware"></a>
<a id="nfc.no_tag"></a>
#### `nfc.no_tag`

**Na čtečce není žádný STICKER.**

- **Pravděpodobně:** Během doby čekání nebyl rozpoznán žádný tag.
- **Co dělat:** Položte STICKER naplocho na čtečku, anténou NFC dolů.

`--wait` nastavuje, jak dlouho příkazová řádka čeká (výchozí hodnota 25 s).

<a id="nfc.tag_lost"></a>
#### `nfc.tag_lost`

**STICKER byl odsunut ze čtečky.**

- **Pravděpodobně:** Tag během příkazu opustil pole čtečky.
- **Co dělat:** Nechte ho na čtečce a zkuste to znovu.

Když Monitor restartoval pole NFC a čtečka potom nehlásila žádný tag, rada zní jinak: *Pokud je STICKER stále na
čtečce, odpojte čtečku, znovu ji připojte a zkuste to znovu.* U čteček, které pole restartovat neumějí, vás aplikace
(v liště zařízení karty) nebo příkazová řádka požádá, abyste STICKER zvedli a položili zpět; pokud se to nestalo včas,
zpráva zní *STICKER nebyl zvednut a položen zpět.* Viz [STICKER přes NFC](sticker-nfc.md#lift-and-replace).

<a id="sticker.no_power"></a>
#### `sticker.no_power`

**STICKER neodpovídá.**

- **Pravděpodobně:** Baterie chybí nebo je vybitá, nebo se zařízení ještě spouští.
- **Co dělat:** Zkontrolujte baterii a nechte STICKER několik sekund na čtečce.

<a id="sticker.legacy_firmware"></a>
#### `sticker.legacy_firmware`

**Tento STICKER má firmware 1.4 nebo vadnou schránku NFC.**

- **Pravděpodobně:** Schránku NFC nelze zapnout.
- **Co dělat:** Aktualizujte firmware přes J-Link, nebo zařízení nakonfigurujte aplikací HARDWARIO Manager v Androidu.

V desktopové aplikaci zpráva nabízí **Aktualizovat přes J-Link…**. Viz [Aktualizace firmwaru STICKER](sticker-firmware.md) a její [kontrolní seznam pro firmware 1.4](sticker-firmware.md#updating-from-firmware-1-4).

<a id="sticker.firmware_not_answering"></a>
#### `sticker.firmware_not_answering`

**Firmware zařízení STICKER neodpovídá.**

- **Pravděpodobně:** Firmware 2.0 běží, ale požadavek nepřečetl.
- **Co dělat:** Vyjměte baterii, vložte ji znovu a položte STICKER zpět na čtečku.

Monitor to od [`sticker.legacy_firmware`](#sticker.legacy_firmware) rozliší podle konfiguračních registrů tagu, které
nastavuje jen firmware 2.0 (podrobnosti je ukazují); verze firmwaru uložená v záznamu NFC tagu se nepoužívá, protože
po aktualizaci firmwaru může být zastaralá.

<a id="sticker.unsupported_config_version"></a>
#### `sticker.unsupported_config_version`

**Tento firmware STICKER není podporován.**

- **Pravděpodobně:** Zařízení používá verzi konfigurace, kterou tato verze HARDWARIO Monitor nepodporuje.
- **Co dělat:** Aktualizujte HARDWARIO Monitor.

<a id="sticker.rejected"></a>
#### `sticker.rejected`

**STICKER příkaz odmítl.**

- **Pravděpodobně:** Chybný tajný klíč nebo token výrobce, nebo starý čítač zpráv.
- **Co dělat:** Zkontrolujte, zda je uložený klíč tohoto zařízení STICKER aktuální (Uložená zařízení STICKER).

Viz [Uložená zařízení STICKER](sticker-nfc.md#saved-stickers).

<a id="sticker.no_reply"></a>
#### `sticker.no_reply`

**STICKER neodpověděl.**

- **Pravděpodobně:** Odpověď se ztratila, nebo zařízení ignorovalo zprávu, kterou nedokázalo ověřit.
- **Co dělat:** Zkuste to znovu. Pokud se to opakuje, zkontrolujte klíč.

<a id="sticker.device_error"></a>
#### `sticker.device_error`

**STICKER ohlásil chybu.**

- **Pravděpodobně:** Firmware nedokázal příkaz provést.
- **Co dělat:** Zkontrolujte odeslané hodnoty a stav zařízení a zkuste to znovu.

Zpráva uvádí chybu firmwaru (například `NOT_READY: claimed`) a nastavení, kterého se týká.

<a id="sticker.outcome_unknown"></a>
#### `sticker.outcome_unknown`

**Není známo, zda byl příkaz proveden.**

- **Pravděpodobně:** Zařízení se restartovalo, nebo se po příkazu s restartem ztratila odpověď.
- **Co dělat:** Pro kontrolu si přečtěte informace o zařízení.

### Firmware (návratový kód 7)

<a id="remote.firmware_not_in_catalog"></a>
#### `remote.firmware_not_in_catalog`

**Tento firmware není v katalogu HARDWARIO.**

- **Pravděpodobně:** Vzdálené nahrání přijímá jen firmware z katalogu firmwaru HARDWARIO, určený jeho ID.
- **Co dělat:** Zkontrolujte ID firmwaru, nebo požádejte zákazníka, aby soubor nahrál sám u sebe.

<a id="firmware.hex_parse_error"></a>
#### `firmware.hex_parse_error`

**Soubor s firmwarem není platný soubor HEX.**

- **Pravděpodobně:** Soubor je poškozený nebo to není soubor HEX.
- **Co dělat:** Použijte soubor .hex vytvořený sestavením nebo jej stáhněte znovu.

Zpráva může uvádět řádek, například „Soubor s firmwarem není platný soubor HEX (řádek `<n>`).“

<a id="firmware.invalid_image"></a>
#### `firmware.invalid_image`

**Soubor není podporovaný soubor s firmwarem.**

- **Pravděpodobně:** Nejde o balíček CHESTER LTE, zip s firmwarem modemu ani soubor HEX, nebo zip překračuje bezpečnostní limity.
- **Co dělat:** Použijte soubor .hex pro CHESTER nebo balíček LTE (.zip).

HARDWARIO Monitor kontroluje obsah souboru, ne příponu. Varianty: „Soubor není balíček CHESTER LTE, firmware modemu ani soubor HEX.“ a u staženého souboru „Stažený soubor není `<name>`.“

<a id="firmware.out_of_range"></a>
#### `firmware.out_of_range`

**Firmware neodpovídá MCU.**

- **Pravděpodobně:** Obraz byl sestaven pro jiný MCU.
- **Co dělat:** Zkontrolujte, že je firmware určen pro tento MCU.

Zpráva může uvádět adresu, například „Firmware neodpovídá MCU `<target>` (adresa `<addr>`).“ Varianta „Firmware zapisuje do bloku informací o produktu (PIB) (adresa `<addr>`).“ znamená, že by obraz přepsal blok informací o produktu, což není nikdy povoleno.

U zařízení STICKER varianta „Tento soubor by přepsal identitu a nastavení zařízení STICKER (0x0803C000-0x0803FFFF). Použijte obraz firmwaru STICKER.“ znamená, že soubor obsahuje data v oblasti se sériovým číslem, klíči a konfigurací; takový soubor se nikdy nenahraje. Viz [Aktualizace firmwaru STICKER](sticker-firmware.md#flash-in-the-app).

<a id="firmware.uicr_in_image"></a>
#### `firmware.uicr_in_image`

**Firmware zapisuje také do konfigurační oblasti UICR.**

- **Pravděpodobně:** Sestavení obsahuje nastavení UICR.
- **Co dělat:** Pokud je to záměr, spusťte příkaz znovu s --allow-uicr; blok informací o produktu (PIB) zůstane zachován.

`--allow-uicr` je volba CLI; v desktopové aplikaci zapněte **Povolit zápis UICR** v části **Možnosti** na stránce **Nahrát FW**. Viz [UICR a blok informací o produktu](flashing.md#uicr-a-blok-informací-o-produktu).

<a id="firmware.verify_failed"></a>
#### `firmware.verify_failed`

**Ověření zapsaného firmwaru selhalo.**

- **Pravděpodobně:** Spojení je nestabilní nebo je paměť flash chráněná či vadná.
- **Co dělat:** Nahrajte firmware znovu; pokud se chyba opakuje, snižte rychlost J-Linku nebo zkontrolujte kabely.

Zpráva může uvádět adresu, například „Ověření selhalo na adrese `<0xADDR>`.“ Nižší rychlost nastavíte v **Pokročilé** (⋯) v liště zařízení, v **Nastavení** › **J-Link**, nebo volbou `--jlink-speed`.

<a id="firmware.not_found_in_catalog"></a>
#### `firmware.not_found_in_catalog`

**Firmware nebyl v katalogu nalezen.**

- **Pravděpodobně:** ID firmwaru je chybné nebo byl firmware smazán.
- **Co dělat:** Zkontrolujte ID firmwaru.

Zobrazí se, když flashujete podle 32místného ID firmwaru. Zpráva může uvádět ID, například „Firmware `<id>` nebyl v katalogu nalezen.“

<a id="firmware.modem_update_failed"></a>
#### `firmware.modem_update_failed`

**Aktualizace firmwaru modemu selhala.**

- **Pravděpodobně:** Zip s firmwarem modemu je chybný, spojení bylo přerušeno nebo nRF Util ohlásil chybu (viz Podrobnosti).
- **Co dělat:** Zkontrolujte kabel a napájení a nahrajte firmware modemu znovu.

Firmware modemu LTE zapisuje nRF Util; jeho výstup je v **Podrobnosti**. Viz [Nordic nRF Util](install.md#nordic-nrf-util-jen-firmware-modemu-lte). V průvodci aktualizací zní doporučení „Zkontrolujte napájení zařízení CHESTER a kabel J-Linku na konektoru LTE a potom klikněte na Zkusit znovu.“

<a id="firmware.checksum_mismatch"></a>
#### `firmware.checksum_mismatch`

**Stažený firmware je poškozený (nesouhlasí kontrolní součet).**

- **Pravděpodobně:** Soubor byl během stahování změněn nebo poškozen.
- **Co dělat:** Zkuste to znovu; pokud se to opakuje, nahlaste to společnosti HARDWARIO.

Stažený soubor neodpovídal kontrolnímu součtu z katalogu, proto nebyl použit. Desktopová aplikace může ukázat „Stažený soubor je poškozený. Zkuste to znovu.“

<a id="firmware.bin_address_required"></a>
#### `firmware.bin_address_required`

**Pro tento soubor .bin je potřeba počáteční adresa.**

- **Pravděpodobně:** Soubor .bin obsahuje jen bajty, ne to, kam patří.
- **Co dělat:** Zadejte počáteční adresu (například 0x08000000).

V desktopové aplikaci zadejte **Počáteční adresu** na kartě firmwaru; v CLI použijte `--address` (`hwio stm32 flash` má výchozí začátek paměti flash, `0x08000000`); přes MCP argument `address`.

<a id="category-network"></a>
### Síť (návratový kód 8)

<a id="network.download_failed"></a>
#### `network.download_failed`

**Stažení firmwaru selhalo.**

- **Pravděpodobně:** Není připojení k internetu, blokuje jej proxy nebo selhal server.
- **Co dělat:** Zkontrolujte připojení k internetu a zkuste to znovu.

Zpráva může uvádět firmware, například „Stažení firmwaru `<id>` selhalo.“ nebo „Stažení `<name>` selhalo.“ V desktopové aplikaci můžete místo toho zvolit také vlastní soubor.

<a id="remote.relay_unreachable"></a>
#### `remote.relay_unreachable`

**Nelze se spojit se serverem podpory.**

- **Pravděpodobně:** Spojení se serverem podpory (wss://terminal.hardwario.com) blokuje síť, proxy nebo firewall.
- **Co dělat:** Zkontrolujte připojení k internetu nebo zkuste jinou síť.

Pochází z relace vzdálené podpory (Sdílet s podporou, Připojit se k relaci podpory, `hwio remote`). Po ztrátě spojení se aplikace 5 minut pokouší spojení obnovit. Viz [Problémy s relací vzdálené podpory](#remote-support-session-problems).

<a id="remote.code_collision"></a>
#### `remote.code_collision`

**Tento kód relace používá jiné zařízení.**

- **Pravděpodobně:** Někdo jiný sdílí konzoli pod stejným kódem relace. Relace byla z bezpečnostních důvodů ukončena.
- **Co dělat:** Zahajte sdílení znovu a dostanete nový kód.

<a id="remote.host_ended"></a>
#### `remote.host_ended`

**Vzdálená relace skončila.**

- **Pravděpodobně:** Zákazník ukončil sdílení, nebo se odpojilo jeho zařízení či HARDWARIO Monitor.
- **Co dělat:** Pokud potřebujete více času, požádejte zákazníka, aby konzoli sdílel znovu.

Vidí ji ten, kdo se k relaci připojil, když spojení se serverem definitivně skončilo.

<a id="remote.protocol_error"></a>
#### `remote.protocol_error`

**Neočekávaná data ve vzdálené relaci.**

- **Pravděpodobně:** Server podpory nebo druhý účastník poslal data, kterým HARDWARIO Monitor nerozumí. Byla ignorována, nebo byla relace z bezpečnostních důvodů ukončena.
- **Co dělat:** Nahlaste problém s diagnostickou zprávou.

<a id="remote.application_not_restored"></a>
#### `remote.application_not_restored`

**Firmware LTE byl aktualizován, ale aplikace nebyla zapsána zpět.**

- **Pravděpodobně:** Řízená aktualizace LTE skončila dříve, než byla aplikace zapsána zpět, nebo se nepodařilo uložit kopii aplikace. MCU aplikace je prázdný.
- **Co dělat:** Nahrajte aplikaci: požádejte zákazníka, aby ji nahrál, nebo požádejte o nahrání firmwaru z katalogu.

Hlásí se připojenému po vzdálené aktualizaci LTE (**Požádat o aktualizaci firmwaru LTE**, `hwio remote join --lte-update`).

<a id="update.network"></a>
#### `update.network`

**Nepodařilo se spojit s GitHubem a zjistit dostupnost aktualizací.**

- **Pravděpodobně:** Není k dispozici připojení k internetu, nebo GitHub blokuje firewall či proxy.
- **Co dělat:** Zkontrolujte připojení nebo to zkuste později.

Pochází z kontroly aktualizací (**Nastavení** › **O aplikaci**, nebo `hwio update check`).

<a id="update.rate_limited"></a>
#### `update.rate_limited`

**GitHub dočasně odmítl kontrolu aktualizací.**

- **Pravděpodobně:** GitHub omezuje, jak často se smí z jedné síťové adresy ptát; limit mohly vyčerpat jiné počítače ve stejné síti.
- **Co dělat:** Zkuste to znovu za hodinu.

Pochází z kontroly aktualizací. GitHub omezuje počet požadavků z jedné síťové adresy.

<a id="update.bad_response"></a>
#### `update.bad_response`

**Informace o aktualizacích z GitHubu se nepodařilo přečíst.**

- **Pravděpodobně:** GitHub poslal neočekávanou odpověď, nebo ji změnila proxy.
- **Co dělat:** Zkuste to později; pokud problém trvá, podívejte se na stránku vydání: https://github.com/hardwario/monitor/releases

Pochází z kontroly aktualizací.

<a id="update.too_large"></a>
#### `update.too_large`

**Informace o aktualizacích z GitHubu se nepodařilo přečíst.**

- **Pravděpodobně:** GitHub poslal neočekávanou odpověď, nebo ji změnila proxy.
- **Co dělat:** Zkuste to později; pokud problém trvá, podívejte se na stránku vydání: https://github.com/hardwario/monitor/releases

Pochází z kontroly aktualizací, když je odpověď z GitHubu větší, než je povoleno. Používá stejné texty jako `update.bad_response`.

<a id="category-io"></a>
### Soubory a nastavení: io (návratový kód 3)

<a id="io.file_not_found"></a>
#### `io.file_not_found`

**Soubor nebyl nalezen.**

- **Pravděpodobně:** Cesta je chybná nebo byl soubor přesunut či smazán.
- **Co dělat:** Zkontrolujte cestu k souboru (viz Podrobnosti).

Cesta je v **Podrobnosti**. U serveru MCP (`hwio mcp`) může zpráva znít "The `<what>` `<dir>` does not exist." u volby se složkou, například `--dump-dir`. U `hwio chester app flash` a `hwio chester lte flash` jmenuje soubor firmwaru, který neexistuje, například "The file `<path>` does not exist."

<a id="io.read_failed"></a>
#### `io.read_failed`

**Soubor nelze přečíst.**

- **Pravděpodobně:** Nemáte oprávnění ke čtení nebo disk ohlásil chybu.
- **Co dělat:** Zkontrolujte cestu k souboru a jeho oprávnění (viz Podrobnosti).

U dávkového souboru konzole v desktopové aplikaci zní zpráva „Dávkový soubor se nepodařilo přečíst.“

<a id="io.write_failed"></a>
#### `io.write_failed`

**Soubor nelze zapsat.**

- **Pravděpodobně:** Disk je plný nebo jen pro čtení, nebo nemáte oprávnění k zápisu.
- **Co dělat:** Zkontrolujte cestu, volné místo na disku a oprávnění (viz Podrobnosti).

Cesta je v **Podrobnosti**. Varianty: „Soubor se nepodařilo uložit.“ při ukládání konzole v desktopové aplikaci a „Soubor s výpisem konzole nelze zapsat; ukládání do souboru je pro tuto relaci vypnuté.“ U serveru MCP (`hwio mcp`) může zpráva znít "The `<what>` `<dir>` is not writable."

<a id="settings.newer_schema"></a>
#### `settings.newer_schema`

**Nastavení bylo uloženo novější verzí a je otevřeno jen pro čtení.**

- **Pravděpodobně:** Nyní běží starší verze aplikace HARDWARIO Monitor.
- **Co dělat:** Změny nebudou uloženy; aktualizujte HARDWARIO Monitor.

Nastává poté, co jste použili novější verzi a potom spustili starší. Desktopová aplikace ukáže banner „Nastavení vytvořila novější verze a jsou jen pro čtení.“ Soubor nastavení se nemění, takže novější verze má dál všechna svá nastavení.

<a id="diag.report_write_failed"></a>
#### `diag.report_write_failed`

**Diagnostickou zprávu se nepodařilo uložit.**

- **Pravděpodobně:** Do složky nelze zapisovat nebo je disk plný.
- **Co dělat:** Zvolte jinou složku.

Pochází z **Nápověda** › **Vytvořit diagnostickou zprávu…** nebo z `hwio diag report`. Viz [Diagnostická zpráva](privacy.md#diagnostická-zpráva).

<a id="mcp.port_in_use"></a>
#### `mcp.port_in_use`

**Port MCP je již používán.**

- **Pravděpodobně:** Naslouchá na něm jiný HARDWARIO Monitor, `hwio mcp --http` nebo jiný server MCP (například rttt).
- **Co dělat:** Ukončete druhý server nebo zvolte jiný port pomocí --port.

Server MCP (`hwio mcp --http`). Viz [MCP](../en/mcp.md).

<a id="mcp.listen_failed"></a>
#### `mcp.listen_failed`

**Server MCP se nepodařilo spustit.**

- **Pravděpodobně:** Operační systém odmítl otevřít naslouchající socket na 127.0.0.1.
- **Co dělat:** Zvolte jiný port pomocí --port.

Server MCP (`hwio mcp --http`).

<a id="mcp.token_file"></a>
#### `mcp.token_file`

**Soubor s tokenem MCP nelze přečíst ani vytvořit.**

- **Pravděpodobně:** Soubor nebo jeho složka mají nesprávná oprávnění, nebo soubor neobsahuje platný token.
- **Co dělat:** Zkontrolujte oprávnění souboru, nebo soubor smažte, aby se vytvořil nový token.

Server MCP (`hwio mcp --http`). Viz [Security](../en/mcp.md#security).

<a id="io.file_exists"></a>
#### `io.file_exists`

**Výstupní soubor již existuje.**

- **Pravděpodobně:** Tento příkaz nikdy nepřepisuje existující soubory.
- **Co dělat:** Zvolte nový název souboru, nebo soubor nejprve smažte.

Pochází z příkazů, které zapisují soubor s `-o` (například `uicr read` nebo `mem read`), a z výpisů paměti serveru MCP (`hwio mcp`). Chcete-li soubor nahradit, přidejte `--force`.

<a id="cli.file_is_symlink"></a>
#### `cli.file_is_symlink`

**Výstupní soubor je symbolický odkaz.**

- **Pravděpodobně:** Symbolické odkazy se nikdy nenásledují ani nenahrazují, ani s volbou --force.
- **Co dělat:** Zvolte jiný název souboru, nebo nejprve odkaz odstraňte.

Jen CLI, s `-o FILE --force`.

<a id="category-usage"></a>
<a id="sticker.keys_file_invalid"></a>
#### `sticker.keys_file_invalid`

**Soubor s klíči nelze použít.**

- **Pravděpodobně:** Soubor není souborem s klíči STICKER, nebo je v něm neplatný řádek.
- **Co dělat:** Opravte soubor; formát je serial,name,secret_key,vendor_key,tags.

Soubor CSV s klíči STICKER, například soubor importovaný na stránce Uložená zařízení STICKER, nelze přečíst. Viz
[Import a export](sticker-nfc.md#import-export).

<a id="sticker.keys_write_failed"></a>
#### `sticker.keys_write_failed`

**Nový klíč nelze uložit, proto do zařízení STICKER nebylo nic odesláno.**

- **Pravděpodobně:** Do databáze uložených zařízení STICKER nelze zapisovat.
- **Co dělat:** Spusťte kontroly (Doctor) a zkuste to znovu.

Změna klíče (**Změnit tajný klíč**, **Reset výrobcem**, `hwio sticker set-key`) uloží nový klíč dřív, než ho odešle.
STICKER si ponechá starý klíč.

<a id="stickerdb.unavailable"></a>
#### `stickerdb.unavailable`

**Databázi uložených zařízení STICKER nelze otevřít.**

- **Pravděpodobně:** Soubor je poškozený, zamčený nebo do něj nelze zapisovat.
- **Co dělat:** Spusťte kontroly (Doctor). Obnovte data z posledního exportu.

`hwio doctor` ukazuje důvod u kontroly **Saved STICKERs** (v aplikaci **Spustit kontroly**, kontrola **Uložená zařízení STICKER**). Monitor
poškozenou databázi nikdy nenahradí: přesuňte složku `stickers` ze složky dat Monitoru jinam, spusťte Monitor znovu
a importujte svůj poslední export s klíči ([Záloha](sticker-nfc.md#backup)). Databáze vytvořená novější verzí
HARDWARIO Monitor vyžaduje tuto verzi.

<a id="stickerdb.import_invalid"></a>
#### `stickerdb.import_invalid`

**Soubor nelze importovat.**

- **Pravděpodobně:** Řádek souboru je neplatný.
- **Co dělat:** Opravte soubor; formát je serial,name,secret_key,vendor_key,tags.

Viz [Import a export](sticker-nfc.md#import-export).

### Použití (návratový kód 2)

<a id="usage.invalid_argument"></a>
#### `usage.invalid_argument`

**Argument nebo volba je neplatná.**

- **Pravděpodobně:** Požadavek obsahuje nepodporovanou hodnotu.
- **Co dělat:** Zkontrolujte argumenty a zkuste to znovu.

Zpráva obvykle přesně uvádí, která hodnota je chybná, například chybná volba (doporučení pak zní "Run `hwio --help`."), neznámý profil zařízení nebo cíl, rychlost J-Linku nebo latence mimo rozsah, chybná adresa nebo délka, ID firmwaru, které nemá 32 šestnáctkových číslic, nebo více zařízení Bluetooth odpovídajících `--name` (použijte `--address`). V desktopové aplikaci zahrnuje také dávkové soubory konzole, které jsou příliš velké, obsahují příliš dlouhý příkaz nebo neobsahují žádné příkazy. Viz [CLI](../en/cli.md).

<a id="remote.code_invalid"></a>
#### `remote.code_invalid`

**Kód relace není platný.**

- **Pravděpodobně:** Kód relace musí být číslo: 6 číslic z HARDWARIO Monitor, až 6 číslic z webového Terminalu.
- **Co dělat:** Zkontrolujte kód a zadejte ho znovu.

<a id="remote.operation_unsupported_peer"></a>
#### `remote.operation_unsupported_peer`

**Aplikace zákazníka podporuje jen konzoli.**

- **Pravděpodobně:** Zákazník používá webový Terminal, který nemůže zařízení vzdáleně flashovat, smazat, obnovit (recover) ani resetovat.
- **Co dělat:** Požádejte zákazníka, aby konzoli sdílel z aplikace HARDWARIO Monitor.

Také když zákazník sdílí konzoli přes Bluetooth, která flashování nemá.

<a id="remote.target_unsupported"></a>
#### `remote.target_unsupported`

**Zařízení zákazníka takový cíl nemá, nebo tato operace na něm není vzdáleně dostupná.**

- **Pravděpodobně:** Zařízení nebo jeho firmware ji v relaci vzdálené podpory nepodporuje.
- **Co dělat:** Zvolte jinou operaci, nebo požádejte zákazníka, aby ji provedl lokálně.

Podpora se starší verzí HARDWARIO Monitor místo toho vidí `remote.operation_denied`.

<a id="remote.command_refused"></a>
#### `remote.command_refused`

**Monitor zákazníka tento příkaz odmítl.**

- **Pravděpodobně:** Četl by nebo měnil klíče či identitu zařízení, což v relaci vzdálené podpory není možné.
- **Co dělat:** Pokud je opravdu potřeba, požádejte zákazníka, aby jej spustil lokálně.

<a id="remote.command_not_delivered"></a>
#### `remote.command_not_delivered`

**Aplikace zákazníka příkaz do zařízení nepředala.**

- **Pravděpodobně:** Ještě nemáte v relaci povolení, bylo odesláno příliš mnoho příkazů za sekundu, nebo je relace zaneprázdněná.
- **Co dělat:** Chvíli počkejte a zkuste to znovu.

Tuto chybu dostane jen klient AI, který pracuje se zařízením zákazníka přes váš HARDWARIO Monitor.

<a id="remote.waiting_for_customer"></a>
#### `remote.waiting_for_customer`

**Zákazník vás do relace ještě nepustil.**

- **Pravděpodobně:** HARDWARIO Monitor zákazníka se zákazníka zeptá, než podpora může posílat příkazy.
- **Co dělat:** Požádejte zákazníka, aby vás pustil, a zkuste to znovu.

Tuto chybu dostane jen klient AI, který pracuje se zařízením zákazníka přes váš HARDWARIO Monitor.

<a id="usage.confirmation_required"></a>
#### `usage.confirmation_required`

**Tato operace vyžaduje potvrzení.**

- **Pravděpodobně:** Příkaz běží neinteraktivně, takže se nemůže zeptat.
- **Co dělat:** Spusťte ho znovu s volbou --yes.

Jen CLI. Příkazy, které mažou nebo zapisují (flash, erase, recover, zápisy do paměti a UICR, `jlink update-firmware`, dávka konzole), se před spuštěním ptají. Bez terminálu nebo s `--json` se zeptat nemohou.

<a id="ble.pairing_not_supported"></a>
#### `ble.pairing_not_supported`

**Tento systém páruje zařízení Bluetooth jen při připojení.**

- **Pravděpodobně:** macOS zařízení spáruje automaticky při připojení.
- **Co dělat:** Připojte se k zařízení; macOS se zeptá na přístupový klíč.

Jen macOS, z `hwio ble pair`. Viz [Párování](bluetooth.md#párování).

<a id="mcp.tool_not_allowed"></a>
#### `mcp.tool_not_allowed`

**Tento nástroj MCP server nepovoluje.**

- **Pravděpodobně:** Destruktivní nástroje je nutné povolit při spuštění serveru.
- **Co dělat:** Spusťte server s --allow a kategorií nástroje, nebo s --allow all.

Server MCP (`hwio mcp`). Zpráva může uvádět nástroj a položky, které je třeba povolit, například "Start the server with --allow `<items>` (or --allow all)." Viz [Security](../en/mcp.md#security).

<a id="mcp.device_ambiguous"></a>
#### `mcp.device_ambiguous`

**Je připojeno více zařízení a nástroj neví, které použít.**

- **Pravděpodobně:** Argument device chybí, ale otevřeno je více zařízení.
- **Co dělat:** Zadejte argument device; identifikátory ukáže list_devices.

Server MCP (`hwio mcp`). `list_devices` je nástroj MCP.

<a id="mcp.device_not_open"></a>
#### `mcp.device_not_open`

**Zařízení není připojené.**

- **Pravděpodobně:** Nebylo nikdy připojeno, bylo odpojeno, nebo byla zavřena jeho karta.
- **Co dělat:** Nejprve zavolejte connect.

Server MCP (`hwio mcp`). `connect` je nástroj MCP.

<a id="mcp.capability_missing"></a>
#### `mcp.capability_missing`

**Tento nástroj potřebuje připojení přes J-Link.**

- **Pravděpodobně:** Zařízení je připojené přes Bluetooth, které poskytuje jen konzoli.
- **Co dělat:** Připojte zařízení pomocí sondy J-Link.

Server MCP (`hwio mcp`).

<a id="mcp.to_file_not_allowed"></a>
#### `mcp.to_file_not_allowed`

**Název souboru musí být prostý název.**

- **Pravděpodobně:** Výpisy paměti se zapisují jen do složky výpisů serveru.
- **Co dělat:** Použijte prostý název souboru, například flash.bin, nebo spusťte server s volbou --dump-dir DIR.

Server MCP (`hwio mcp`). Zpráva může uvádět složku výpisů. Viz [Security](../en/mcp.md#security).

<a id="category-timeout"></a>
<a id="sticker.unknown_device"></a>
#### `sticker.unknown_device`

**Pro tento STICKER není k dispozici žádný klíč.**

- **Pravděpodobně:** Není mezi uloženými zařízeními STICKER, nebo bylo uloženo bez tajného klíče.
- **Co dělat:** Přidejte klíč tohoto zařízení STICKER na stránce Uložená zařízení STICKER, nebo ho importujte.

V aplikaci: **Přidat jeho klíč…** v kartě zařízení STICKER. V příkazové řádce: `hwio sticker db add SERIAL
--secret-key-file FILE` nebo `hwio sticker db import FILE`. Viz
[Uložená zařízení STICKER](sticker-nfc.md#saved-stickers).

### Vypršení časového limitu (návratový kód 9)

<a id="timeout"></a>
#### `timeout`

**Vypršel časový limit operace.**

- **Pravděpodobně:** Druhá strana neodpověděla včas.
- **Co dělat:** Zkuste to znovu.

Obecné vypršení časového limitu: například se zařízení nepřipojilo včas („Zařízení se nepřipojilo včas.“), flashování nebo mazání trvalo příliš dlouho, nebo nRF Util nedoběhl. `hwio chester app info` používá vlastní texty, když firmware neodpoví na `info show`.

<a id="stickerdb.busy"></a>
#### `stickerdb.busy`

**Databáze uložených zařízení STICKER je zaneprázdněná.**

- **Pravděpodobně:** Jiný proces HARDWARIO Monitor ji drží déle než 5 s.
- **Co dělat:** Zkuste to znovu.

Aplikace, `hwio` a `hwio mcp` mohou databázi používat současně; každá změna si ji na okamžik vyhradí.

<a id="diag.check_timeout"></a>
#### `diag.check_timeout`

**Kontrola nebyla dokončena včas.**

- **Pravděpodobně:** Systém je pomalý nebo některý nástroj neodpovídá.
- **Co dělat:** Spusťte kontroly znovu.

Varování z `hwio doctor` nebo z diagnostické zprávy. Zpráva může uvádět kontrolu, například: Kontrola „`<title>`“ nebyla dokončena včas.

<a id="mcp.consent_timeout"></a>
#### `mcp.consent_timeout`

**Na žádost o povolení nikdo neodpověděl.** Vyhrazeno pro server MCP desktopové aplikace, který zatím není k dispozici.

<a id="category-cancelled"></a>
### Zrušeno (návratový kód 130)

<a id="cancelled"></a>
#### `cancelled`

**Zrušeno uživatelem.**

- **Pravděpodobně:** Operace byla zastavena před dokončením.
- **Co dělat:** V případě potřeby operaci spusťte znovu.

Zobrazí se, když stisknete Ctrl+C nebo **Zrušit**, odpovíte Ne na potvrzení, nebo zavřete zařízení. Varianta „Výstup byl uzavřen.“ znamená, že program, který čte výstup `hwio`, skončil, například `hwio ... --json | head`.

<a id="remote.join_not_allowed"></a>
#### `remote.join_not_allowed`

**Zákazník vám nepovolil připojení.**

- **Pravděpodobně:** Zákazník místo povolení relaci ukončil, nebo neodpověděl do 2 minut.
- **Co dělat:** Požádejte zákazníka, aby konzoli sdílel znovu a po vašem připojení vám ho povolil.

<a id="remote.operation_denied"></a>
#### `remote.operation_denied`

**Zákazník žádost zamítl.**

- **Pravděpodobně:** Zákazník operaci zamítl, nebo neodpověděl do 60 sekund.
- **Co dělat:** Požádejte zákazníka, aby operaci povolil, a zkuste to znovu.

<a id="mcp.consent_denied"></a>
#### `mcp.consent_denied`

**Uživatel tuto akci nepovolil.** Vyhrazeno pro server MCP desktopové aplikace, který zatím není k dispozici.

<a id="category-internal"></a>
### Vnitřní chyby (návratový kód 1)

<a id="internal.unexpected"></a>
#### `internal.unexpected`

**Došlo k neočekávané vnitřní chybě.**

- **Pravděpodobně:** Jde o chybu v aplikaci HARDWARIO Monitor.
- **Co dělat:** Nahlaste ji prosím a přiložte soubor protokolu (viz Podrobnosti).

Vytvořte prosím [diagnostickou zprávu](privacy.md#diagnostická-zpráva) a pošlete ji společnosti HARDWARIO.

<a id="internal.queue_full"></a>
#### `internal.queue_full`

**Vnitřní vyrovnávací paměť je plná.**

- **Pravděpodobně:** Jde o chybu v aplikaci HARDWARIO Monitor nebo je počítač přetížený.
- **Co dělat:** Nahlaste ji prosím a přiložte soubor protokolu (viz Podrobnosti).

Například zařízení posílá řádky konzole rychleji, než je lze zobrazit. Vytvořte prosím [diagnostickou zprávu](privacy.md#diagnostická-zpráva).

<a id="internal.session_limit"></a>
#### `internal.session_limit`

**Je otevřeno příliš mnoho zařízení (nejvýše 8).**

- **Pravděpodobně:** HARDWARIO Monitor pracuje nejvýše s 8 zařízeními současně.
- **Co dělat:** Nejprve zavřete některé zařízení.

<a id="internal.busy"></a>
#### `internal.busy`

**Na tomto zařízení probíhá jiná operace.**

- **Pravděpodobně:** Najednou může probíhat jen jedna operace.
- **Co dělat:** Počkejte na její dokončení nebo ji zrušte.

Například jste spustili flashování, zatímco běžel dávkový soubor konzole. Pokud se tím dávkový soubor přeruší, zpráva zní „Dávka se zastavila po `<done>` z `<total>` příkazů.“

<a id="mcp.too_many_requests"></a>
#### `mcp.too_many_requests`

**Běží příliš mnoho požadavků MCP.**

- **Pravděpodobně:** Server spouští nejvýše 32 volání nástrojů současně.
- **Co dělat:** Počkejte, až běžící volání skončí, a zkuste to znovu.

Server MCP (`hwio mcp`).
<a id="crypto.auth_failed"></a>
#### `crypto.auth_failed`

**Zprávu se nepodařilo ověřit.**

- **Pravděpodobně:** Data byla poškozena nebo zašifrována jiným klíčem.
- **Co dělat:** Zkontrolujte, zda je uložený klíč tohoto zařízení STICKER aktuální, a zkuste to znovu.
