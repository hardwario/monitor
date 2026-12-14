# Aktualizace firmwaru STICKER

[Dokumentace](index.md) › Aktualizace firmwaru STICKER

> K dispozici od HARDWARIO Monitor 2.1.

STICKER nemá bootloader, proto jeho firmware nelze aktualizovat přes NFC ani přes rádio. HARDWARIO Monitor ho nahrává
přes SEGGER J-Link připojený ke konektoru SWD zařízení STICKER. Nahrání zachová sériové číslo, klíče a konfiguraci
zařízení STICKER.

Ke konfiguraci zařízení STICKER (informace, příkazy, konfigurace) použijte místo toho čtečku NFC: viz
[STICKER přes NFC](sticker-nfc.md).

<a id="not-verified"></a>
> **Zatím neověřeno na skutečném zařízení STICKER.** Nahrávání do zařízení STICKER v HARDWARIO Monitor bylo
> otestováno jen se simulovaným hardwarem. Na skutečném zařízení STICKER zatím nebylo potvrzeno: druhý pokus o
> připojení, při kterém J-Link drží linku resetu („connect under reset“), 60sekundové okno pro probuzení spícího
> zařízení STICKER ([níže](#sleeping-sticker)) a to, že nahrání z HARDWARIO Monitor zachová sériové číslo a klíče
> (HARDWARIO to potvrdil pro nahrávání pomocí J-Link Commanderu).

<a id="what-you-need"></a>
## Co potřebujete

- SEGGER J-Link a J-Link Software ([Instalace](install.md#segger-j-link-software)).
- Kabel k **10pinovému konektoru SWD JP1** zařízení STICKER (rozteč 1,27 mm, pin 1 = VDD).
- **Nabitou baterii** v zařízení STICKER: J-Link bere napájecí napětí zařízení STICKER z pinu 1, takže STICKER musí
  být napájený.

Před nahráváním zavřete ostatní programy, které J-Link používají (například J-Link Commander): J-Link může současně
používat jen jeden program.

<a id="flash-in-the-app"></a>
## Nahrávání v desktopové aplikaci

1. Na kartě **Nové zařízení** zvolte **Připojit přes** › **J-Link**, vyberte programátor, v části **Zařízení** zvolte
   **STICKER** a stiskněte **Připojit**. Karta má stránky **Konzole** a **Nahrát FW**. Pokud **Připojit přes** nemá
   **J-Link**, zapněte ho v **Nastavení › Obecné › J-Link** ([Zapnutí a vypnutí J-Linku](getting-started.md#jlink)).

   Z karty STICKER [čtečky NFC](sticker-nfc.md#sticker-tab) otevře **Aktualizovat firmware přes J-Link…** na stránce
   **Informace** (nebo **Aktualizovat přes J-Link…**, když má STICKER firmware 1.4) novou kartu na **Připojit přes
   J-Link** s předvoleným **STICKER** a s průvodcem připojením, jehož krok **Kabel** ukazuje připojení zařízení
   STICKER.
2. Otevřete stránku **Nahrát FW**. Krok 1 má jedinou kartu **Firmware STICKER**:
   - **STICKER 2.0.0 (doporučeno)** je předvolený: produkční firmware z
     [hardwario/sticker-firmware](https://github.com/hardwario/sticker-firmware). Při prvním použití se stáhne,
     zkontroluje se jeho SHA-256 a uloží se do mezipaměti.
   - V [režimu](getting-started.md#modes) **Expertní** seznam nabízí také **STICKER debug 2.0.0** (s konzolí přes
     J-Link) a **STICKER provisioning 2.0.0**.
   - **Použít vlastní soubor…** přijímá soubor `.hex`, nebo soubor `.bin` s jeho počáteční adresou (výchozí
     `0x08000000`).

   Karta vždy uvádí **Nahrání zachová sériové číslo, klíče a konfiguraci zařízení STICKER.** a odkaz
   **Aktualizujete z firmwaru 1.4? ↗** vede na [kontrolní seznam níže](#updating-from-firmware-1-4).
3. Stiskněte **Nahrát**. Průběh ukazuje jednotlivé kroky; když STICKER spí, viz
   [Spící STICKER](#sleeping-sticker).
4. Výsledek uvádí například **Do zařízení STICKER byl nahrán firmware 2.0.0.** a **Odpojte J-Link a znovu vložte
   baterii: s připojeným programátorem STICKER nemůže usnout a vybíjí baterii.**

Nahrání smaže jen ty stránky paměti flash, do kterých se zapisuje nový firmware. Posledních 16 KiB paměti flash
(`0x0803C000`–`0x0803FFFF`) obsahuje sériové číslo, tajný klíč, token pro převzetí, klíče LoRaWAN a konfiguraci;
HARDWARIO Monitor je při nahrávání nikdy nezapisuje. Soubor s daty v této oblasti se odmítne se zprávou „Tento soubor
by přepsal identitu a nastavení zařízení STICKER (0x0803C000-0x0803FFFF). Použijte obraz firmwaru STICKER.“
([`firmware.out_of_range`](troubleshooting.md#firmware.out_of_range)). Volba **Nejprve smazat celý čip** pro STICKER
není.

Soubor s firmwarem neobsahuje informaci o verzi, proto HARDWARIO Monitor nerozliší starší firmware od novějšího.
Nahrávejte jen firmware, který je určený pro váš STICKER; návrat z 2.0.0 na starší verzi není podporovaný.

Produkční firmware nemá konzoli. Konzoli mají jen ladicí (debug) a provisioning firmware, na stránce **Konzole**;
tam HARDWARIO Monitor skrývá tajné hodnoty (klíče a tokeny), které firmware vypisuje.

<a id="sleeping-sticker"></a>
## Spící STICKER

STICKER s produkčním firmwarem většinu času spí a J-Linku pak neodpovídá. Když první připojení selže, HARDWARIO
Monitor to zkusí ještě jednou, přičemž J-Link drží linku resetu. Pokud STICKER stále neodpovídá, stránka ukáže:

**STICKER spí. Vyjměte baterii a vložte ji znovu — Monitor to bude zkoušet 60 sekund.**

s **Další pokusy ještě N s** a **Zrušit**. Vyjměte baterii, vložte ji znovu a nahrávání začne, jakmile STICKER
odpoví. Když 60 sekund uplyne bez odpovědi, nahrávání skončí chybou
[`target.connect_failed`](troubleshooting.md#target.connect_failed): zkontrolujte kabel a baterii a zkuste to znovu.

Stejný postup pomůže u zařízení STICKER, jehož firmware se zasekl (už nereaguje přes NFC ani přes rádio): nahrajte
ho znovu. Sériové číslo, klíče a konfigurace zůstanou zachované.

Po nahrání **odpojte J-Link a znovu vložte baterii**. Dokud je programátor připojený, STICKER nemůže usnout a vybíjí
baterii.

<a id="updating-from-firmware-1-4"></a>
## Aktualizace z firmwaru 1.4

Firmware 2.0 mění způsob konfigurace zařízení STICKER. Než aktualizujete STICKER z firmwaru 1.4, projděte tento
seznam:

- [ ] **Aktualizujte aplikaci HARDWARIO Manager** v telefonu spolu s firmwarem. HARDWARIO Monitor čte a konfiguruje
      STICKER přes NFC jen s firmwarem 2.0 nebo novějším.
- [ ] **Zachová se:** sériové číslo, tajný klíč a identita a klíče LoRaWAN (DevEUI, AppKey). STICKER není potřeba
      znovu zprovoznit (provisioning).
- [ ] **Vrátí se na výchozí hodnoty:** nastavení kontroly rádiového spojení (link check) a funkce pinů GP. Nastavte je
      znovu na [stránce Konfigurace](sticker-nfc.md#configuration-page).
- [ ] **Nastavte znovu:** pravidla alarmů, typy senzorů 1-Wire a kanály historie (**Zaznamenávané hodnoty**).
- [ ] **Uložená historie se ztratí:** po aktualizaci začíná historie prázdná. Před aktualizací si přečtěte, co
      potřebujete.
- [ ] **Staré záznamy NFC:** paměť NFC stále obsahuje záznamy, které zapsal firmware 1.4, včetně tokenu pro převzetí
      jako prostého textu, dokud se nevymažou. Firmware 2.0 je sám neodstraní. Na ladicím firmwaru je vymaže příkaz
      konzole `nfc clear`; HARDWARIO Monitor pro to nemá samostatnou funkci.
- [ ] **Cesta zpět neexistuje:** návrat z 2.0.0 na 1.4 není podporovaný.

<a id="maintenance"></a>
## Údržba

**Údržba — STICKER** ve spodní části stránky **Nahrát FW** nabízí podle [režimu](getting-started.md#modes):

| Akce | Funkce | Režim | Ptá se předem |
|---|---|---|---|
| **Reset** | Restartuje STICKER | každý režim | ne |
| **Smazat firmware (zachová identitu)** | Smaže firmware (`0x08000000`–`0x0803BFFF`); sériové číslo, klíče a konfigurace zůstanou | Pokročilý, Expertní | ne |
| **Smazat vše (tovární stav)…** | Smaže celý čip | Expertní | ano, s opsáním slova |

**Smazat vše (tovární stav)…** uvede STICKER do továrního (prázdného) stavu. Smaže **sériové číslo**, **tajný
klíč**, **token pro převzetí**, **klíče LoRaWAN**, **konfiguraci** a **firmware**. STICKER pak může znovu zprovoznit
jen HARDWARIO; nelze to vrátit zpět. Dotaz vás požádá o napsání slova **smazat**, než půjde stisknout **Smazat vše**
(v jiném jazyce aplikace je to slovo v tomto jazyce; dotaz ho ukazuje).

STICKER s ochranou proti čtení zatím HARDWARIO Monitor odemknout neumí: odemčení čipu STM32WL nebylo ověřeno na
skutečných čipech. Aplikace **Odemknout** nenabízí a příkazová řádka skončí chybou
[`target.unlock_not_available`](troubleshooting.md#target.unlock_not_available). Firmware 2.0.0 ochranu proti čtení
nezapíná; pokud je váš STICKER přesto chráněný, obraťte se na podporu HARDWARIO.

<a id="command-line"></a>
## Příkazová řádka

Totéž v příkazové řádce pomocí `hwio sticker app` (příkazy přes J-Link; `hwio sticker` bez `app` komunikuje se
zařízením STICKER přes NFC):

```sh
hwio sticker app info                           # chip ID, flash size, read-out protection level
hwio sticker app flash                          # STICKER 2.0.0 release (downloaded, SHA-256 checked)
hwio sticker app flash my-firmware.hex
hwio sticker app flash --wait-for-wake 120      # keep trying up to 120 s while the STICKER sleeps
hwio sticker app reset
hwio sticker app erase                          # firmware only, the identity stays
hwio sticker app erase --all                    # factory-blank; asks and says what is lost
hwio sticker app console                        # debug or provisioning firmware only
```

`--wait-for-wake` přijímá 0 až 300 sekund (výchozí 60). Všechny volby popisuje
[Příkazová řádka](../en/cli.md#sticker-app).

<a id="ai-assistants-mcp"></a>
## AI asistenti (MCP)

AI asistent připojený přes [MCP](../en/mcp.md) může do zařízení STICKER nahrát firmware přes J-Link (také připravený
produkční firmware STICKER 2.0.0), resetovat ho a smazat jeho firmware se zachováním identity, vždy po vašem souhlasu
jako u zařízení CHESTER. Nemůže:

- smazat celý čip ani ho odemknout: tyto požadavky se odmítnou dřív, než se aplikace na cokoli zeptá;
- číst posledních 16 KiB paměti flash, kde má STICKER uložené sériové číslo, klíče a konfiguraci;
- vidět tajné hodnoty v konzoli ladicího firmwaru: jsou skryté a příkazy, které nastavují klíč, token nebo sériové
  číslo nebo mažou nastavení zařízení STICKER, se neodešlou.

Podrobnosti popisuje [Server MCP](../en/mcp.md#allowing-changes) (anglicky).
