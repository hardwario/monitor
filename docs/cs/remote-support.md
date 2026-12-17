# Vzdálená podpora

[Dokumentace](index.md) › Vzdálená podpora

Podpora HARDWARIO se může ze své kanceláře podívat na konzoli vašeho zařízení, posílat příkazy a, pokud to pokaždé
povolíte, nahrát firmware z katalogu, zařízení smazat, obnovit (recover) nebo resetovat. Konzoli sdílíte jedním
kliknutím a podpoře do telefonu přečtete šestimístný kód. Vzdálená podpora pracuje se serverem
[HARDWARIO Terminal](https://terminal.hardwario.com/) a je kompatibilní s webovým Terminalem: podpora se může připojit
z webového Terminalu (jen konzole) nebo z aplikace HARDWARIO Monitor.

Další jazyky: [English](../en/remote-support.md) · [Deutsch](../de/remote-support.md) ·
[Slovenčina](../sk/remote-support.md) · [Polski](../pl/remote-support.md)

<a id="share-your-console"></a>
## Sdílení konzole

1. Připojte zařízení (J-Link nebo Bluetooth) a otevřete stránku **Konzole**.
2. Klikněte na **Sdílet s podporou…** v liště zařízení nahoře na kartě. Stránka vysvětlí, co podpora může dělat. Klikněte na **Zahájit sdílení**.
3. Banner ukáže **Sdíleno s podporou — kód 482 913**. Přečtěte kód podpoře HARDWARIO. **Kopírovat odkaz** zkopíruje
   odkaz s kódem.
4. Když se někdo připojí, HARDWARIO Monitor se zeptá: *K relaci 482 913 se někdo připojil. Povolit mu posílat příkazy
   do zařízení?* Klikněte na **Povolit** jen tehdy, když vám podpora HARDWARIO právě řekla, že se připojuje.
   **Ukončit relaci** (výchozí volba) ukončí relaci pro všechny. Bez odpovědi relace skončí po 2 minutách.
5. Příkazy od podpory se v konzoli zobrazí a každému z nich předchází řádek *— Vzdáleně: příkaz <příkaz> —*.
6. Pokud podpora požádá o nahrání firmwaru, smazání, obnovení (recover) nebo reset zařízení, uvidíte, o co přesně
   žádá, například *Podpora žádá o nahrání firmwaru CHESTER Clime v3.2.1 (ID …) do aplikačního jádra.* Výchozí volba je
   **Zamítnout**; žádost bez odpovědi se po 60 sekundách zamítne. Firmware pochází jen z katalogu HARDWARIO a stáhne
   a ověří ho váš HARDWARIO Monitor.
7. Pokud podpora požádá o aktualizaci firmwaru LTE, otázka uvádí verzi, kterou doporučuje váš HARDWARIO Monitor:
   *Podpora žádá o aktualizaci firmwaru LTE na HARDWARIO LTE firmware 1.7.0. Budete muset přepojovat kabel J-Link mezi
   konektory APP a LTE.* Po kliknutí na **Povolit** se otevře průvodce [aktualizací firmwaru
   LTE](flashing.md#lte-firmware-update) s tímto firmwarem a sám se spustí: postupujte podle jeho kroků a přepojte kabel, když o to požádá. Sdílení zůstává
   zapnuté, i když se zařízení odpojí a znovu připojí, a podpora vidí každý krok i výsledek.
   Než se cokoli změní, aktualizaci potvrdí podpora HARDWARIO; vy jen vidíte, co se stane, a řídíte se pokyny k
   přepojení kabelu (nic neklikáte). Pokud kopii aplikace nelze vytvořit, rozhodne podpora, zda pokračovat bez ní.
   Kopie se na konci vždy zapíše zpět. Když podpora odpoví Ne, uvidíte *Zrušeno podporou. Nic se nezměnilo.* Bez odpovědi uvidíte *Podpora neodpověděla. Nic se nezměnilo.* Když podpora do 60 sekund neodpoví, aktualizace se zruší dřív, než se cokoli
   změní.
8. Když podpora relaci opustí (svým **Opustit relaci**, zavřením karty nebo ukončením HARDWARIO Monitoru), v konzoli
   se objeví *— Vzdáleně: Podpora opustila relaci. —* a banner už neříká, že podpora může posílat příkazy. Sdílení
   pokračuje; pokud se podpora připojí znovu, budete ji muset znovu povolit. Operace, která už běží, doběhne. Funguje
   to s HARDWARIO Monitorem 2.0.0-rc.5 nebo novějším na obou stranách; podpora s webovým Terminalem nebo starší verzí
   odchází bez upozornění.
9. Až budete hotovi, klikněte na **Ukončit sdílení**.

Sdílení skončí také tehdy, když zařízení odpojíte, zavřete kartu nebo aplikaci ukončíte, po 30 minutách bez aktivity
(banner vás 2 minuty předem upozorní, **Ponechat sdílení** ho prodlouží) a nejpozději po 8 hodinách.

<a id="what-support-sees"></a>
## Co podpora vidí

**Kdokoli, kdo zná kód, vidí výstup konzole** od okamžiku, kdy se připojí, ještě předtím, než mu to povolíte. Kód
čtěte jen podpoře HARDWARIO. Příkazy a operace vždy potřebují vaše kliknutí: výstup konzole je vidět, ale bez vašeho
svolení nikdo zařízení ovládat nemůže.

Relace prochází serverem HARDWARIO (`terminal.hardwario.com`) přes šifrované spojení. Příkazy s tajnými argumenty
a tajné hodnoty, které zařízení vypíše (například claim token), se posílají skryté, stejně jako v souboru konzole.

Vše vzdálené se zapisuje do souboru konzole: začátek a konec sdílení, každé připojení a vaše odpověď, každý vzdálený
příkaz a každá žádost o operaci s jejím výsledkem. Viz [Soubory konzole](console.md#soubory-konzole).

Pro doplňování příkazů u podpory posílá váš HARDWARIO Monitor podpoře seznam příkazů zařízení, který se naučil, a když
podpora potřebuje podpříkazy některého příkazu, přečte si jeho nápovědu sám. Tyto dotazy na nápovědu se ve vaší konzoli
nezobrazují; konzolový soubor zaznamená, kolik jich bylo.

Podpora HARDWARIO může v relaci používat AI asistenta. Jeho příkazy a žádosti k vám dorazí jako příkazy podpory:
stejný řádek *— Remote: command … —*, stejná otázka před každou operací, stejné záznamy v souboru konzole. Vaše
možnosti zůstávají stejné: povolení podpory, otázka před každou operací a **Ukončit sdílení**.

<a id="join-a-session"></a>
## Připojení k relaci (podpora)

1. Na stránce **Vyberte zařízení** karty klikněte na **Připojit se k relaci podpory…**.
2. Napište kód, který vám zákazník přečte (mezery jsou povolené), nebo vložte odkaz. Odkaz na jiný server, než je
   nastavený, vyžaduje další potvrzení.
3. Otevře se nová karta s názvem **Relace 482 913** a potom *CHESTER-M 2159018247 — vzdáleně* (nebo *Relace 482 913 —
   web Terminal nebo mobilní aplikace*, když zákazník používá web Terminal nebo mobilní aplikaci HARDWARIO). Dokud vám to zákazník nepovolí, banner ukazuje *Čeká se, až vám
   to zákazník povolí…*. Živý výstup se může zobrazovat už teď.
4. Po povolení dostanete historii konzole zákazníka a můžete v konzoli pracovat jako obvykle: historie, hledání, filtr
   a uložení výpisu.
   Se zákazníkem, který používá HARDWARIO Monitor, používají návrhy a doplňování klávesou Tab seznam příkazů jeho
   zařízení.
   Web Terminal a mobilní aplikace tajné údaje neskrývají; váš HARDWARIO Monitor je skryje dřív, než se dostanou do
   konzole (například `claim token: <redacted>`, `lrw config appkey <redacted>`), i v uloženém výpisu.
   Řádky hexdumpu z logu zařízení jsou ve výchozím stavu skryté, stejně jako v místní kartě (štítek **H**).
5. Se zákazníkem, který používá HARDWARIO Monitor, nabízí stránka **Nahrát FW** volby **Požádat o nahrání** (ID
   firmwaru z katalogu), **Požádat o smazání**, **Požádat o obnovení** a **Požádat o reset** pro aplikační nebo LTE
   jádro. Každá žádost čeká na potvrzení zákazníka; výsledek hlásí Monitor zákazníka. Se zákazníkem, který používá
   webový Terminal, je k dispozici jen konzole.
   Výsledek uvádí operaci a čas, například *Zařízení zákazníka resetováno (14:02).*, a zapíše se i jako řádek do
   konzole. Úspěch zmizí, když opustíte stránku **Nahrát FW** nebo požádáte o další operaci; chyba zůstane, dokud ji
   nezavřete (×).
6. Když je vybráno **Jádro LTE modemu**, volba **Požádat o aktualizaci firmwaru LTE** požádá o řízenou aktualizaci LTE
   na verzi, kterou doporučuje HARDWARIO Monitor zákazníka (bez ID firmwaru). Zákazník přepojuje kabel J-Link mezi
   konektory APP a LTE; vy vidíte každý krok (například *čeká se na J-Link na konektoru LTE*) a výsledek. Pokud
   aktualizace skončí bez zapsání aplikace zpět, výsledek je `remote.application_not_restored`.
   Před smazáním aplikace se vás karta zeptá: *Aplikace v zákazníkově zařízení CHESTER bude smazána. … Pokračovat?*
   (**Pokračovat** · **Zrušit**); pokud kopii aplikace nelze vytvořit, zeptá se *Aplikaci se nepodařilo zkopírovat.
   Pokračovat bez kopie?*. Ne, nebo žádná odpověď do 60 sekund, aktualizaci zruší dřív, než se cokoli změní. Kopie se
   zapíše zpět automaticky. Po vašem Ne karta ukáže *Aktualizaci firmwaru LTE jste zrušili (14:02). Nic se nezměnilo.* Zákazník se starším HARDWARIO Monitorem na tyto otázky odpovídá sám.

Průvodce připojením, průvodce řešením potíží a nahrávání s průvodcem pracují se zařízením připojeným k vašemu vlastnímu
počítači: na kartě relace podpory se neotevřou (*Tento průvodce funguje jen se zařízením připojeným k tomuto počítači,
ne v relaci podpory.*) a relace pokračuje.

Relaci opustíte tlačítkem **Opustit relaci** na liště zařízení (nebo klávesami Ctrl+Shift+D). Karta zůstane otevřená
i s konzolí, takže ji můžete ještě uložit; v konzoli je řádek *— opustili jste relaci —*. **Připojit se znovu** se
připojí ke stejnému kódu a zákazník vás musí znovu povolit. Dokud běží operace, o kterou jste požádali, tlačítko čeká,
až skončí. Zákazník s HARDWARIO Monitorem 2.0.0-rc.5 nebo novějším uvidí, že jste odešli (i když zavřete kartu nebo
aplikaci ukončíte), a příkazy poslané potom se k zařízení nedostanou, dokud vás zákazník znovu nepovolí.

**AI asistent.** Když je zapnuté **Nastavení › AI asistenti (MCP) › AI klienti smí používat relace vzdálené
podpory**, může AI klient, například Claude Code, pracovat ve vzdálené kartě, jakmile mu to pro relaci povolíte: čte
konzoli se skrytými tajnými hodnotami, posílá příkazy a žádá o nahrání firmwaru z katalogu, aktualizaci LTE nebo
reset stejně jako vy. Zákazník vidí jeho příkazy jako vaše. Banner ukazuje *Aktivní AI klient: Claude Code*
s tlačítkem **Zastavit AI**; operace, o kterou AI klient požádal, je na stránce **Nahrát** označená *AI:* s tlačítkem
**Přestat čekat**. Viz [Server MCP](../en/mcp.md#remote-support-sessions) (anglicky).

Když zákazník ukončí sdílení, HARDWARIO Monitor to nemusí vždy poznat: server to neoznamuje. Po 30 minutách bez
jakékoli aktivity to banner oznámí a nabídne **Zavřít kartu**. Dokud ji nezavřete, karta zůstane otevřená, takže konzoli
můžete ještě uložit.

Podpora a zákazník mohou používat různé verze HARDWARIO Monitor. Novější verze funguje se starší i s webovým
Terminalem: co druhá strana nepodporuje, se nenabízí, a chyby dorazí do starší verze jako chyba, kterou zná.

<a id="command-line"></a>
## Příkazová řádka

```
hwio remote host                          # share the J-Link console; prints the code and the link
hwio remote host --ble -a F1:22:33:44:55:66
hwio remote join 482913                   # interactive console
hwio remote join 482913 --command "info show"
hwio remote join 482913 --flash 0123456789abcdef0123456789abcdef
hwio remote join 482913 --reset --target lte
hwio remote join 482913 --lte-update      # řízená aktualizace LTE (zákazník přepojuje kabel)
```

`hwio remote host` se před povolením připojení nebo operace zeptá v terminálu. Bez terminálu na stdin se připojení
nikdy nepovolí. Viz [Příkazová řádka](../en/cli.md#remote-support-hwio-remote).

V terminálu se `hwio remote join --lte-update` ptá na otázky aktualizace LTE s `[y/N]`.

<a id="settings"></a>
## Nastavení

**Nastavení** › **Expertní** › **Server podpory** (v [režimu](getting-started.md#modes) Expertní) změní server
(například na testovací). Přijímají se jen adresy `https`. Pro `https://terminal.hardwario.com` nechte pole prázdné.
