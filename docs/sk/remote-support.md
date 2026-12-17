# Vzdialená podpora

[Dokumentácia](index.md) › Vzdialená podpora

Podpora HARDWARIO sa môže zo svojej kancelárie pozrieť na konzolu vášho zariadenia, posielať príkazy a, ak to zakaždým
povolíte, nahrať firmvér z katalógu, vymazať, obnoviť alebo resetovať zariadenie. Konzolu zdieľate jedným kliknutím a
podpore prečítate po telefóne 6-miestny kód. Vzdialená podpora funguje so serverom
[HARDWARIO Terminal](https://terminal.hardwario.com/) a je kompatibilná s webovým Terminalom: podpora sa môže pripojiť
z webového Terminalu (len konzola) alebo z HARDWARIO Monitor.

Ďalšie jazyky: [English](../en/remote-support.md) · [Čeština](../cs/remote-support.md) ·
[Deutsch](../de/remote-support.md) · [Polski](../pl/remote-support.md)

<a id="share-your-console"></a>
## Zdieľanie konzoly

1. Pripojte zariadenie (J-Link alebo Bluetooth) a otvorte stránku **Konzola**.
2. Kliknite na **Zdieľať s podporou…** v lište zariadenia v hornej časti karty. Stránka vysvetlí, čo môže podpora robiť. Kliknite na **Začať zdieľanie**.
3. Lišta zobrazí **Zdieľané s podporou — kód 482 913**. Prečítajte kód podpore HARDWARIO. **Kopírovať odkaz**
   skopíruje odkaz s kódom.
4. Keď sa niekto pripojí, HARDWARIO Monitor sa opýta: *K relácii 482 913 sa niekto pripojil. Povoliť mu posielať
   príkazy do zariadenia?* Kliknite na **Povoliť** len vtedy, keď vám podpora HARDWARIO práve povedala, že sa
   pripája. **Ukončiť reláciu** (predvolená voľba) ukončí reláciu pre všetkých. Bez odpovede sa relácia po 2 minútach
   ukončí.
5. Príkazy od podpory sa zobrazujú v konzole a každému z nich predchádza riadok *— Vzdialené: príkaz <príkaz> —*.
6. Ak vás podpora požiada o nahranie firmvéru, vymazanie, obnovenie alebo reset zariadenia, uvidíte, o čo presne žiada,
   napríklad *Podpora žiada o nahranie firmvéru CHESTER Clime v3.2.1 (ID …) do aplikačného jadra.* **Zamietnuť** je
   predvolená voľba; žiadosť bez odpovede sa po 60 sekundách zamietne. Firmvér pochádza len z katalógu HARDWARIO a váš
   HARDWARIO Monitor ho stiahne a overí.
7. Ak vás podpora požiada o aktualizáciu firmvéru LTE, otázka uvádza verziu, ktorú odporúča váš HARDWARIO Monitor:
   *Podpora žiada o aktualizáciu firmvéru LTE na HARDWARIO LTE firmware 1.7.0. Budete musieť prepájať kábel J-Link
   medzi konektormi APP a LTE.* Po kliknutí na **Povoliť** sa otvorí sprievodca
   [aktualizáciou LTE firmvéru](flashing.md#lte-firmware-update) s týmto firmvérom a sám sa spustí: postupujte podľa jeho krokov a prepojte kábel, keď o to požiada.
   Zdieľanie zostáva zapnuté, aj keď sa zariadenie odpojí a znova pripojí, a podpora vidí každý krok aj výsledok.
   Skôr než sa čokoľvek zmení, aktualizáciu potvrdí podpora HARDWARIO; vy iba vidíte, čo sa stane, a riadite sa
   pokynmi na prepojenie kábla (nič neklikáte). Ak kópiu aplikácie nemožno vytvoriť, podpora rozhodne, či pokračovať
   bez nej. Kópia sa na konci vždy zapíše späť. Keď podpora odpovie Nie, uvidíte *Zrušené podporou. Nič sa nezmenilo.* Bez odpovede uvidíte *Podpora neodpovedala. Nič sa nezmenilo.* Ak podpora do 60 sekúnd neodpovie, aktualizácia sa zruší skôr, než sa
   čokoľvek zmení.
8. Keď podpora reláciu opustí (svojím **Opustiť reláciu**, zatvorením karty alebo ukončením HARDWARIO Monitora),
   v konzole sa zobrazí *— Vzdialené: Podpora opustila reláciu. —* a lišta už nehovorí, že podpora môže posielať
   príkazy. Zdieľanie pokračuje; ak sa podpora pripojí znova, budete ju musieť znova povoliť. Operácia, ktorá už beží,
   dobehne. Funguje to s HARDWARIO Monitorom 2.0.0-rc.5 alebo novším na oboch stranách; podpora s webovým Terminalom
   alebo staršou verziou odchádza bez upozornenia.
9. Keď skončíte, kliknite na **Ukončiť zdieľanie**.

Zdieľanie sa skončí aj vtedy, keď zariadenie odpojíte, zatvoríte kartu alebo aplikáciu ukončíte, po 30 minútach bez
aktivity (lišta vás 2 minúty vopred upozorní, **Ponechať zdieľanie** ho predĺži) a najneskôr po 8 hodinách.

<a id="what-support-sees"></a>
## Čo podpora vidí

**Ktokoľvek, kto pozná kód, vidí výstup konzoly** od chvíle, keď sa pripojí, ešte predtým, ako ho povolíte. Kód
prečítajte len podpore HARDWARIO. Príkazy a operácie vždy potrebujú vaše kliknutie: výstup konzoly je viditeľný, ale
bez vášho povolenia nikto zariadenie neovláda.

Relácia prechádza cez server HARDWARIO (`terminal.hardwario.com`) šifrovaným spojením. Príkazy s tajnými argumentmi a
tajné hodnoty, ktoré vypíše zariadenie (napríklad claim token), sa posielajú skryté, rovnako ako v súbore konzoly.

Všetko vzdialené sa zapisuje do súboru konzoly: začiatok a koniec zdieľania, každé pripojenie a vaša odpoveď, každý
vzdialený príkaz a každá žiadosť o operáciu s jej výsledkom. Pozrite si [Súbory konzoly](console.md).

Na dopĺňanie príkazov u podpory posiela váš HARDWARIO Monitor podpore zoznam príkazov zariadenia, ktorý sa naučil, a
keď podpora potrebuje podpríkazy niektorého príkazu, prečíta si jeho nápovedu sám. Tieto dotazy na nápovedu sa vo vašej
konzole nezobrazujú; konzolový súbor zaznamená, koľko ich bolo.

Podpora HARDWARIO môže v relácii používať AI asistenta. Jeho príkazy a žiadosti k vám prídu ako príkazy podpory:
rovnaký riadok *— Remote: command … —*, rovnaká otázka pred každou operáciou, rovnaké záznamy v súbore konzoly. Vaše
možnosti zostávajú rovnaké: povolenie podpory, otázka pred každou operáciou a **Ukončiť zdieľanie**.

<a id="join-a-session"></a>
## Pripojenie k relácii (podpora)

1. Na stránke **Vyberte zariadenie** v karte kliknite na **Pripojiť sa k relácii podpory…**.
2. Napíšte kód, ktorý vám zákazník prečíta (medzery sú povolené), alebo vložte odkaz. Odkaz na iný server, ako je
   nastavený, potrebuje ďalšie potvrdenie.
3. Otvorí sa nová karta s názvom **Relácia 482 913** a potom *CHESTER-M 2159018247 — na diaľku* (alebo *Relácia 482 913
   — web Terminal alebo mobilná aplikácia*, keď zákazník používa web Terminal alebo mobilnú aplikáciu HARDWARIO). Kým vás zákazník nepovolí, lišta zobrazuje *Čaká sa, kým vás
   zákazník povolí…*. Živý výstup sa už môže zobrazovať.
4. Po povolení dostanete históriu konzoly zákazníka a môžete s konzolou pracovať ako zvyčajne: história, vyhľadávanie,
   filter a uloženie zobrazenia.
   So zákazníkom, ktorý používa HARDWARIO Monitor, používajú návrhy a dopĺňanie klávesom Tab zoznam príkazov jeho
   zariadenia.
   Web Terminal a mobilná aplikácia tajné údaje neskrývajú; váš HARDWARIO Monitor ich skryje skôr, než sa dostanú do
   konzoly (napríklad `claim token: <redacted>`, `lrw config appkey <redacted>`), aj v uloženom zobrazení.
   Riadky hexdumpu zo záznamu zariadenia sú predvolene skryté, rovnako ako v miestnej karte (štítok **H**).
5. So zákazníkom, ktorý používa HARDWARIO Monitor, ponúka stránka **Nahrávanie firmvéru** voľby **Požiadať o nahranie**
   (ID firmvéru z katalógu), **Požiadať o vymazanie**, **Požiadať o obnovenie** a **Požiadať o reset** pre aplikačné
   alebo LTE jadro. Každá žiadosť čaká na potvrdenie zákazníka; výsledok hlási Monitor zákazníka. So zákazníkom, ktorý
   používa webový Terminal, je k dispozícii len konzola.
   Výsledok uvádza operáciu a čas, napríklad *Zariadenie zákazníka resetované (14:02).*, a zapíše sa aj ako riadok do
   konzoly. Úspech zmizne, keď opustíte stránku **Nahrávanie firmvéru** alebo požiadate o ďalšiu operáciu; chyba zostane,
   kým ju nezatvoríte (×).
6. Keď je vybrané **Jadro LTE modemu**, voľba **Požiadať o aktualizáciu firmvéru LTE** požiada o riadenú aktualizáciu
   LTE na verziu, ktorú odporúča HARDWARIO Monitor zákazníka (bez ID firmvéru). Zákazník prepája kábel J-Link medzi
   konektormi APP a LTE; vy vidíte každý krok (napríklad *čaká sa na J-Link na konektore LTE*) a výsledok. Ak
   aktualizácia skončí bez zapísania aplikácie späť, výsledok je `remote.application_not_restored`.
   Pred vymazaním aplikácie sa vás karta opýta: *Aplikácia v zákazníkovom zariadení CHESTER bude vymazaná. …
   Pokračovať?* (**Pokračovať** · **Zrušiť**); ak kópiu aplikácie nemožno vytvoriť, opýta sa *Aplikáciu sa nepodarilo
   skopírovať. Pokračovať bez kópie?*. Nie alebo žiadna odpoveď do 60 sekúnd aktualizáciu zruší skôr, než sa čokoľvek
   zmení. Kópia sa zapíše späť automaticky. Po vašom Nie karta ukáže *Aktualizáciu firmvéru LTE ste zrušili (14:02). Nič sa nezmenilo.* Zákazník so starším HARDWARIO Monitorom odpovedá na tieto otázky sám.

Sprievodca pripojením, sprievodca riešením problémov a nahrávanie so sprievodcom pracujú so zariadením pripojeným k
vášmu vlastnému počítaču: na karte relácie podpory sa neotvoria (*Tento sprievodca funguje len so zariadením pripojeným
k tomuto počítaču, nie v relácii podpory.*) a relácia pokračuje.

Reláciu opustíte tlačidlom **Opustiť reláciu** na lište zariadenia (alebo klávesmi Ctrl+Shift+D). Karta zostane
otvorená aj s konzolou, takže ju môžete stále uložiť; v konzole je riadok *— opustili ste reláciu —*. **Pripojiť sa
znova** sa pripojí k rovnakému kódu a zákazník vás musí znova povoliť. Kým beží operácia, o ktorú ste požiadali,
tlačidlo čaká, kým skončí. Zákazník s HARDWARIO Monitorom 2.0.0-rc.5 alebo novším uvidí, že ste odišli (aj keď
zatvoríte kartu alebo ukončíte aplikáciu), a príkazy poslané potom sa k zariadeniu nedostanú, kým vás zákazník znova
nepovolí.

**AI asistent.** Keď je zapnuté **Nastavenia › AI asistenti (MCP) › AI klienti smú používať relácie vzdialenej
podpory**, môže AI klient, napríklad Claude Code, pracovať vo vzdialenej karte, keď mu to pre reláciu povolíte: číta
konzolu so skrytými tajnými hodnotami, posiela príkazy a žiada o nahratie firmvéru z katalógu, aktualizáciu LTE alebo
reset rovnako ako vy. Zákazník vidí jeho príkazy ako vaše. Banner ukazuje *Aktívny AI klient: Claude Code*
s tlačidlom **Zastaviť AI**; operácia, o ktorú AI klient požiadal, je na stránke **Nahrať** označená *AI:* s tlačidlom
**Prestať čakať**. Pozrite si [MCP server](../en/mcp.md#remote-support-sessions) (po anglicky).

Keď zákazník ukončí zdieľanie, HARDWARIO Monitor to nie vždy rozpozná: server to neoznamuje. Po 30 minútach bez
akejkoľvek aktivity to lišta oznámi a ponúkne **Zatvoriť kartu**. Kým ju nezatvoríte, karta zostane otvorená, takže
konzolu môžete stále uložiť.

Podpora a zákazník môžu používať rôzne verzie HARDWARIO Monitor. Novšia verzia funguje so staršou aj s webovým
Terminalom: čo druhá strana nepodporuje, sa neponúka, a chyby prídu do staršej verzie ako chyba, ktorú pozná.

<a id="command-line"></a>
## Príkazový riadok

```
hwio remote host                          # share the J-Link console; prints the code and the link
hwio remote host --ble -a F1:22:33:44:55:66
hwio remote join 482913                   # interactive console
hwio remote join 482913 --command "info show"
hwio remote join 482913 --flash 0123456789abcdef0123456789abcdef
hwio remote join 482913 --reset --target lte
hwio remote join 482913 --lte-update      # riadená aktualizácia LTE (zákazník prepája kábel)
```

`hwio remote host` sa pred povolením pripojenia alebo operácie opýta v termináli. Bez terminálu na stdin sa pripojenie
nikdy nepovolí. Pozrite si [Príkazový riadok](../en/cli.md#remote-support-hwio-remote).

V termináli sa `hwio remote join --lte-update` pýta na otázky aktualizácie LTE s `[y/N]`.

<a id="settings"></a>
## Nastavenia

**Nastavenia** › **Expertné** › **Server podpory** (v [režime](getting-started.md#modes) Expertný) zmení server
(napríklad na testovací server). Prijímajú sa len adresy `https`. Pre `https://terminal.hardwario.com` nechajte pole
prázdne.
