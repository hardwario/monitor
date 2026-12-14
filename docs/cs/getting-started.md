# Začínáme

[Dokumentace](index.md) › Začínáme

HARDWARIO Monitor zobrazuje konzoli a log zařízení HARDWARIO CHESTER a flashuje jejich firmware přes sondu SEGGER
J-Link. Konzole funguje také přes Bluetooth LE ([Bluetooth LE](bluetooth.md)). Server MCP pro asistenty AI je
k dispozici v příkazové řádce (`hwio`, viz [Server MCP](../en/mcp.md)).

Než začnete, nainstalujte aplikaci a SEGGER J-Link Software ([Instalace](install.md)). Bez J-Linku (například jen
přes Bluetooth) J-Link Software nepotřebujete: při prvním spuštění odpovězte na **Budete používat J-Link?** **Ne**
([Zapnutí a vypnutí J-Linku](#jlink)).

## Zařízení

CHESTER má dva MCU, kterým se říká **cíle**:

| Cíl | MCU | Co s ním můžete dělat |
|---|---|---|
| `app` | aplikační MCU (nRF52840) | konzole a log (RTT), flashování, mazání, reset, obnovení (recover) |
| `lte` | LTE MCU (nRF9160 nebo nRF9151) | flashování LTE firmwaru a firmwaru modemu, mazání, reset, obnovení (recover); nemá konzoli |

Připojte J-Link k počítači přes USB a k programovacímu konektoru zařízení CHESTER a napájejte CHESTER z baterií nebo
přes jeho napájecí vstup USB-C.

## Připojení

1. Spusťte **HARDWARIO Monitor**. První karta, **Nové zařízení**, zobrazí **Vyberte zařízení k připojení** se
   sondami J-Link připojenými k tomuto počítači. Seznam se obnovuje každé dvě sekundy. (Když je [J-Link
   vypnutý](#jlink), otevře se v zobrazení [Bluetooth](bluetooth.md).)
2. Vyberte sondu. U sondy, která je už otevřená v jiné kartě, je **Používá se (karta N)**; jejím výběrem se na tu
   kartu přepnete. U sondy, kterou drží jiný program, je **Používá jiný program** a nelze ji vybrat.
3. V části **Zařízení** ponechte **CHESTER** a zvolte cíl: **app** nebo **lte**.
4. Stiskněte **Připojit**.

Lišta zařízení v horní části karty ukazuje sondu, cíl a stav: **Připojování…**, **Připojeno · 3.30 V** (s napětím
cílového zařízení), **Opětovné připojování…** nebo **Odpojeno — důvod**. Tlačítka **Připojit** a **Odpojit**
(<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>D</kbd>) jsou vpravo a klávesou <kbd>F4</kbd> se připojíte znovu.

Pokud se nenajde žádná sonda, stránka ukáže **Nenalezen žádný programátor J-Link** a informaci, zda byl nalezen
J-Link Software. Zkontrolujte kabel USB a v Linuxu pravidlo udev ([Instalace](install.md#přístup-k-j-linku-přes-usb)).
`hwio doctor` zkontroluje všechno.

**Provést mě** na této stránce nebo **Nevíte, jak připojit? Provést mě** pod seznamem programátorů
otevře průvodce připojením: pomůže vybrat programátor, připojit kabel a napájení, zkontroluje připojení a pak kartu
připojí.

### Možnosti připojení

**⋯** (**Pokročilé**) v liště zařízení obsahuje možnosti této sondy. HARDWARIO Monitor si je pamatuje podle sériového
čísla sondy. Projeví se při dalším připojení.

| Možnost | Výchozí | Význam |
|---|---|---|
| **Automatická rychlost** | zapnuto | Rychlost zvolí J-Link. Vypnuto: **Rychlost J-Link (kHz)**, 5 až 50000 |
| **Latence RTT (ms)** | 0 (hodnota zařízení, pro CHESTER 50 ms) | Jak často se čte konzole |
| **Automaticky znovu připojit** | zapnuto | Po přerušení spojení se znovu připojí sám |
| **Reset při připojení** | vypnuto | Při připojení resetovat zařízení |
| **Ukládat konzoli do souboru** | zapnuto | Zapisovat [soubor konzole](console.md#soubory-konzole) |

Sondy bez vlastních možností používají výchozí hodnoty z **Nastavení → J-Link**.

## Karty

Každé zařízení je jedna karta; otevřených jich může být až 8. <kbd>Ctrl</kbd>+<kbd>T</kbd> nebo **+** otevře novou
kartu, <kbd>Ctrl</kbd>+<kbd>W</kbd> ji zavře (stejně jako kliknutí prostředním tlačítkem na kartu),
<kbd>Ctrl</kbd>+<kbd>Tab</kbd> a <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Tab</kbd> mezi kartami přepínají. Pokud v kartě
probíhá operace, zeptá se aplikace před zavřením.

Lišta vlevo přepíná stránky karty: **Konzole** (<kbd>Ctrl</kbd>+<kbd>1</kbd>) a **Nahrát FW**
(<kbd>Ctrl</kbd>+<kbd>2</kbd>). **Nastavení** (<kbd>Ctrl</kbd>+<kbd>,</kbd>) se otevře ve vlastní kartě.

Aplikace se vždy spustí s jednou kartou **Nové zařízení** (**Vyberte zařízení k připojení**); karty z minulého
spuštění se znovu neotevírají.

Současně běží jen jedno okno aplikace. Když ji spustíte znovu, přenese se otevřené okno do popředí.

## Stránky

- [Konzole](console.md): shell a log zařízení, hledání, filtr, historie, dávkové soubory, soubory konzole.
- [Flashování](flashing.md): aplikační a LTE firmware, mazání, obnovení (recover), reset.

## Nastavení

| Oddíl | Co obsahuje |
|---|---|
| **Obecné** | **Režim** (Základní, Pokročilý, Expertní), **J-Link** ([zapnutý nebo vypnutý](#jlink)), **Jazyk** (Podle systému, English, Čeština, Deutsch, Polski, Slovenčina), **Vzhled** (Podle systému, Světlý, Tmavý) |
| **Konzole** | velikost písma, časové značky, zalamování řádků, návrhy příkazů, historie příkazů, soubory konzole a jejich složka |
| **J-Link** | knihovna J-Link (**Automaticky** nebo **Vlastní cesta**) a výchozí možnosti připojení |
| **nRF Util** | program nRF Util (**Automaticky** nebo **Vlastní cesta**), potřebný jen pro firmware modemu LTE |
| **AI asistenti (MCP)** | [server MCP](../en/mcp.md) pro AI asistenty |
| **Expertní** | [server podpory](remote-support.md#settings) |
| **O aplikaci** | verze (s tlačítkem **Kopírovat** pro podporu), [kontrola aktualizací](privacy.md#kontrola-aktualizací), příkaz `hwio` této instalace, licence, odkazy |

Změny se projeví okamžitě.

<a id="modes"></a>
### Režimy

**Režim** určuje, kolik toho Nastavení ukazuje. Při prvním spuštění (a jednou po aktualizaci z verze 2.0.0-rc.3 nebo
starší) se v prvním kroku průvodce nastavením, **Vítejte**, aplikace zeptá **Jak chcete HARDWARIO Monitor používat?**:
klikněte na režim, nebo ho vyberte pomocí <kbd>↑</kbd> / <kbd>↓</kbd>. Předvybraný je **Pokročilý**; pokud jste ve
starší verzi měli zapnutou volbu **Zobrazit odborné akce údržby**, je to **Expertní**. Vybraný režim se uloží, ať krok
opustíte jakkoli: **Další**, **Přeskočit nastavení**, **Zrušit**, **×** nebo <kbd>Esc</kbd>. Změnit ho můžete kdykoli v
**Nastavení › Obecné › Režim**.

| Zobrazeno | Základní | Pokročilý | Expertní |
|---|---|---|---|
| **Obecné**: Režim, Jazyk, Vzhled | ✓ | ✓ | ✓ |
| **Konzole**: velikost písma, časové značky, zalamování řádků, soubory konzole, složka logů | ✓ | ✓ | ✓ |
| **Konzole**: návrhy příkazů, načtení seznamu příkazů, **Pamatovat si příkazy**, **Vymazat historii** | | ✓ | ✓ |
| **J-Link**: Knihovna, Výchozí rychlost, Automaticky znovu připojit | | ✓ | ✓ |
| **J-Link**: Latence RTT, Reset při připojení | | | ✓ |
| **nRF Util**, **AI asistenti (MCP)** | | ✓ | ✓ |
| **Expertní**: Server podpory | | | ✓ |
| **O aplikaci**, v režimech Pokročilý a Expertní i s předběžnými verzemi | ✓ | ✓ | ✓ |
| **Nahrát FW › Údržba**: **Smazat vše…**, **Obnovit (recover)…**, LTE MCU | | | ✓ |

Režim nastavení jen skrývá: skryté nastavení si ponechá svou hodnotu a dál se používá (například vlastní cesta ke
knihovně J-Link v režimu Základní). Když chyba nebo průvodce otevře nastavení, které režim skrývá (**Otevřít
nastavení**), zobrazí se pro tuto návštěvu s poznámkou „Zobrazeno, protože to bylo potřeba.“; režim se nezmění.

<a id="jlink"></a>
### Zapnutí a vypnutí J-Linku

HARDWARIO Monitor funguje i bez J-Linku, například se zařízením CHESTER přes [Bluetooth LE](bluetooth.md) nebo se
STICKERem přes [NFC](sticker-nfc.md). Pak můžete J-Link vypnout a aplikace skryje vše, co ho potřebuje.

**Při prvním spuštění** se krok **Vítejte** průvodce nastavením pod režimy zeptá **Budete používat J-Link?**:

- **Ano — zařízení připojuji programátorem SEGGER J-Link.** (předvybráno): průvodce nastavením pokračuje kroky
  J-Link Software, přístup k USB (Linux), nRF Util a J-Link.
- **Ne — používám jen Bluetooth (nebo NFC).**: průvodce nastavením má jen kroky **Vítejte** a **Hotovo**, kde stojí
  „J-Link je vypnutý. Zapněte ho v Nastavení › Obecné, až ho budete mít.“ Karta **Nové zařízení** se pak otevře v
  zobrazení Bluetooth.

Odpověď se uloží, ať krok **Vítejte** opustíte jakkoli, stejně jako režim. Když je J-Link Software v počítači
nalezen, otázka se nezobrazí: J-Link je pak zapnutý. Po aktualizaci ze starší verze na počítači bez J-Link Software se
aplikace zeptá jednou. **Nápověda › Průvodce nastavením…** se ptá znovu. Když je při pozdějším spuštění J-Link zapnutý a
J-Link Software chybí, průvodce nastavením ukáže **Je potřeba J-Link Software**; jeho odkaz **Nepoužívám J-Link**
J-Link vypne a průvodce zavře.

**Nastavení › Obecné › J-Link**: přepínač **Používat programátor SEGGER J-Link**, ve všech režimech. Když je vypnutý:

- **Vyberte zařízení k připojení** nemá zobrazení J-Link: **Připojit přes** nabízí jen Bluetooth (a NFC) a aplikace
  sondy J-Link nehledá.
- Stránka **Nahrát FW** je skrytá. Karta, která už J-Link používá, si ho ponechá, dokud nevyberete jiné zařízení.
- **Nastavení › J-Link** a **Nastavení › nRF Util** jsou skryté (chyba, která je potřebuje, je pro tuto návštěvu přesto
  otevře, stejně jako nastavení skryté režimem).
- **Nápověda › Připojit zařízení…** a **Nápověda › Nahrát firmware (s průvodcem)…** jsou skryté.
- Při spuštění aplikace J-Link Software nehledá a nikdy neukáže **Je potřeba J-Link Software**.

Zapnutím se vše najednou znovu zobrazí. Když J-Link Software nalezen není, otevře se průvodce nastavením v kroku
**J-Link Software**. Chyba týkající se J-Linku nabízí, když je vypnutý, vedle **Pomozte mi to vyřešit** také
**Zapnout J-Link**.

Když je J-Link vypnutý, aplikace si všimne, že jste nainstalovali J-Link Software nebo připojili J-Link, a jednou za
běh se zeptá v pruhu nad stránkou: „J-Link Software je nainstalovaný. Zapnout podporu J-Linku?“ nebo „Je připojený
programátor J-Link. Zapnout podporu J-Linku?“

- **Zapnout**: zapne přepínač (viz výše).
- **Teď ne**: do příštího spuštění se aplikace nezeptá.
- **Už se neptat**: aplikace se přestane ptát; přepínač v **Nastavení › Obecné** zůstává.

Na Linuxu a ve Windows se počítá i programátor připojený už při spuštění aplikace. Na macOS aplikace J-Link zaznamená,
jen když ho připojíte za jejího běhu.

## Nápověda

**Nápověda** ve spodní části lišty:

- **Klávesové zkratky (F1)**: všechny klávesové zkratky aplikace (také <kbd>Ctrl</kbd>+<kbd>/</kbd>).
- **Průvodce nastavením…**: zkontroluje J-Link Software, přístup k USB (Linux), nRF Util a programátory.
- **Připojit zařízení…**: průvodce připojením (programátor, kabel, napájení, živá kontrola, připojení).
- **Řešit potíže s připojením…**: vyberte problém; průvodce spustí kontroly a provede vás krok za krokem.
- **Nahrát firmware (s průvodcem)…**: nahraje aplikační firmware krok za krokem ([Nahrávání](flashing.md)).

Tyto tři pracují s aktuální kartou zařízení (z karty Nastavení: s naposledy zobrazenou kartou zařízení). Pracují se
zařízením připojeným k tomuto počítači: na kartě [relace podpory](remote-support.md#join-a-session) se neotevřou a
oznámí to.
**Připojit zařízení…** a **Nahrát firmware (s průvodcem)…** jsou skryté, když je [J-Link vypnutý](#jlink).
- **Vytvořit diagnostickou zprávu…**: soubor zip pro podporu HARDWARIO ([Soukromí](privacy.md#diagnostická-zpráva)).
- **Dokumentace ↗**: tyto stránky na GitHubu, pro nainstalovanou verzi aplikace a v jazyce aplikace (anglicky,
  pokud stránka není přeložená).

<a id="guides-and-views"></a>
<a id="průvodci-a-další-zobrazení"></a>
### Průvodci a další zobrazení

Průvodci (průvodce nastavením, průvodce připojením, průvodce řešením potíží, nahrávání s průvodcem a **Aktualizovat
firmware LTE…**), diagnostická zpráva, klávesové zkratky, aktualizace firmwaru J-Linku, **Připojit se k relaci
podpory…** a **Sdílet s podporou…** se otevřou v ploše stránky karty vedle lišty; karty a lišta zůstanou. **×** nebo
<kbd>Esc</kbd> je zavře a vrátí se předchozí stránka. Přepnutí na jinou kartu je zavře také, kromě doby, kdy pracují
(sběr diagnostické zprávy, zápis firmwaru J-Linku).

Během průvodce můžete otevřít další stránky karty, například konzoli: **Průvodce** nahoře v liště (a malý odznak na
kartě zařízení) vrátí průvodce tam, kde byl. Každá karta zařízení může mít vlastního průvodce.
Když je otevřený průvodce připojením, průvodce řešením potíží nebo nahrávání s průvodcem, **Vybrat jiné zařízení** této
karty počká, dokud ho nezavřete: zařízení karty vybírá průvodce. Připojení a odpojení zůstanou dostupné a průvodce je
sleduje.

Průvodce nastavením, dokud je otevřený, zakrývá plochu stránky všech karet. Průvodce, který běží v kartě, pokračuje pod
ním (jeho odznak zůstane) a znovu se ukáže, až se průvodce nastavením zavře. Ostatní průvodci se spustí, až když je
průvodce nastavením zavřený (**Nejprve dokončete nebo zavřete průvodce nastavením.**).

Když něco selže, aplikace ukáže, co se stalo, pravděpodobnou příčinu (**Pravděpodobně:**) a co dělat
(**Co dělat:**). **Podrobnosti** ukážou kód chyby; [Řešení problémů](troubleshooting.md) uvádí všechny kódy.
**Další informace ↗** otevře v prohlížeči popis kódu chyby na této stránce.

## Příkazová řádka

Vše, co aplikace dělá s J-Linkem, je k dispozici také jako příkaz:

```sh
hwio jlink list                       # the connected probes
hwio chester app console              # the console of the application MCU
hwio chester app flash firmware.hex
hwio doctor                           # check the installation
```

Viz [Příkazová řádka](../en/cli.md).

`hwio-monitor --version` vypíše verzi desktopové aplikace a `hwio-monitor --help` její volby; ani jedno neotevře
okno. Ve Windows se text zobrazí v okně příkazového řádku nebo PowerShellu, ze kterého jste ji spustili.
