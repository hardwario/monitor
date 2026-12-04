# STICKER přes NFC

[Dokumentace](index.md) › STICKER přes NFC

> K dispozici od HARDWARIO Monitor 2.1.

HARDWARIO Monitor konfiguruje HARDWARIO STICKER přes čtečku NFC připojenou k počítači a nabízí přitom funkce mobilní
aplikace HARDWARIO Manager. S firmwarem STICKER 2.0 komunikuje přes jeho schránku NFC (mailbox). Firmware nelze přes
NFC aktualizovat (STICKER pro to nemá bootloader); nahrajte ho přes J-Link: viz
[Aktualizace firmwaru STICKER](sticker-firmware.md).

- **Desktopová aplikace** zobrazuje informace o zařízení, spouští příkazy a upravuje konfiguraci včetně alarmů
  ([V desktopové aplikaci](#desktop-app)). Její stránka **Nástroje** čte historii, pracuje se sloty 1-Wire, klíči
  LoRaWAN a změnami klíčů, používá šablony konfigurace a načítá nebo mění mnoho zařízení STICKER jedno po druhém
  ([Nástroje](#tools), [Šablony STICKER](#templates)).
- **Příkazová řádka** (`hwio sticker`, `hwio nfc`) dělá totéž z terminálu nebo ze skriptu
  ([Příkazová řádka](#command-line)).
- **AI asistenti** mají k dispozici nástroje MCP jen pro čtení ([Server MCP](../en/mcp.md)).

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
neodpojíte (stalo se u ACS ACR1581). U takových čteček se Monitor místo toho zeptá: když aplikace (v liště zařízení
karty a v průběhu běžícího příkazu) zobrazí **Zvedněte STICKER a položte ho zpět.** nebo příkazová řádka vypíše
**Lift the STICKER and place it back.**, na chvíli STICKER zvedněte a položte ho zpět na čtečku. `hwio nfc readers`
ukazuje způsob ve sloupci **FIELD RECOVERY** (`rf-off-on` nebo `ask-user`).

<a id="desktop-app"></a>
## V desktopové aplikaci

<a id="connect-via-nfc"></a>
### Připojení přes NFC

1. Na kartě **Nové zařízení** zvolte **Připojit přes** › **NFC**. **Načíst STICKER** vypíše čtečky NFC připojené
   k tomuto počítači se stavem **Tag přítomen** nebo **Žádný tag**; seznam se obnovuje sám. Jediná čtečka se vybere
   za vás; u čtečky, kterou používá jiná karta, je **Používá se (karta N)**.
2. Položte STICKER na čtečku. Stavový řádek se změní z **Položte STICKER na čtečku.** na **Načítání zařízení
   STICKER…** a STICKER se otevře v kartě.

Bez čtečky stránka ukáže **Žádná čtečka NFC** s tlačítkem **Spustit kontroly**, které otevře diagnostickou zprávu
(kontroluje i službu čipových karet). STICKER položený na čtečku později se otevře ve vlastní kartě; STICKER, který už
kartu má, se vrátí do ní.

<a id="sticker-tab"></a>
### Karta STICKER

Karta se jmenuje podle zařízení STICKER (podle jeho názvu ze [souboru s klíči](#key-file), například
**STICKER · Front door**). Její stránky jsou **Informace**, **Příkazy**, **Konfigurace** a **Nástroje**
(<kbd>Ctrl</kbd>+<kbd>1</kbd> až <kbd>Ctrl</kbd>+<kbd>4</kbd>).

**Lišta zařízení** nahoře ukazuje čtečku a stav zařízení STICKER: **Na čtečce**, **Načítání zařízení STICKER…**,
**Čekání na restart zařízení STICKER (až 2 min)…**, **Zvedněte STICKER a položte ho zpět.**
([proč](#lift-and-replace)), **Není na čtečce — pro pokračování ho položte zpět** nebo **Zastaveno — načtěte STICKER
znovu**. Má dvě tlačítka:

- **Načíst znovu** znovu načte STICKER na čtečce; stránky ukážou nové hodnoty.
- **Vybrat jiné zařízení** vrátí kartu na **Vyberte zařízení**.

Když STICKER ze čtečky zvednete, karta si ponechá načtená data a zobrazí je jen pro čtení. Položte stejný STICKER zpět
a karta ho sama načte znovu, i po zrušeném příkazu. Jiný STICKER položený na čtečku se otevře ve vlastní kartě.

<a id="info-page"></a>
### Informace

- První karta ukazuje **Název**, **Sériové číslo**, **Firmware**, **Verze konfigurace**, **Převzetí** (**Otevřeno pro
  převzetí** nebo **Neotevřeno pro převzetí**), **Baterie** a **Poslední porucha** a stavové příznaky zařízení STICKER
  jako štítky (například **Slabá baterie** nebo **Čas nenastaven**). **Načíst znovu** je načte znovu; **Aktualizovat
  firmware přes J-Link…** otevře [Aktualizaci firmwaru STICKER](sticker-firmware.md) v nové kartě.
- **Rádio** ukazuje stav spojení LoRaWAN a jeho čítače.
- **Senzory** ukazuje hodnoty po stisknutí **Změřit teď**. STICKER přečte všechny senzory a hodnoty také odešle přes
  LoRaWAN.

<a id="commands-page"></a>
### Příkazy

Příkazy jsou ve třech skupinách:

| Skupina | Příkazy |
|---|---|
| **Nástroje** | **Synchronizovat čas**, **Změřit data**, **Připojit k LoRaWAN**, **Bzučák** |
| **Údržba** | **Uložit nastavení**, **Restartovat**, **Vynulovat čítače**, **Kalibrační režim** |
| **Reset** | **Reset zařízení**, **Reset LoRaWAN**, **Tovární reset** |

Každý řádek popisuje, co příkaz dělá. Příkazy skupin **Údržba** a **Reset** se nejprve zeptají a uvedou následek,
například **STICKER se restartuje a ztratí relaci LoRaWAN.** u **Reset LoRaWAN**. Výsledek se zobrazí pod příkazem.
Po příkazu, který STICKER restartuje, stránka čeká asi až dvě minuty, než znovu odpoví (**Čekání na restart zařízení
STICKER (až 2 min)…**, s tlačítkem **Zrušit**). Zavření karty během běžícího příkazu se nejprve zeptá.

<a id="configuration-page"></a>
### Konfigurace

Stránka načte konfiguraci zařízení STICKER při otevření karty; **Načíst ze zařízení** ji načte znovu. Nastavení jsou
v sekcích **LoRaWAN**, **Měření a odesílání**, **Senzory**, **Historie**, **Alarmy** a **Klíče**.

- Změněné nastavení je zvýrazněné a ukazuje hodnotu v zařízení STICKER (**V zařízení: 900 s**). Neplatná hodnota
  ukáže, co je povoleno (například **Zadejte celé číslo od 60 do 86400.**), a zablokuje uložení.
- **Historie** volí **Zaznamenávané hodnoty** (až 24) a odhaduje, jak dlouho je STICKER uchová (**STICKER uchová
  historii asi za ….**).
- **Klíče** ukazuje klíče LoRaWAN maskované; **Zobrazit** klíč na této stránce odhalí a umožní ho upravit.
- Lišta dole ukazuje **Žádné změny** nebo **Změněná nastavení: N** a **Zprávy NFC k zápisu: N**.
  **Vrátit načtené hodnoty** změny zahodí. **Uložit do zařízení** zapíše jen změněná nastavení; STICKER je uloží
  a restartuje se. Před **Uložit do zařízení** se do zařízení STICKER nic neodešle.
- **Exportovat…** uloží konfiguraci načtenou ze zařízení STICKER (ne neuložené změny) do souboru JSON nebo CSV ve
  formátu aplikace HARDWARIO Manager. **Importovat…** načte takový soubor do formuláře (položku tohoto zařízení
  STICKER, nebo jedinou položku souboru); mění jen formulář, proto změny zkontrolujte a stiskněte **Uložit do
  zařízení**. Soubor ze staršího firmwaru se převede a stránka vypíše, co se převedlo.

<a id="alarms"></a>
**Alarmy** vypisuje pravidla alarmů zařízení STICKER (až 16), každé s přepínačem, který ho zapne nebo vypne,
a s tlačítky **Upravit** a **Smazat**. **Přidat alarm** a **Upravit** otevřou v kartě průvodce se třemi kroky:
**Senzor** (vestavěný senzor nebo slot 1-Wire), **Hodnota** (sledovaná měřená hodnota) a **Podmínka** (například
dolní a horní mez a jak dlouho musí hodnota zůstat mimo ně). Jeho poslední tlačítko, **Přidat alarm** nebo **Použít
změny**, mění jen formulář; alarm se zapíše tlačítkem **Uložit do zařízení**. Když je průvodce otevřený, ostatní
stránky karty si lze stále prohlížet. **Smazat** se nejprve zeptá; STICKER si alarm ponechá až do **Uložit do
zařízení**.

<a id="unsaved-changes"></a>
Neuložené změny (i otevřený průvodce alarmem) se neztratí bez upozornění. **Načíst ze zařízení**, **Vrátit načtené
hodnoty**, zavření karty, **Vybrat jiné zařízení** a ukončení HARDWARIO Monitor se nejprve zeptají: **Zahodit** nebo
**Zůstat**. Odchod ze stránky **Konfigurace** se zeptá, jen když byla změněna nastavení. Přepnutí na jinou kartu nebo
do Nastavení změny ponechá a nezeptá se.

<a id="tools"></a>
### Nástroje

Stránka **Nástroje** vypisuje nástroje karty STICKER. **Dávka**, **Historie**, **Sloty 1-Wire**, **Klíče LoRaWAN**
a **Ladicí nástroje** se otevřou jako samostatné stránky s tlačítkem **Zpět**; **Použít šablonu**, **Změnit tajný
klíč** a **Reset výrobcem** otevřou v kartě průvodce. Běžící dávka nebo stahování historie pokračuje, i když přepnete
na jinou stránku nebo kartu.

- **Dávka** pracuje s více zařízeními STICKER, která pokládáte na čtečku jedno po druhém, ve dvou režimech: **Načíst** a
  **Změnit**. Každý STICKER je v seznamu jednou podle sériového čísla (po opětovném položení se jeho řádek obnoví), se
  sloupci **Název**, **Firmware** a **Výsledek**. **Zastavit** dávku ukončí; **Vymazat seznam** seznam vyprázdní (seznam
  pojme nejvýše 1000 zařízení STICKER). Během dávky se zařízení STICKER položená na čtečku neotevírají v kartách.
  - **Načíst** načte každý STICKER: stiskněte **Spustit načítání** a potom pokládejte zařízení STICKER na čtečku.
    STICKER, který není v souboru s klíči, se do seznamu zapíše, ale jeho konfiguraci nelze načíst. **Exportovat vše…**
    uloží konfigurace ze seznamu do souboru JSON nebo CSV.
  - **Změnit** změní vybraná nastavení v každém zařízení STICKER. Začíná prázdným konfiguračním formulářem: vyplňte jen
    to, co se má změnit. Vyplněné nastavení je zaškrtnuté (přepínač nebo volbu vyberete zaškrtnutím); zrušením
    zaškrtnutí nastavení vynecháte. **Vyplnit ze šablony** (se šablonou vybranou vedle) a **Vyplnit ze souboru…**
    (konfigurační soubor JSON nebo CSV) vyplní formulář; nastavení, která nelze měnit v dávce, se vypíšou jako
    vynechaná. Tabulka alarmů je jedno nastavení: **Nahradit všechny alarmy těmi níže (N)** nahradí všechny alarmy
    každého zařízení STICKER uvedenými alarmy, které se přidávají a upravují stejným průvodcem jako na stránce
    **Konfigurace**. Adresy senzorů 1-Wire a typy slotů vybrat nelze; nastavte je pro každý STICKER zvlášť nástrojem
    **Sloty 1-Wire**. Formulář ukazuje **Nastavení ke změně v každém zařízení STICKER: N**; **Spustit** zahájí dávku; po
    **Zastavit** se **Změnit výběr** vrátí k formuláři.

    Potom pokládejte zařízení STICKER na čtečku jedno po druhém a před dalším každé zvedněte. Každý STICKER se nejprve
    načte a zapíší se jen nastavení, která se liší; STICKER je uloží a restartuje se (nástroj na restart nečeká).
    Výsledek ukazuje řádek a barevný signál:
    - **Změněná nastavení: N. STICKER se restartuje.**
    - **Už má tato nastavení.** (nic se nezapsalo). Položením zařízení STICKER znovu zkontrolujete, že nastavení má.
    - **Nepotvrzeno — pro kontrolu ho položte znovu.**
    - Neúspěšný řádek uvede, co se nepovedlo, a **Co dělat: …**, například když STICKER není v souboru s klíči nebo má
      špatný klíč, má firmware 1.4 nebo nepodporovanou verzi konfigurace, nebo odmítne hodnotu. Dávka pokračuje dalším
      zařízením STICKER; zastaví ji jen chyba čtečky.

    Počítadla ukazují **Změněno N · Již nastaveno N · Selhalo N** (nepotvrzený STICKER se počítá jako neúspěšný).
    **Exportovat zprávu…** uloží soubor CSV se sériovým číslem, názvem, výsledkem, názvy změněných nastavení,
    identifikátorem chyby a časem každého zařízení STICKER; nikdy neobsahuje klíče ani hodnoty nastavení.
- **Použít šablonu** zapíše [šablonu](#templates) do zařízení STICKER na čtečce v pěti krocích: **Šablona** (její
  výběr), **Načtení** (konfigurace zařízení STICKER), **Kontrola** (každé nastavení šablony ve sloupcích **V zařízení
  STICKER** a **Šablona**, změněná nastavení jako první), **Zápis** a **Výsledek**. **Zapsat do zařízení STICKER** uloží
  změněná nastavení a STICKER se restartuje; když se nic nemění, není co zapsat. Když STICKER některé nastavení
  odmítne, výsledek ho uvede.
- **Historie** načte historii měření zařízení STICKER: **Načíst historii** (potom **Načíst znovu**) ji načítá po
  stránkách s ukazatelem průběhu; **Zrušit** načítání zastaví a ponechá dosud načtené stránky. Načtení celé historie
  může trvat několik minut; nechte STICKER na čtečce. Stránka ukazuje **Souhrn** (počet záznamů, interval, nejstarší
  a nejnovější záznam, zda byly hodiny synchronizované), graf pro každou zaznamenávanou hodnotu a tabulku od
  nejnovějších záznamů (nejvýše 4000 záznamů). **Exportovat CSV…** ji uloží.
- **Sloty 1-Wire** ukazuje čtyři sloty senzorů 1-Wire: **Načíst sloty** je načte, **Prohledat sběrnici** vypíše
  zařízení 1-Wire připojená k zařízení STICKER. **Do N** přiřadí nalezené zařízení do slotu N (z jiného slotu, ve
  kterém bylo, se odebere), **Vymazat** slot vyprázdní, **Prohodit s N** prohodí dva sousední sloty. **Uložit do
  zařízení** zapíše změněné sloty a STICKER se restartuje; **Vrátit** změny zahodí. Neuložené sloty se neztratí bez
  upozornění: **Zpět**, **Načíst sloty**, zavření karty, **Vybrat jiné zařízení** a ukončení HARDWARIO Monitor se
  nejprve zeptají: **Zahodit** nebo **Zůstat**.
- **Klíče LoRaWAN** načte klíče LoRaWAN zařízení STICKER na čtečce (**Načíst klíče**) a shromažďuje více zařízení
  STICKER v seznamu (nejvýše 100; opětovné načtení zařízení STICKER nahradí jeho položku). Klíče jsou maskované, dokud
  nestisknete **Zobrazit**. **Kopírovat** zkopíruje všechny, **Exportovat…** je uloží do souboru JSON, CSV nebo do
  textového souboru, **Vymazat seznam** seznam vyprázdní. Klíče dávají přístup k provozu LoRaWAN zařízení STICKER:
  exportujte nebo kopírujte je jen proto, abyste je předali svému síťovému serveru
  ([bezpečnost klíčů](#key-file-security)).
- **Změnit tajný klíč** dá zařízení STICKER nový tajný klíč; použijte ho, když současný klíč mohou znát jiní.
- **Reset výrobcem** smaže vše kromě sériového čísla a tokenu výrobce, dá zařízení STICKER nový tajný klíč a restartuje
  ho; použijte ho, když se tajný klíč ztratil nebo STICKER přechází k novému vlastníkovi. Potřebuje token výrobce
  zařízení STICKER v souboru s klíči (`vendor_key`).

  Oba průvodci mají kroky **Úvod**, **Potvrzení**, **Průběh** a **Výsledek**. Nový klíč se zapíše do
  [souboru s klíči](#key-file) **dřív**, než se odešle; pokud soubor nelze zapsat, do zařízení STICKER se nic
  neodešle. Výsledek uvede, který klíč teď platí: nový, starý, nebo to zatím není známo (soubor s klíči pak ponechá
  oba klíče; **Načíst informace o zařízení** STICKER zkontroluje). Během odesílání klíče nelze průvodce zrušit.
- **Ladicí nástroje** jsou v seznamu jen v [režimu](getting-started.md#modes) **Expertní**. **Znovu otevřít převzetí**
  znovu otevře okno pro převzetí zařízení STICKER a **Zapsat kód pro převzetí** zapíše kód pro převzetí (32
  šestnáctkových číslic); obě akce se nejprve zeptají a STICKER se restartuje. **Přímá konzole NFC** (**Otevřít
  konzoli**) zastaví relaci se zařízením STICKER a odesílá surové rámce ISO 15693 (**Rámec k odeslání**,
  **Odeslat**); příkazy pro uzamčení se odmítnou, protože by tag natrvalo nastavily jen pro čtení. **Zavřít konzoli**
  STICKER znovu načte.

<a id="templates"></a>
### Šablony STICKER

Šablona je část konfigurace zařízení STICKER (základy LoRaWAN, intervaly, senzory, historie, alarmy; nikdy klíče),
kterou použijete na další zařízení STICKER. Soubory jsou kompatibilní s aplikací HARDWARIO Manager. Stránka **Šablony
STICKER** je v liště vlevo (i bez zařízení STICKER) a otevírá se stejně jako Nastavení.

- **Složka** ukazuje, kde jsou šablony uložené; **Změnit…** zvolí jinou složku, **Výchozí** se vrátí k výchozí
  (také v **Nastavení › STICKER**).
- **Nová šablona**: zadejte **Název** a zvolte, odkud se vezmou hodnoty: **Ze zařízení STICKER** (načte konfiguraci
  zařízení STICKER otevřené karty), **Z jeho konfiguračního formuláře** (hodnoty ze stránky **Konfigurace** této
  karty, i ty dosud neuložené), **Prázdná**, nebo **Šestnáctkový řetězec** sdílený z aplikace Manager (**Přidat
  z hex**). **Importovat…** přidá soubor šablony; šablona se stejným názvem se po potvrzení nahradí.
- Každá šablona má **Upravit**, **Přejmenovat**, **Exportovat…**, **Kopírovat hex** a **Smazat** (nejprve se zeptá;
  soubor se ze složky smaže).
- **Upravit** otevře šablonu se sekcemi stránky **Konfigurace**. Šablona obsahuje jen hodnoty, které jsou v ní
  nastavené: vymažte číslo, abyste ho vynechali; použití šablony změní jen tato nastavení. Alarmy se přidávají
  a mění stejným průvodcem jako na stránce **Konfigurace**. **Uložit šablonu** ji uloží, **Vrátit** změny zahodí;
  **Zpět** s neuloženými změnami se zeptá: **Zahodit** nebo **Zůstat**.
- Šablona ze staršího firmwaru se převede; stránka vypíše, co se převedlo.

Šablonu do zařízení STICKER zapíšete pomocí **Použít šablonu** na stránce [Nástroje](#tools); do více zařízení
STICKER pomocí **Dávka** v režimu **Změnit** s **Vyplnit ze šablony**.

<a id="unknown-sticker"></a>
### STICKER, který není v souboru s klíči

Bez tajného klíče karta ukáže **STICKER N není v souboru s klíči** s tlačítkem **Vybrat soubor s klíči…** a to, co
lze přečíst bez klíče: **Sériové číslo**, **Firmware**, **Verze konfigurace** a **Převzetí** (s tokenem pro převzetí,
dokud je okno pro převzetí otevřené). Jakmile zvolíte soubor s klíči, který STICKER obsahuje, karta otevře své stránky.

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
- V desktopové aplikaci zvolte soubor v **Nastavení › STICKER** (**Soubor s klíči**, **Procházet…**; zobrazí se
  v každém režimu). Sekce ukazuje **Zařízení v souboru s klíči: N** a řádky, které nemohla použít. HARDWARIO Monitor
  soubor načte znovu, když se na disku změní; **Načíst znovu** to udělá hned.
- V příkazové řádce zadejte soubor volbou `--keys FILE` nebo proměnnou prostředí `HWIO_STICKER_KEYS`.
- Když Monitor mění klíč (**Změnit tajný klíč** nebo **Reset výrobcem** na stránce [Nástroje](#tools),
  `hwio sticker set-key`, `vendor-reset`), zapíše soubor **dřív**, než odešle příkaz: zálohu `FILE.bak`, nový klíč
  do `secret_key` a starý do sloupce `previous_secret_key`. Předchozí klíč se odstraní, jakmile STICKER odpoví
  s novým klíčem. Pokud soubor nelze zapsat, příkaz se neodešle.

<a id="key-file-security"></a>
**Soubor s klíči obsahuje tajné klíče jako prostý text.** Kdokoli, kdo soubor má, může vaše zařízení konfigurovat nebo
resetovat. Uchovávejte ho na šifrovaném disku, neposílejte ho e-mailem a dávejte ho jen lidem, kteří zařízení
spravují. Monitor klíče nikam jinam nezapisuje: do logů, diagnostických zpráv, výstupu `--json` ani do nástrojů MCP.

Stejná opatrnost platí pro soubory z nástroje **Klíče LoRaWAN** (**Exportovat…**, **Kopírovat**): obsahují klíče
LoRaWAN jako prostý text. Šablony a exporty konfigurace klíče neobsahují.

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
řádka nebo aplikace požádá ([proč](#lift-and-replace)).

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
| Tento STICKER má firmware 1.4 … | [Aktualizujte firmware přes J-Link](sticker-firmware.md) (v aplikaci **Aktualizovat přes J-Link…**), nebo použijte aplikaci Manager v Androidu. |
| Firmware zařízení STICKER neodpovídá. | Firmware 2.0 se zasekl: vyjměte baterii, vložte ji znovu a položte STICKER zpět na čtečku. |
| STICKER nebyl zvednut a položen zpět. | Zvedněte STICKER, když o to aplikace nebo příkazová řádka požádá, položte ho zpět a zkuste to znovu. |
| STICKER byl odsunut ze čtečky. | Nechte ho na čtečce. Pokud na ní ležel celou dobu, odpojte čtečku a znovu ji připojte. |
| STICKER příkaz odmítl. | Klíč v souboru s klíči není klíčem zařízení. Zkontrolujte, zda je soubor aktuální. |
| STICKER neodpověděl. | Zkuste to znovu; pokud se to opakuje, zkontrolujte klíč. |
