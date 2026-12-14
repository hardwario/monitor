# Aktualizácia firmvéru STICKER

[Dokumentácia](index.md) › Aktualizácia firmvéru STICKER

> K dispozícii od HARDWARIO Monitor 2.1.

STICKER nemá bootloader, preto sa jeho firmvér nedá aktualizovať cez NFC ani cez rádio. HARDWARIO Monitor ho nahrá
cez SEGGER J-Link pripojený ku konektoru SWD zariadenia STICKER. Nahrávanie zachová sériové číslo, kľúče a
konfiguráciu zariadenia STICKER.

Na konfiguráciu zariadenia STICKER (informácie, príkazy, konfigurácia) použite namiesto toho čítačku NFC: pozrite si
[STICKER cez NFC](sticker-nfc.md).

<a id="not-verified"></a>
> **Zatiaľ neoverené na skutočnom zariadení STICKER.** Nahrávanie firmvéru do zariadenia STICKER v HARDWARIO Monitor
> bolo otestované len so simulovaným hardvérom. Na skutočnom zariadení STICKER zatiaľ nie je potvrdený druhý pokus o
> pripojenie, pri ktorom J-Link drží linku resetu („connect under reset“), 60-sekundové okno na prebudenie spiaceho
> zariadenia STICKER ([nižšie](#sleeping-sticker)) ani to, že nahrávanie z HARDWARIO Monitor zachová sériové číslo a
> kľúče (HARDWARIO to potvrdil pre nahrávanie pomocou J-Link Commander).

<a id="what-you-need"></a>
## Čo potrebujete

- SEGGER J-Link a J-Link Software ([Inštalácia](install.md#segger-j-link-software)).
- Kábel ku **10-pinovému konektoru SWD JP1** zariadenia STICKER (rozostup 1,27 mm, pin 1 = VDD).
- **Nabitú batériu** v zariadení STICKER: J-Link berie napájacie napätie zariadenia STICKER z pinu 1, preto musí byť
  STICKER napájaný.

Pred nahrávaním zatvorte ostatné programy, ktoré používajú J-Link (napríklad J-Link Commander): J-Link môže naraz
používať len jeden program.

<a id="flash-in-the-app"></a>
## Nahrávanie v desktopovej aplikácii

1. Na karte **New device** (Nové zariadenie) zvoľte **Connect via** (Pripojiť cez) › **J-Link**, vyberte programátor,
   v časti **Device** zvoľte **STICKER** a stlačte **Connect** (Pripojiť). Karta má stránky **Console** (Konzola) a
   **Flash** (Nahrať FW). Ak **Connect via** neponúka **J-Link**, zapnite ho v **Settings › General › J-Link**
   ([Zapnutie a vypnutie J-Linku](getting-started.md#jlink)).

   Z karty STICKER [čítačky NFC](sticker-nfc.md#sticker-tab) otvorí **Update firmware over J-Link…** (Aktualizovať
   firmvér cez J-Link…) na stránke **Info** (alebo **Update over J-Link…** (Aktualizovať cez J-Link…), keď STICKER
   beží s firmvérom 1.4) novú kartu na **Connect via J-Link** (Pripojiť cez J-Link) s predvoleným **STICKER** a so
   sprievodcom pripojením, ktorého krok **Cable** (Kábel) ukazuje pripojenie zariadenia STICKER.
2. Otvorte stránku **Flash**. Krok 1 má jedinú kartu, **STICKER firmware** (Firmvér STICKER):
   - **STICKER 2.0.0 (recommended)** (STICKER 2.0.0 (odporúčané)) je predvolený: vydaný firmvér z
     [hardwario/sticker-firmware](https://github.com/hardwario/sticker-firmware). Pri prvom použití sa stiahne,
     overí podľa SHA-256 a uloží do vyrovnávacej pamäte.
   - V [režime](getting-started.md#modes) **Expert** ponúka zoznam aj **STICKER debug 2.0.0** (s konzolou cez J-Link)
     a **STICKER provisioning 2.0.0**.
   - **Use your own file…** (Použiť vlastný súbor…) prijme súbor `.hex` alebo súbor `.bin` s jeho počiatočnou adresou
     (predvolene `0x08000000`).

   Karta vždy uvádza **Flashing keeps the serial number, keys and configuration of the STICKER.** (Nahrávanie zachová
   sériové číslo, kľúče a konfiguráciu zariadenia STICKER.) a odkaz **Updating from firmware 1.4? ↗** (Aktualizujete
   z firmvéru 1.4? ↗) vedie na [kontrolný zoznam nižšie](#updating-from-firmware-1-4).
3. Stlačte **Flash** (Nahrať). Priebeh zobrazuje jednotlivé kroky; keď STICKER spí, pozrite si
   [Spiaci STICKER](#sleeping-sticker).
4. Výsledok uvádza napríklad **STICKER flashed with 2.0.0.** (Do zariadenia STICKER bol nahraný firmvér 2.0.0.) a
   **Disconnect the J-Link and reinsert the battery: with the probe attached the STICKER cannot sleep and drains its
   battery.** (Odpojte J-Link a vložte batériu znova: s pripojeným programátorom STICKER nemôže spať a vybíja batériu.)

Nahrávanie vymaže len stránky flash pamäte, do ktorých sa zapisuje nový firmvér. Posledných 16 KiB flash pamäte
(`0x0803C000`–`0x0803FFFF`) obsahuje sériové číslo, tajný kľúč, token na prevzatie, kľúče LoRaWAN a konfiguráciu;
HARDWARIO Monitor ich pri nahrávaní nikdy nezapisuje. Súbor s údajmi v tejto oblasti sa odmietne so správou
"This file would overwrite the STICKER's identity and settings (0x0803C000-0x0803FFFF). Use a STICKER firmware
image." ([`firmware.out_of_range`](troubleshooting.md#firmware.out_of_range)). Pre STICKER nie je k dispozícii voľba
**Erase the whole chip first** (Najprv vymazať celý čip).

Súbor s firmvérom neobsahuje informáciu o verzii, preto HARDWARIO Monitor nerozlíši starší firmvér od novšieho.
Nahrávajte len firmvér určený pre váš STICKER; návrat z 2.0.0 na staršiu verziu nie je podporovaný.

Vydaný (release) firmvér nemá konzolu. Konzolu majú len firmvéry debug a provisioning, na stránke **Console**;
HARDWARIO Monitor tam skryje tajné hodnoty (kľúče a tokeny), ktoré firmvér vypíše.

<a id="sleeping-sticker"></a>
## Spiaci STICKER

STICKER s vydaným firmvérom väčšinu času spí a vtedy J-Linku neodpovedá. Keď prvé pripojenie zlyhá, HARDWARIO Monitor
to skúsi ešte raz, pričom J-Link drží linku resetu. Ak STICKER ani potom neodpovedá, stránka zobrazí:

**The STICKER is asleep. Remove the battery and insert it again — Monitor keeps trying for 60 seconds.**
(STICKER spí. Vyberte batériu a vložte ju znova — Monitor to bude skúšať 60 sekúnd.)

s **Still trying for N s** (Skúša sa ešte N s) a **Cancel** (Zrušiť). Vyberte batériu, vložte ju znova a nahrávanie
sa spustí, len čo STICKER odpovie. Keď 60 sekúnd uplynie bez odpovede, nahrávanie skončí chybou
[`target.connect_failed`](troubleshooting.md#target.connect_failed): skontrolujte kábel a batériu a skúste to znova.

Rovnaký postup pomôže pri zariadení STICKER, ktorého firmvér zamrzol (už nereaguje cez NFC ani cez rádio): nahrajte
firmvér znova. Sériové číslo, kľúče a konfigurácia zostanú zachované.

Po nahratí **odpojte J-Link a vložte batériu znova**. Kým je programátor pripojený, STICKER nemôže spať a vybíja
batériu.

<a id="updating-from-firmware-1-4"></a>
## Aktualizácia z firmvéru 1.4

Firmvér 2.0 mení spôsob konfigurácie zariadenia STICKER. Skôr než aktualizujete STICKER z firmvéru 1.4, prejdite si
tento zoznam:

- [ ] **Aktualizujte aplikáciu HARDWARIO Manager** v telefóne spolu s firmvérom. HARDWARIO Monitor číta a konfiguruje
      STICKER cez NFC len s firmvérom 2.0 alebo novším.
- [ ] **Zachová sa:** sériové číslo, tajný kľúč a identita a kľúče LoRaWAN (DevEUI, AppKey). STICKER netreba znova
      provisionovať.
- [ ] **Vrátia sa na predvolené hodnoty:** nastavenia kontroly rádiového spojenia (link check) a funkcie pinov GP.
      Nastavte ich znova na [stránke Configuration](sticker-nfc.md#configuration-page).
- [ ] **Nastavte znova:** pravidlá alarmov, typy senzorov 1-Wire a kanály histórie (**Recorded values**).
- [ ] **Uložená história sa stratí:** po aktualizácii začína história prázdna. Pred aktualizáciou si prečítajte, čo
      potrebujete.
- [ ] **Staré záznamy NFC:** pamäť NFC obsahuje záznamy, ktoré zapísal firmvér 1.4, vrátane tokenu na prevzatie ako
      obyčajného textu, kým sa nevymažú. Firmvér 2.0 ich sám neodstráni. Vo firmvéri debug ich vymaže príkaz konzoly
      `nfc clear`; HARDWARIO Monitor na to nemá samostatnú funkciu.
- [ ] **Cesta späť neexistuje:** návrat z 2.0.0 na 1.4 nie je podporovaný.

<a id="maintenance"></a>
## Údržba

**Maintenance — STICKER** (Údržba — STICKER) v dolnej časti stránky **Flash** ponúka podľa
[režimu](getting-started.md#modes):

| Akcia | Čo robí | Režim | Najprv sa opýta |
|---|---|---|---|
| **Reset** | Reštartuje STICKER | každý režim | nie |
| **Erase firmware (keeps identity)** (Vymazať firmvér (identita zostane)) | Vymaže firmvér (`0x08000000`–`0x0803BFFF`); sériové číslo, kľúče a konfigurácia zostanú | Advanced, Expert | nie |
| **Erase everything (factory-blank)…** (Vymazať všetko (stav z výroby)…) | Vymaže celý čip | Expert | áno, napísaním slova |

**Erase everything (factory-blank)…** uvedie STICKER do prázdneho stavu z výroby. Vymaže **sériové číslo**, **tajný
kľúč**, **token na prevzatie**, **kľúče LoRaWAN**, **konfiguráciu** a **firmvér**. Znova provisionovať STICKER môže
len HARDWARIO; nedá sa to vrátiť späť. V slovenskej aplikácii vás otázka požiada napísať slovo **vymazať** (v
anglickej aplikácii **erase**, v inom jazyku aplikácie slovo v danom jazyku; otázka ho zobrazí), až potom sa dá
stlačiť **Erase everything** (Vymazať všetko).

STICKER s ochranou proti čítaniu zatiaľ HARDWARIO Monitor odomknúť nevie: odomknutie čipu STM32WL nebolo overené na
skutočných čipoch. Aplikácia neponúka **Unlock** (odomknúť) a príkazový riadok skončí chybou
[`target.unlock_not_available`](troubleshooting.md#target.unlock_not_available). Firmvér 2.0.0 ochranu proti čítaniu
nezapína; ak je váš STICKER napriek tomu chránený, obráťte sa na podporu HARDWARIO.

<a id="command-line"></a>
## Príkazový riadok

To isté v príkazovom riadku pomocou `hwio sticker app` (príkazy pre J-Link; `hwio sticker` bez `app` komunikuje so
zariadením STICKER cez NFC):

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

`--wait-for-wake` prijíma 0 až 300 sekúnd (predvolene 60). Všetky voľby opisuje
[Príkazový riadok](../en/cli.md#sticker-app).

<a id="ai-assistants-mcp"></a>
## AI asistenti (MCP)

AI asistent pripojený cez [MCP](../en/mcp.md) môže nahrať firmvér do zariadenia STICKER cez J-Link (aj pripravený
vydaný firmvér STICKER 2.0.0), resetovať ho a vymazať jeho firmvér so zachovanou identitou, vždy až po vašom súhlase,
rovnako ako pri zariadení CHESTER. Nemôže:

- vymazať celý čip ani ho odomknúť: tieto požiadavky sa odmietnu ešte pred akoukoľvek otázkou;
- čítať posledných 16 KiB flash pamäte, kde má STICKER uložené sériové číslo, kľúče a konfiguráciu;
- vidieť tajné hodnoty v konzole firmvéru debug: sú skryté a príkazy, ktoré nastavujú kľúč, token alebo sériové
  číslo alebo ktoré mažú nastavenia zariadenia STICKER, sa neodošlú.

Podrobnosti nájdete v časti [MCP server](../en/mcp.md#allowing-changes).
