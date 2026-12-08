# STICKER cez NFC

[Dokumentácia](index.md) › STICKER cez NFC

> K dispozícii od HARDWARIO Monitor 2.1.

HARDWARIO Monitor konfiguruje HARDWARIO STICKER cez čítačku NFC pripojenú k počítaču a ponúka pritom funkcie mobilnej
aplikácie HARDWARIO Manager. S firmvérom STICKER 2.0 komunikuje cez jeho schránku NFC (mailbox). Firmvér sa cez NFC
nedá aktualizovať (STICKER na to nemá bootloader); nahrajte ho cez J-Link: pozrite si
[Aktualizácia firmvéru STICKER](sticker-firmware.md).

- **Desktopová aplikácia** zobrazuje informácie o zariadení, spúšťa príkazy a upravuje konfiguráciu vrátane alarmov
  ([V desktopovej aplikácii](#desktop-app)). Jej stránka **Tools** (Nástroje) číta históriu, spravuje sloty 1-Wire,
  kľúče LoRaWAN a zmeny kľúčov, používa šablóny konfigurácie a číta alebo mení viacero zariadení STICKER jedno po
  druhom
  ([Nástroje](#tools), [Šablóny STICKER](#templates)).
- **Saved STICKERs** (Uložené zariadenia STICKER) uchováva zariadenia STICKER, ktoré Monitor prečítal, a ich tajné
  kľúče, chránené na tomto počítači; súbory CSV vo formáte aplikácie HARDWARIO Manager ich importujú a exportujú
  ([Uložené zariadenia STICKER](#saved-stickers)).
- **Príkazový riadok** (`hwio sticker`, `hwio nfc`) robí to isté z terminálu alebo zo skriptu
  ([Príkazový riadok](#command-line)).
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

  Balík HARDWARIO Monitor pre Debian ich nainštaluje za vás. Ak `hwio doctor` hlási **NFC reader access** (Prístup k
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
and place it back.** (Zdvihnite STICKER a položte ho späť.), na chvíľu STICKER zdvihnite a položte ho späť na
čítačku. `hwio nfc readers` ukazuje spôsob v stĺpci **FIELD RECOVERY** (`rf-off-on` alebo `ask-user`).

<a id="desktop-app"></a>
## V desktopovej aplikácii

<a id="connect-via-nfc"></a>
### Pripojenie cez NFC

1. Na karte **New device** (Nové zariadenie) zvoľte **Connect via** (Pripojiť cez) › **NFC**. **Read a STICKER**
   (Prečítať STICKER) zobrazuje čítačky NFC pripojené k tomuto počítaču s označením **Tag present** (Tag je na
   čítačke) alebo **No tag** (Žiadny tag); zoznam sa obnovuje sám. Jediná čítačka sa vyberie automaticky; čítačka,
   ktorú používa iná karta, má označenie **In use (tab N)** (Používa sa (karta N)).
2. Položte STICKER na čítačku. Stavový riadok sa zmení z **Place the STICKER on the reader.** (Položte STICKER na
   čítačku.) na **Reading STICKER…** (Číta sa STICKER…) a STICKER sa otvorí v karte.

Bez čítačky stránka zobrazí **No NFC reader** (Žiadna čítačka NFC) s tlačidlom **Run checks** (Spustiť kontroly),
ktoré otvorí diagnostickú správu (tá skontroluje aj službu čipových kariet). STICKER, ktorý položíte na čítačku
neskôr, sa otvorí vo vlastnej karte; STICKER, ktorý už kartu má, sa vráti do tejto karty.

<a id="sticker-tab"></a>
### Karta STICKER

Karta sa volá podľa zariadenia STICKER (jeho názov v [uložených zariadeniach STICKER](#saved-stickers), napríklad
**STICKER · Front door**). Jej stránky sú **Info** (Informácie), **Commands** (Príkazy), **Configuration** (Konfigurácia) a **Tools**
(Nástroje) (<kbd>Ctrl</kbd>+<kbd>1</kbd> až <kbd>Ctrl</kbd>+<kbd>4</kbd>).

**Lišta zariadenia** v hornej časti zobrazuje čítačku a stav zariadenia STICKER: **On the reader** (Na čítačke),
**Reading STICKER…** (Číta sa STICKER…), **Waiting for the STICKER to restart (up to 2 min)…** (Čaká sa na reštart
zariadenia STICKER (najviac 2 min)…), **Lift the STICKER and place it back.** ([prečo](#lift-and-replace)), **Not on
the reader — place it back to continue** (Nie je na čítačke — položte ho späť a pokračujte) alebo **Stopped — read
the STICKER again** (Zastavené — prečítajte STICKER znova). Má dve tlačidlá:

- **Read again** (Prečítať znova) znova prečíta STICKER na čítačke; stránky zobrazia nové hodnoty.
- **Choose another device** (Vybrať iné zariadenie) vráti kartu na **Choose a device** (Vyberte zariadenie).

Keď STICKER z čítačky zdvihnete, karta si ponechá prečítané údaje a zobrazí ich len na čítanie. Položte rovnaký
STICKER späť a karta ho sama prečíta znova, aj po zrušenom príkaze. Iný STICKER položený na čítačku sa otvorí vo
vlastnej karte.

<a id="info-page"></a>
### Informácie

- Prvá karta zobrazuje **Name** (Názov), **Serial number** (Sériové číslo), **Firmware** (Firmvér), **Configuration
  version** (Verzia konfigurácie), **Claim** (Prevzatie; **Open for claiming** (Otvorené na prevzatie) alebo **Not
  open for claiming** (Nie je otvorené na prevzatie)), **Battery** (Batéria) a **Last fault** (Posledná chyba) a
  stavové príznaky zariadenia STICKER ako štítky (napríklad **Low battery** (Slabá batéria) alebo **Time not set**
  (Čas nie je nastavený)). **Read again** ju prečíta znova; **Update firmware over J-Link…** (Aktualizovať firmvér
  cez J-Link…) otvorí [Aktualizáciu firmvéru STICKER](sticker-firmware.md) v novej karte; **Show in Saved STICKERs**
  (Zobraziť na stránke Uložené zariadenia STICKER) otvorí jeho riadok na stránke
  [Uložené zariadenia STICKER](#saved-stickers).
- **Radio** (Rádio) zobrazuje stav spojenia LoRaWAN a jeho počítadlá.
- **Sensors** (Senzory) zobrazuje hodnoty po **Measure now** (Zmerať teraz). STICKER prečíta všetky senzory a hodnoty
  zároveň odošle cez LoRaWAN.

<a id="commands-page"></a>
### Príkazy

Príkazy sú v troch skupinách:

| Skupina | Príkazy |
|---|---|
| **Tools** (Nástroje) | **Sync time** (Synchronizovať čas), **Sample data** (Odobrať vzorku), **LoRaWAN join** (Pripojiť k LoRaWAN), **Buzzer** (Bzučiak) |
| **Maintenance** (Údržba) | **Save settings** (Uložiť nastavenia), **Reboot** (Reštartovať), **Reset counters** (Vynulovať počítadlá), **Calibration mode** (Kalibračný režim) |
| **Reset** | **Device reset** (Reset zariadenia), **LoRaWAN reset** (Reset LoRaWAN), **Factory reset** (Obnovenie výrobných nastavení) |

Každý riadok uvádza, čo príkaz robí. Príkazy skupín **Maintenance** a **Reset** sa najprv opýtajú a uvedú následok,
napríklad **The STICKER restarts and loses its LoRaWAN session.** (STICKER sa reštartuje a stratí reláciu LoRaWAN.)
pri **LoRaWAN reset**. Výsledok sa zobrazí pod príkazom. Po príkaze, ktorý STICKER reštartuje, stránka čaká asi dve
minúty, kým znova odpovie (**Waiting for the STICKER to restart (up to 2 min)…**, s tlačidlom **Cancel**). Kým príkaz
beží, zatvorenie karty sa najprv opýta.

<a id="configuration-page"></a>
### Konfigurácia

Stránka prečíta konfiguráciu zariadenia STICKER, keď sa karta otvorí; **Read from device** (Prečítať zo zariadenia)
ju prečíta znova. Nastavenia sú v sekciách **LoRaWAN**, **Measurement & reporting** (Meranie a odosielanie),
**Sensors** (Senzory), **History** (História), **Alarms** (Alarmy) a **Keys** (Kľúče).

- Zmenené nastavenie je zvýraznené a zobrazuje hodnotu v zariadení STICKER (**On the device: 900 s**, V zariadení:
  900 s). Neplatná hodnota ukáže, čo je povolené (napríklad **Enter a whole number from 60 to 86400.**, Zadajte celé
  číslo od 60 do 86400.), a zablokuje uloženie.
- **History** vyberá **Recorded values** (Zaznamenávané hodnoty; najviac 24) a odhaduje, ako dlho ich STICKER
  uchová (**The STICKER keeps about … of history.**, STICKER uchová históriu asi za ….).
- **Keys** zobrazuje kľúče LoRaWAN zamaskované; **Show** (Zobraziť) kľúč na tejto stránke odkryje a umožní ho upraviť.
- Lišta v dolnej časti zobrazuje **No changes** (Žiadne zmeny) alebo **Changed settings: N** (Zmenené nastavenia: N)
  a **NFC messages to write: N** (Správy NFC na zápis: N). **Revert to read values** (Vrátiť prečítané hodnoty) zmeny
  zahodí. **Save to device** (Uložiť do zariadenia) zapíše len zmenené nastavenia; STICKER ich uloží a reštartuje sa.
  Pred **Save to device** sa do zariadenia STICKER nič neodošle.
- **Export…** (Exportovať…) uloží konfiguráciu prečítanú zo zariadenia STICKER (nie neuložené zmeny) do súboru JSON
  alebo CSV vo formáte aplikácie HARDWARIO Manager. **Import…** (Importovať…) načíta taký súbor do formulára (položku
  tohto zariadenia STICKER alebo jedinú položku súboru); mení len formulár, preto zmeny skontrolujte a stlačte **Save
  to device**. Súbor zo staršieho firmvéru sa prevedie a stránka uvedie, čo sa previedlo.

<a id="alarms"></a>
**Alarms** zobrazuje pravidlá alarmov zariadenia STICKER (najviac 16), každé s prepínačom, ktorý ho zapína alebo
vypína, a tlačidlami **Edit** (Upraviť) a **Delete** (Odstrániť). **Add alarm** (Pridať alarm) a **Edit** otvoria v
karte sprievodcu s tromi krokmi: **Sensor** (Senzor) – vstavaný senzor alebo slot 1-Wire, **Value** (Hodnota) –
meraná veličina, ktorá sa sleduje, a **Condition** (Podmienka) – napríklad dolná a horná hranica a ako dlho musí
hodnota zostať mimo nich. Jeho posledné tlačidlo, **Add alarm** alebo **Apply changes** (Použiť zmeny), zmení len
formulár; alarm sa zapíše tlačidlom **Save to device**. Kým je sprievodca otvorený, ostatné stránky karty si môžete
naďalej prezerať. **Delete** sa najprv opýta; STICKER si alarm ponechá do **Save to device**.

<a id="unsaved-changes"></a>
Neuložené zmeny (aj otvorený sprievodca alarmom) sa nestratia potichu. **Read from device**, **Revert to read
values**, zatvorenie karty, **Choose another device** a ukončenie HARDWARIO Monitor sa najprv opýtajú **Discard**
(Zahodiť) alebo **Stay** (Zostať). Odchod zo stránky **Configuration** sa opýta len vtedy, keď sa zmenili nastavenia.
Prepnutie na inú kartu alebo do nastavení (Settings) zmeny ponechá a nepýta sa.

<a id="tools"></a>
### Nástroje

Stránka **Tools** (Nástroje) zobrazuje nástroje karty STICKER. **Batch** (Dávka), **History** (História), **1-Wire
slots** (Sloty 1-Wire), **LoRaWAN keys** (Kľúče LoRaWAN) a **Debug tools** (Ladiace nástroje) sa otvoria ako
samostatné stránky s tlačidlom **Back** (Späť); **Apply template** (Použiť šablónu), **Change secret key** (Zmeniť
tajný kľúč) a **Vendor reset** (Reset výrobcu) otvoria v karte sprievodcu. Bežiaca dávka alebo sťahovanie histórie
pokračuje, aj keď prepnete na inú stránku alebo kartu.

- **Batch** pracuje s viacerými zariadeniami STICKER, ktoré pokladáte na čítačku jedno po druhom, v dvoch režimoch:
  **Read** (Prečítať) a **Change** (Zmeniť). Každý STICKER je v zozname raz podľa sériového čísla (keď ho položíte
  znova, jeho riadok sa obnoví), so stĺpcami **Name** (Názov), **Firmware** (Firmvér) a **Result** (Výsledok). **Stop**
  (Zastaviť) dávku ukončí; **Clear list** (Vymazať zoznam) zoznam vyprázdni (zoznam obsahuje najviac 1000 zariadení
  STICKER). Kým dávka beží, zariadenia STICKER položené na čítačku neotvárajú karty.
  - **Read** prečíta každý STICKER: stlačte **Start reading** (Začať čítať) a potom pokladajte zariadenia STICKER na
    čítačku. Každý prečítaný STICKER sa pridá do [uložených zariadení STICKER](#saved-stickers). STICKER bez uloženého
    kľúča sa v zozname zobrazí, ale jeho konfigurácia sa nedá prečítať. **Export all…** (Exportovať všetko…) uloží
    konfigurácie zo zoznamu do súboru JSON alebo CSV (nikdy nie kľúče).
  - **Change** zmení vybrané nastavenia v každom zariadení STICKER. Začína prázdnym konfiguračným formulárom: vyplňte
    len to, čo sa má zmeniť. Vyplnené nastavenie je začiarknuté (prepínač alebo voľbu vyberiete začiarknutím); zrušením
    začiarknutia nastavenie vynecháte. **Fill from template** (Vyplniť zo šablóny; so šablónou vybranou vedľa) a **Fill
    from file…** (Vyplniť zo súboru…; konfiguračný súbor JSON alebo CSV) vyplnia formulár; nastavenia, ktoré nie je
    možné meniť v dávke, sa uvedú ako vynechané. Tabuľka alarmov je jedno nastavenie: **Replace all alarms with the ones
    below (N)** (Nahradiť všetky alarmy tými nižšie) nahradí všetky alarmy každého zariadenia STICKER uvedenými
    alarmami, ktoré sa pridávajú a upravujú rovnakým sprievodcom ako na stránke **Configuration**. Adresy senzorov
    1-Wire a typy slotov sa vybrať nedajú; nastavte ich pre každý STICKER zvlášť nástrojom **1-Wire slots**. DevEUI,
    JoinEUI, DevAddr a štyri kľúče LoRaWAN patria k jednému zariadeniu STICKER, preto vo formulári tiež nie sú: **Fill
    from template** a **Fill from file…** ich vynechajú a uvedú (**Not taken over, they belong to one STICKER: …**,
    Nepoužité, patria iba k jednému zariadeniu STICKER: …); zmeňte ich pre každý STICKER zvlášť na stránke
    **Configuration**. Formulár zobrazuje **Settings to change on every STICKER: N** (Nastavenia na zmenu v každom zariadení STICKER); **Start**
    (Spustiť) dávku spustí; po **Stop** sa **Change the selection** (Zmeniť výber) vráti k formuláru.

    Potom pokladajte zariadenia STICKER na čítačku jedno po druhom a každé pred ďalším zdvihnite. Každý STICKER sa
    najprv prečíta a zapíšu sa len nastavenia, ktoré sa líšia; STICKER ich uloží a reštartuje sa (nástroj na reštart
    nečaká). Výsledok zobrazí riadok a farebný signál:
    - **Settings changed: N. The STICKER restarts.** (Zmenené nastavenia: N. STICKER sa reštartuje.)
    - **Already has these settings.** (Už má tieto nastavenia; nič sa nezapísalo). Opätovným položením zariadenia
      STICKER skontrolujete, že nastavenia má.
    - **Not confirmed — place it again to check.** (Nepotvrdené — na kontrolu ho položte znova.)
    - Neúspešný riadok uvedie, čo zlyhalo, a **What to do: …** (Čo robiť: …), napríklad keď kľúč zariadenia STICKER nie
      je uložený alebo je zlý, keď STICKER má firmvér 1.4 alebo nepodporovanú verziu konfigurácie, alebo odmietne hodnotu. Dávka
      pokračuje ďalším zariadením STICKER; zastaví ju len chyba čítačky.

    Počítadlá zobrazujú **Changed N · Already set N · Failed N** (Zmenené · Už nastavené · Zlyhalo; nepotvrdený STICKER
    sa počíta ako neúspešný). Keď je zapnutý **Batch sound** (Zvuk dávky; **Settings › STICKER**, Nastavenia ›
    STICKER, predvolene vypnutý), každý výsledok zahrá aj krátky zvuk, jeden keď je STICKER hotový (zmenený alebo už
    nastavený) a iný keď zlyhal, takže sa nemusíte pozerať na obrazovku. Každý výsledok sa zaznamená v
    [uložených zariadeniach STICKER](#saved-stickers) (posledný výsledok zariadenia STICKER a jeho záznam zmien).
    **Export report…** (Exportovať správu…) uloží súbor CSV so sériovým číslom, názvom,
    výsledkom, názvami zmenených nastavení, identifikátorom chyby a časom každého zariadenia STICKER; nikdy neobsahuje
    kľúče ani hodnoty nastavení.
- **Apply template** zapíše [šablónu](#templates) do zariadenia STICKER na čítačke v piatich krokoch: **Template**
  (Šablóna; jej výber), **Read** (Čítanie; konfigurácie zariadenia STICKER), **Review** (Kontrola; každé nastavenie
  šablóny **On the STICKER** (V zariadení STICKER) a v **Template** (Šablóna), zmenené ako prvé), **Write** (Zápis) a
  **Result** (Výsledok). **Write to the STICKER** (Zapísať do zariadenia STICKER) uloží zmenené nastavenia a STICKER
  sa reštartuje; keď sa nič nemení, nie je čo zapísať. Keď STICKER niektoré nastavenie odmietne, výsledok ho uvedie.
- **History** prečíta históriu meraní zariadenia STICKER: **Read history** (Prečítať históriu; neskôr **Read again**
  (Prečítať znova)) ju číta po stránkach a zobrazuje priebeh; **Cancel** (Zrušiť) čítanie zastaví a ponechá doteraz
  prečítané stránky. Prečítanie celej histórie môže trvať niekoľko minút; nechajte STICKER na čítačke. Stránka
  zobrazí **Summary** (Súhrn; záznamy, interval, najstarší a najnovší záznam, či boli hodiny synchronizované), graf
  pre každú zaznamenávanú hodnotu a tabuľku, najnovšie záznamy ako prvé (najviac 4000 záznamov). **Export CSV…**
  (Exportovať CSV…) ju uloží.
- **1-Wire slots** zobrazuje štyri sloty senzorov 1-Wire: **Read slots** (Prečítať sloty) ich prečíta, **Scan the
  bus** (Prehľadať zbernicu) vypíše zariadenia 1-Wire pripojené k zariadeniu STICKER. **To N** (Do N) priradí
  nájdené zariadenie do slotu N (z iného slotu, v ktorom bolo, sa odstráni), **Clear** (Vymazať) slot vyprázdni,
  **Swap with N** (Vymeniť s N) vymení dva susedné sloty. **Save to device** (Uložiť do zariadenia) zapíše zmenené
  sloty a STICKER sa reštartuje; **Revert** (Vrátiť) zmeny zahodí. Neuložené sloty sa nestratia potichu: **Back**,
  **Read slots**, zatvorenie karty, **Choose another device** a ukončenie HARDWARIO Monitor sa najprv opýtajú
  **Discard** (Zahodiť) alebo **Stay** (Zostať).
- **LoRaWAN keys** prečíta kľúče LoRaWAN zariadenia STICKER na čítačke (**Read keys**, Prečítať kľúče) a zbiera
  viacero zariadení STICKER do zoznamu (najviac 100; opätovné prečítanie zariadenia STICKER nahradí jeho položku).
  Kľúče sú zamaskované, kým nestlačíte **Show** (Zobraziť). **Copy** (Kopírovať) skopíruje všetky, **Export…**
  (Exportovať…) ich uloží do súboru JSON, CSV alebo textového súboru, **Clear list** (Vymazať zoznam) zoznam
  vyprázdni. Kľúče dávajú prístup k prevádzke LoRaWAN zariadení STICKER: exportujte ich alebo kopírujte len vtedy,
  keď ich odovzdávate svojmu sieťovému serveru ([bezpečnosť kľúčov](#key-file-security)).
- **Change secret key** dá zariadeniu STICKER nový tajný kľúč; použite ho, keď súčasný kľúč môžu poznať iní.
- **Vendor reset** vymaže všetko okrem sériového čísla a tokenu výrobcu, dá zariadeniu STICKER nový tajný kľúč a
  reštartuje ho; použite ho, keď sa tajný kľúč stratil alebo STICKER prechádza k novému vlastníkovi. Potrebuje kľúč
  výrobcu zariadenia STICKER v [uložených zariadeniach STICKER](#saved-stickers).

  Oba sprievodcovia majú kroky **About** (Úvod), **Confirm** (Potvrdenie), **Progress** (Priebeh) a **Result**
  (Výsledok). Nový kľúč sa uloží do [uložených zariadení STICKER](#saved-stickers) **skôr**, než sa odošle; ak sa
  nedá uložiť, do zariadenia STICKER sa nič neodošle. Výsledok uvedie, ktorý kľúč teraz platí: nový, starý alebo
  zatiaľ neznámy (uložené zariadenia STICKER potom ponechajú oba kľúče a zobrazia **Key change not finished** (Zmena
  kľúča nedokončená); **Read device info** (Prečítať informácie o zariadení) STICKER skontroluje). Kým sa kľúč
  odosiela, sprievodcu nemožno zrušiť. Po zmene kľúča [kľúče znova exportujte](#backup).
- **Debug tools** sa zobrazujú len v [režime](getting-started.md#modes) **Expert** (Expertný). **Re-arm claim**
  (Znova otvoriť prevzatie) znova otvorí okno na prevzatie zariadenia STICKER a **Write claim code** (Zapísať kód
  na prevzatie) zapíše kód na prevzatie (32 šestnástkových číslic); oba sa najprv opýtajú a STICKER sa reštartuje.
  **Raw NFC console** (Priama konzola NFC; **Open console**, Otvoriť konzolu) zastaví reláciu so zariadením STICKER a odosiela
  surové rámce ISO 15693 (**Frame to send**, Rámec na odoslanie; **Send**, Odoslať); príkazy na uzamknutie sa
  odmietnu, pretože tag natrvalo prepnú len na čítanie. **Close console** (Zavrieť konzolu) STICKER prečíta znova.

<a id="templates"></a>
### Šablóny STICKER

Šablóna je časť konfigurácie zariadenia STICKER (základy LoRaWAN, intervaly, senzory, história, alarmy; nikdy nie
kľúče), ktorú použijete na ďalšie zariadenia STICKER. Súbory sú kompatibilné s aplikáciou HARDWARIO Manager. Stránka
**STICKER templates** (Šablóny STICKER) je v lište vľavo (aj bez zariadenia STICKER) a otvára sa ako nastavenia
(Settings).

- **Folder** (Priečinok) zobrazuje, kde sú šablóny uložené; **Change…** (Zmeniť…) vyberie iný priečinok, **Default**
  (Predvolený) sa vráti k predvolenému (aj v **Settings › STICKER**, Nastavenia › STICKER).
- **New template** (Nová šablóna): zadajte **Name** (Názov) a zvoľte, odkiaľ sa vezmú hodnoty: **From the STICKER**
  (Zo zariadenia STICKER; prečíta konfiguráciu zariadenia STICKER z otvorenej karty), **From its configuration form**
  (Z jeho konfiguračného formulára; hodnoty stránky **Configuration** tejto karty, aj tie, ktoré ešte nie sú
  uložené), **Empty** (Prázdna) alebo **Hex string** (Hex reťazec) zdieľaný z aplikácie Manager (**Add from hex**,
  Pridať z hex reťazca). **Import…** (Importovať…) pridá súbor so šablónou; šablóna s rovnakým názvom sa po vašom
  potvrdení nahradí.
- Každá šablóna má **Edit** (Upraviť), **Rename** (Premenovať), **Export…** (Exportovať…), **Copy hex** (Kopírovať
  hex) a **Delete** (Odstrániť; najprv sa opýta; súbor sa z priečinka odstráni).
- **Edit** otvorí šablónu so sekciami stránky **Configuration**. Šablóna obsahuje len hodnoty, ktoré sú v nej
  nastavené: vyprázdnením čísla ho vynecháte; použitie šablóny zmení len tieto nastavenia. Alarmy sa pridávajú a menia
  rovnakým sprievodcom ako na stránke **Configuration**. **Save template** (Uložiť šablónu) ju uloží, **Revert**
  (Vrátiť) zmeny zahodí; **Back** (Späť) s neuloženými zmenami sa opýta **Discard** alebo **Stay**.
- Šablóna zo staršieho firmvéru sa prevedie; stránka uvedie, čo sa previedlo.

Na zápis šablóny do zariadenia STICKER použite **Apply template** na stránke [Nástroje](#tools); pre viacero
zariadení STICKER použite **Batch** v režime **Change** s **Fill from template**.

<a id="unknown-sticker"></a>
### STICKER bez uloženého kľúča

Bez tajného kľúča zobrazí karta **No key of STICKER N is saved** (Kľúč zariadenia STICKER N nie je uložený) a to, čo sa
dá prečítať bez kľúča: **Serial number**, **Firmware**, **Configuration version** a **Claim** (s tokenom na prevzatie,
kým je otvorené okno na prevzatie). **Add its key…** (Pridať jeho kľúč…) otvorí
[Uložené zariadenia STICKER](#saved-stickers) s vyplneným sériovým číslom; môžete tiež importovať súbor, ktorý tento
STICKER obsahuje. Potom **Read again** otvorí stránky karty.

<a id="saved-stickers"></a>
<a id="key-file"></a>
## Uložené zariadenia STICKER

Všetko okrem sériového čísla a verzie firmvéru je šifrované tajným kľúčom zariadenia. HARDWARIO Monitor uchováva
zariadenia STICKER, ktoré prečítal alebo ktoré ste pridali, spolu s ich kľúčmi vo vlastnej databáze na tomto
počítači. Stránka **Saved STICKERs** (Uložené zariadenia STICKER) je v lište vľavo (aj bez zariadenia STICKER), vedľa
**STICKER templates** (Šablóny STICKER).

- Tabuľka zobrazuje **Name** (Názov), **Serial number** (Sériové číslo), **Tags** (Štítky), **Firmware** (Firmvér),
  **Last seen** (Naposledy videné) a **Key** (Kľúč): **Key saved** (Kľúč uložený), **No key** (Bez kľúča) alebo
  **Key change not finished** (Zmena kľúča nedokončená). Hľadajte podľa názvu, sériového čísla alebo štítku;
  kliknutím na záhlavie stĺpca zoradíte.
- Každý STICKER prečítaný v aplikácii, v príkazovom riadku alebo AI asistentom sa pridá, aj bez kľúča, aby ste ho
  mohli nájsť a jeho kľúč doplniť neskôr.
- **Add…** (Pridať…) uloží STICKER: jeho sériové číslo, názov, štítky a tajný kľúč (32 šestnástkových číslic),
  voliteľne kľúč výrobcu. Kľúče sa ukladajú zašifrované a už sa nikdy nezobrazia; dajú sa len nahradiť.
- **Rename** (Premenovať), **Tags** (Štítky) a **Delete…** (Odstrániť…) menia vybrané zariadenia STICKER. Odstránenie
  sa najprv opýta: odstránia sa aj kľúče a bez kľúča sa STICKER nedá konfigurovať cez NFC. Ak ich môžete
  potrebovať, najprv ich exportujte.
- **Change log** (Záznam zmien) uvádza, čo Monitor prečítal z vybraného zariadenia STICKER alebo doň zapísal:
  firmvér a nastavenia, ktoré sa zmenili, nikdy nie kľúče. **Settings › STICKER › Change log** (Nastavenia ›
  STICKER › Záznam zmien) určuje, ako dlho sa položky uchovávajú (**30 days** (30 dní), **60 days** (60 dní), **90
  days** (90 dní) alebo **Off (no age limit)** (Vypnuté (bez obmedzenia veku)); najviac 200 položiek na jeden
  STICKER).

**Settings › STICKER** (Nastavenia › STICKER) zobrazuje, koľko zariadení STICKER je uložených a koľko z nich má kľúč
(**Open** (Otvoriť) otvorí stránku), ako sú kľúče chránené a posledný export s kľúčmi.

<a id="key-protection"></a>
### Ako sú kľúče chránené

Kľúče v databáze sú zašifrované jedným hlavným kľúčom. Monitor uchováva hlavný kľúč v **systémovej kľúčenke**
(Správca poverení vo Windows, Kľúčenka v macOS, služba Secret Service linuxového desktopu, napríklad GNOME Keyring
alebo KWallet). Ak pri vytváraní databázy nie je k dispozícii žiadna kľúčenka, uchová hlavný kľúč v súbore s kľúčom v
priečinku údajov Monitora, ktorý môže čítať len váš používateľský účet; nastavenia a `hwio doctor` potom uvádzajú
**less protected** (slabšia ochrana). **Protect with the system keychain** (Chrániť systémovou kľúčenkou) v
**Settings › STICKER** ho presunie do kľúčenky, len čo je nejaká k dispozícii.

Kľúče sa dajú použiť len tam, kde sa dá prečítať hlavný kľúč: vo vašej desktopovej relácii na tomto počítači. V
relácii SSH alebo v inom používateľskom účte nemusí byť kľúčenka dostupná; Monitor potom hlási **The saved STICKER
keys cannot be unlocked.** (Uložené kľúče zariadení STICKER nemožno odomknúť.) a naďalej číta to, čo kľúč nepotrebuje.
Nový počítač, preinštalovaný systém alebo odstránená položka kľúčenky urobia uložené kľúče nečitateľnými: potom vám
zostane len váš export ([záloha](#backup)).

<a id="import-export"></a>
### Import a export

**Import…** (Importovať…) načíta súbor CSV vo formáte aplikácie HARDWARIO Manager, napríklad jej export alebo súbor s
kľúčmi, ktorý ste používali predtým:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (desiatkovo) je povinný; `name`, `secret_key`, `vendor_key` (každý 32 šestnástkových číslic; povolené sú
  `0x`, medzery, `:` a `-`) a `tags` (oddelené `;`) sú nepovinné. Ostatné stĺpce sa ignorujú.
- Skôr než sa čokoľvek zmení, import ukáže, čo by urobil: **New: N · Updated: N · Unchanged: N · Skipped: N** (Nové ·
  Aktualizované · Bez zmeny · Preskočené), riadky, ktoré nemôže použiť, a prečo, a uložené zariadenia STICKER, pre
  ktoré má súbor iný kľúč. Pre ne zvoľte raz pre celý import: **Keep the saved keys** (Ponechať uložené kľúče;
  predvolené) alebo **Use the file's keys** (Použiť kľúče zo súboru; nahradený kľúč sa uchová ako predchádzajúci
  kľúč). Názov alebo kľúč, ktorý v súbore chýba, nikdy neodstráni uložený; štítky sa pridajú.
- **Export…** (Exportovať…) zapíše súbor CSV `saved-stickers-<date>.csv`, ktorý aplikácia Manager dokáže importovať:
  **Without keys** (Bez kľúčov; predvolené) alebo **With keys** (S kľúčmi), **Vendor keys** (Kľúče výrobcu; vypnuté)
  a **Tags** (Štítky; zapnuté), všetkých uložených zariadení STICKER alebo len vybraných.

Keď sa HARDWARIO Monitor 2.1 spustí prvýkrát a v staršej verzii bol vybraný súbor s kľúčmi, raz tento súbor importuje
do prázdnej databázy a oznámi to. Samotný súbor sa nezmení; môžete ho odstrániť, keď máte export s kľúčmi na
bezpečnom mieste.

<a id="backup"></a>
### Záloha

Databáza je jediná kópia kľúčov na tomto počítači. Uchovávajte si kópiu: **Export…** so začiarknutým **With keys** a
**Vendor keys** a so všetkými uloženými zariadeniami STICKER. Nastavenia a `hwio doctor` vám pripomenú, keď sa od
posledného takého exportu pridali alebo zmenili kľúče. Na obnovenie importujte súbor na novom počítači.

<a id="key-file-security"></a>
**Export s kľúčmi obsahuje tajné kľúče v nešifrovanej podobe.** Ktokoľvek, kto má súbor, môže vaše zariadenia
konfigurovať alebo resetovať. Uchovávajte ho na šifrovanom disku, neposielajte ho e-mailom a dávajte ho len ľuďom,
ktorí zariadenia spravujú. Monitor kľúče nikam inam nezapisuje: do logov, diagnostických správ, záznamu zmien,
výstupu `--json` ani do nástrojov MCP.

Rovnaká opatrnosť platí pre súbory z nástroja **LoRaWAN keys** (Kľúče LoRaWAN; **Export…** (Exportovať…),
**Copy** (Kopírovať)): obsahujú kľúče LoRaWAN v nešifrovanej podobe. Šablóny a exporty konfigurácie z aplikácie kľúče
vynechávajú. Na príkazovom riadku `hwio sticker config get` kľúče LoRaWAN skryje, ak nepridáte `--with-keys`;
`--out FILE` ich zapíše do exportu konfigurácie, aby ho `hwio sticker config set --from FILE` mohol znova použiť. Taký
súbor chráňte rovnako ako kľúče.

<a id="command-line"></a>
## Príkazový riadok

```sh
hwio sticker db import ~/stickers.csv                    # once: the keys into Saved STICKERs
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info                                        # status, battery, alarms
hwio sticker config get
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save
hwio sticker history
hwio sticker command sample
hwio sticker batch change application.interval_report=900 --report report.csv
hwio sticker db list                                     # the saved STICKERs, never keys
hwio sticker db export backup.csv --with-keys --vendor-keys
```

Príkazový riadok používa tie isté [uložené zariadenia STICKER](#saved-stickers) ako aplikácia. Kľúče sa nikdy
nezadávajú ako argumenty (zostali by v histórii shellu): `hwio sticker db add SERIAL --secret-key-file FILE` načíta
kľúč zo súboru alebo, s `-`, zo štandardného vstupu.

Nastavenia sa volajú `<section>.<name>` ako vo firmvéri STICKER (`hwio sticker config get` ich vypíše). Bez `--save`
zostanú zmeny pripravené do ďalšieho reštartu; `--save` ich uloží a STICKER sa reštartuje. Monitor čaká, kým znova
odpovie (najviac asi dve minúty); nechajte STICKER na čítačke, alebo ho zdvihnite a položte späť, keď o to príkazový
riadok alebo aplikácia požiada ([prečo](#lift-and-replace)).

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
| This STICKER runs firmware 1.4 … | [Aktualizujte firmvér cez J-Link](sticker-firmware.md) (v aplikácii **Update over J-Link…** (Aktualizovať cez J-Link…)) alebo použite aplikáciu Manager v Androide. |
| The STICKER firmware does not answer. | Firmvér 2.0 zamrzol: vyberte batériu, vložte ju znova a položte STICKER späť na čítačku. |
| The STICKER was not lifted and placed back. | Zdvihnite STICKER, keď o to aplikácia alebo príkazový riadok požiada, položte ho späť a skúste to znova. |
| The STICKER was moved away from the reader. | Nechajte ho na čítačke. Ak bol na nej celý čas, odpojte čítačku a znova ju pripojte. |
| The STICKER rejected the command. | Uložený kľúč nie je kľúčom zariadenia. Skontrolujte kľúč na stránke [Uložené zariadenia STICKER](#saved-stickers). |
| The STICKER did not answer. | Skúste to znova; ak sa to opakuje, skontrolujte kľúč. |
| There is no key for this STICKER. | Pridajte jeho kľúč na stránke [Uložené zariadenia STICKER](#saved-stickers) alebo importujte súbor, ktorý ho obsahuje. |
| The database of saved STICKERs cannot be opened. | Spustite `hwio doctor` (**Saved STICKERs**). Obnovte údaje z posledného [exportu s kľúčmi](#backup). |
| The saved STICKER keys cannot be unlocked. | Spustite Monitor vo svojej desktopovej relácii; alebo znova importujte exportované kľúče ([ako sú kľúče chránené](#key-protection)). |
