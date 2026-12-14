# Translation glossary

Terminology of the HARDWARIO Monitor GUI catalogs (`i18n/hwio_<lang>.ts`, ADR-0027, plan 0030). Use these terms
in new translations and corrections so that every screen speaks the same language. The German, Polish and Slovak
catalogs were made by an AI agent and have not yet been reviewed by native speakers (ADR-0209); reviewers who
change a term here should change it in the whole catalog.

## Rules for all languages

- Keep placeholders (`%1`, `%2`, `%n`, `%Ln`, `%L1`) exactly; reorder them as the grammar needs.
- Keep markup (`<b>`, `<a href=...>`, `<br>`), keyboard shortcut names (`Ctrl+F`), `&&`, file names, commands
  (`bluetoothctl`, `nrfutil`, `hwio ...`), paths and URLs untranslated.
- Never translate product and technology names: HARDWARIO, HARDWARIO Monitor, CHESTER, J-Link, SEGGER, nRF Util,
  Nordic, RTT, UICR, PIB, MCU, LTE, LoRaWAN, BLE, Bluetooth, MCP, USB, udev, GitHub, Zephyr, CPU, SWD.
- Ellipsis `…` on menu items that open a dialog stays; keep sentence punctuation of the source.
- Keep translations about as long as the English text in buttons, tabs, combo boxes and column headers.
- Address the user formally in German (`Sie`); in Polish use the informal 2nd-person singular imperative in
  messages and buttons (`Wybierz`, `Sprawdź`, `Połącz`; `Pan/Pani` is avoided); imperative plural in Slovak as in
  Czech (`Pripojte`, `Skontrolujte`).

## Terms

| English | Czech (cs) | German (de) | Polish (pl) | Slovak (sk) |
|---|---|---|---|---|
| device | zařízení | Gerät | urządzenie | zariadenie |
| probe (J-Link) | programátor | Programmieradapter | programator | programátor |
| flash (verb) | nahrát (firmware) | flashen / Firmware aufspielen | wgrać (firmware) | nahrať (firmvér) |
| flashing | nahrávání | Flashen | wgrywanie | nahrávanie |
| firmware | firmware | Firmware | firmware | firmvér |
| erase | smazat | löschen | wymazać | vymazať |
| recover | obnovit (recover) | wiederherstellen (Recover) | odzyskać (recover) | obnoviť (recover) |
| reset | resetovat | zurücksetzen (Reset) | zresetować | resetovať |
| console | konzole | Konsole | konsola | konzola |
| command | příkaz | Befehl | polecenie | príkaz |
| batch | dávka | Batch | plik wsadowy (wsad) | dávka |
| tab | karta | Tab | karta | karta |
| wizard | průvodce | Assistent | kreator | sprievodca |
| troubleshoot | řešit potíže | Fehlerbehebung | rozwiązywanie problemów | riešiť problémy |
| settings | nastavení | Einstellungen | ustawienia | nastavenia |
| connect / disconnect | připojit / odpojit | verbinden / trennen | połączyć / rozłączyć | pripojiť / odpojiť |
| pair / pairing | spárovat / párování | koppeln / Kopplung | sparować / parowanie | spárovať / párovanie |
| passkey | přístupový klíč | Passkey | klucz dostępu (passkey) | prístupový kľúč |
| catalog (firmware) | katalog | Katalog | katalog | katalóg |
| application firmware | aplikační firmware | Anwendungs-Firmware | firmware aplikacji | aplikačný firmvér |
| modem firmware | firmware modemu | Modem-Firmware | firmware modemu | firmvér modemu |
| library (J-Link) | knihovna | Bibliothek | biblioteka | knižnica |
| diagnostic report | diagnostická zpráva | Diagnosebericht | raport diagnostyczny | diagnostická správa |
| shortcut | klávesová zkratka | Tastenkürzel | skrót klawiszowy | klávesová skratka |
| history (commands) | historie | Verlauf | historia | história |
| filter | filtr | Filter | filtr | filter |
| log | log / záznam | Protokoll | dziennik | záznam |
| target (MCU) | cíl | Ziel | cel | cieľ |
| speed (kHz) | rychlost | Geschwindigkeit | prędkość | rýchlosť |
| update (app) | aktualizace | Update / Aktualisierung | aktualizacja | aktualizácia |
| cable (flat cable) | kabel (plochý kabel) | Kabel (Flachbandkabel) | kabel (taśma) | kábel (plochý kábel) |
| permission | oprávnění | Berechtigung | uprawnienie | oprávnenie |
| connector (APP / LTE) | konektor (APP / LTE) | Anschluss (APP-Anschluss) | złącze (APP / LTE) | konektor (APP / LTE) |
| application MCU / LTE MCU | MCU aplikace / LTE MCU | Anwendungs-MCU / LTE-MCU | MCU aplikacji / MCU LTE | MCU aplikácie / LTE MCU |
| guide (LTE update) | průvodce | Assistent | kreator | sprievodca |
| move the cable (to a connector) | přepojit | umstecken | przełożyć | prepojiť |
| mode (user mode, plan 0045) | režim | Modus | tryb | režim |
| Basic (mode) | Základní | Einfach | Podstawowy | Základný |
| Advanced (mode) | Pokročilý | Erweitert | Zaawansowany | Pokročilý |
| Expert (mode) | Expertní | Experte | Ekspert | Expertný |
| Expert (Settings section) | Expertní | Experte | Ekspert | Expertné |
| expert maintenance actions | odborné akce údržby | Experten-Wartungsaktionen | zaawansowane czynności serwisowe | odborné akcie údržby |
| Copy / Copied to clipboard. | Kopírovat / Zkopírováno do schránky. | Kopieren / In die Zwischenablage kopiert. | Kopiuj / Skopiowano do schowka. | Kopírovať / Skopírované do schránky. |
| Cancel / Close / Retry | Zrušit / Zavřít / Zkusit znovu | Abbrechen / Schließen / Erneut versuchen | Anuluj / Zamknij / Spróbuj ponownie | Zrušiť / Zavrieť / Skúsiť znova |
| System (language/theme) | Systém | System | Systemowy | Systém |
| remote support (session) (plan 0044) | vzdálená podpora (relace) | Fernsupport (Sitzung) | zdalne wsparcie (sesja) | vzdialená podpora (relácia) |
| share (a console) / sharing | sdílet / sdílení | freigeben / Freigabe | udostępnić / udostępnianie | zdieľať / zdieľanie |
| join (a session) | připojit se (k relaci) | (einer Sitzung) beitreten | dołączyć (do sesji) | pripojiť sa (k relácii) |
| session code | kód relace | Sitzungscode | kod sesji | kód relácie |
| support server (relay) | server podpory | Support-Server | serwer wsparcia | server podpory |
| customer / support (roles) | zákazník / podpora | Kunde / Support | klient / wsparcie | zákazník / podpora |
| participant | účastník | Teilnehmer | uczestnik | účastník |
| allow / deny | povolit / zamítnout | erlauben / ablehnen | zezwól / odmów | povoliť / zamietnuť |
| End sharing / End session | Ukončit sdílení / Ukončit relaci | Freigabe beenden / Sitzung beenden | Zakończ udostępnianie / Zakończ sesję | Ukončiť zdieľanie / Ukončiť reláciu |
| web Terminal | webový Terminal | Web-Terminal | Terminal webowy | webový Terminal |
| AI client / AI assistant (MCP, plan 0062) | AI klient / AI asistent | KI-Client / KI-Assistent | klient AI / asystent AI (`klient` alone is the customer) | AI klient / AI asistent |
| Stop AI (plan 0062) | Zastavit AI | KI stoppen | Zatrzymaj AI | Zastaviť AI |
| Stop waiting (plan 0062) | Přestat čekat | Nicht mehr warten | Przestań czekać | Prestať čakať |
| device information (file, plan 0063) | informace o zařízení | Geräteinformationen | informacje o urządzeniu | informácie o zariadení |
| secrets (keys, passwords, claim token; plan 0063) | tajné údaje | Geheimnisse | dane poufne | tajné údaje |
| NFC | NFC | NFC | NFC | NFC |
| reader / NFC reader | čtečka / čtečka NFC | Lesegerät / NFC-Lesegerät | czytnik / czytnik NFC | čítačka / čítačka NFC |
| tag (NFC) | tag | Tag | tag | tag |
| mailbox (NFC) | schránka (mailbox) | Mailbox | skrzynka (mailbox) | schránka (mailbox) |
| secret key | tajný klíč | geheimer Schlüssel | klucz tajny | tajný kľúč |
| vendor token | token výrobce | Hersteller-Token | token producenta | token výrobcu |
| key file | soubor s klíči | Schlüsseldatei | plik kluczy | súbor s kľúčmi |
| claim window | okno pro převzetí | Claim-Zeitfenster | okno przejęcia | okno na prevzatie |
| claim token | token pro převzetí | Claim-Token | token przejęcia | token na prevzatie |
| template (STICKER configuration, plans 0043 / 0058) | šablona | Vorlage | szablon | šablóna |
| Apply template | Použít šablonu | Vorlage anwenden | Zastosuj szablon | Použiť šablónu |
| STICKER templates (page) | Šablony STICKER | STICKER-Vorlagen | Szablony STICKER | Šablóny STICKER |
| Batch (STICKER tool, plan 0068; replaces "Scan many") | Dávka | Batch | Wsad | Dávka |
| Read / Change (Batch modes) | Načíst / Změnit | Lesen / Ändern | Odczytaj / Zmień | Prečítať / Zmeniť |
| report (Batch result CSV) | zpráva | Bericht | raport | správa |
| saved STICKERs / database of saved STICKERs (plan 0068) | uložená zařízení STICKER / databáze uložených zařízení STICKER | gespeicherte STICKER / Datenbank der gespeicherten STICKER | zapisane urządzenia STICKER / baza zapisanych urządzeń STICKER | uložené zariadenia STICKER / databáza uložených zariadení STICKER |
| system keychain | systémová klíčenka | Schlüsselbund des Systems | systemowy pęk kluczy | systémová kľúčenka |
| Tools (STICKER page) / Debug tools | Nástroje / Ladicí nástroje | Werkzeuge / Debug-Werkzeuge | Narzędzia / Narzędzia debugowania | Nástroje / Ladiace nástroje |
| history (STICKER measurement history) | historie | Verlauf | historia | história |
| 1-Wire slot | slot 1-Wire | 1-Wire-Slot | slot 1-Wire | slot 1-Wire |
| bus (1-Wire) | sběrnice | Bus | magistrala | zbernica |
| LoRaWAN keys | klíče LoRaWAN | LoRaWAN-Schlüssel | klucze LoRaWAN | kľúče LoRaWAN |
| Change secret key | Změnit tajný klíč | Geheimen Schlüssel ändern | Zmień klucz tajny | Zmeniť tajný kľúč |
| vendor reset | reset výrobcem | Hersteller-Reset | reset producenta | reset výrobcu |
| factory-blank | tovární (prázdný) stav | (leerer) Werkszustand | (czysty) stan fabryczny | (prázdny) stav z výroby |
| erase (confirmation word, typed) | smazat | löschen | wymazać | vymazať |
| wake window | okno pro probuzení | Aufweck-Zeitfenster | okno na wybudzenie | okno na prebudenie |
| claim (STICKER) / Re-arm claim | převzetí / Znovu otevřít převzetí | Claim / Claim neu öffnen | przejęcie / Otwórz ponownie przejęcie | prevzatie / Znova otvoriť prevzatie |
| alarm / threshold | alarm / práh | Alarm / Schwellwert | alarm / próg | alarm / prah |
| Lift the STICKER and place it back. | Zvedněte STICKER a položte ho zpět. | Heben Sie den STICKER an und legen Sie ihn zurück. | Podnieś STICKER i połóż go z powrotem. | Zdvihnite STICKER a položte ho späť. |
| Raw NFC console | Přímá konzole NFC | NFC-Rohkonsole | Surowa konsola NFC | Priama konzola NFC |
| Sample interval / Report interval | Interval měření / Interval odesílání | Messintervall / Berichtsintervall | Interwał próbkowania / Interwał raportowania | Interval merania / Interval odosielania |
| Save to device / Read from device | Uložit do zařízení / Načíst ze zařízení | Auf Gerät speichern / Vom Gerät lesen | Zapisz w urządzeniu / Odczytaj z urządzenia | Uložiť do zariadenia / Prečítať zo zariadenia |
| Saved STICKERs (page) / in Saved STICKERs | Uložená zařízení STICKER / na stránce Uložená zařízení STICKER | Gespeicherte STICKER / unter „Gespeicherte STICKER“ | Zapisane urządzenia STICKER / na stronie Zapisane urządzenia STICKER | Uložené zariadenia STICKER / na stránke Uložené zariadenia STICKER |
| change log (saved STICKER) / entry | záznam změn / položka | Änderungsprotokoll / Eintrag | dziennik zmian / wpis | záznam zmien / položka |
| tags (labels of a saved STICKER; not NFC tag) | štítky | Tags | etykiety | štítky |
| vendor key (key file column) | klíč výrobce | Herstellerschlüssel | klucz producenta | kľúč výrobcu |
| Add its key… | Přidat jeho klíč… | Seinen Schlüssel hinzufügen… | Dodaj jego klucz… | Pridať jeho kľúč… |
| With keys / Without keys (export) | S klíči / Bez klíčů | Mit Schlüsseln / Ohne Schlüssel | Z kluczami / Bez kluczy | S kľúčmi / Bez kľúčov |
| Protect with the system keychain | Chránit systémovou klíčenkou | Mit dem Schlüsselbund des Systems schützen | Chroń systemowym pękiem kluczy | Chrániť systémovou kľúčenkou |
| Key saved / No key / Key change not finished (key state) | Klíč uložen / Bez klíče / Změna klíče nedokončena | Schlüssel gespeichert / Kein Schlüssel / Schlüsselwechsel nicht abgeschlossen | Klucz zapisany / Brak klucza / Zmiana klucza niedokończona | Kľúč uložený / Bez kľúča / Zmena kľúča nedokončená |
| in plain text (exported keys) | v nešifrované podobě | im Klartext | w postaci niezaszyfrowanej | v nešifrovanej podobe |
| batch result sound / Batch sound (setting) | zvuk výsledku / Zvuk dávky | Ergebniston / Batch-Ton | dźwięk wyniku / Dźwięk wsadu | zvuk výsledku / Zvuk dávky |
| STICKER key protection (Doctor check) / less protected (key file) | ochrana klíčů STICKER / slabší ochrana | Schutz der STICKER-Schlüssel / schwächer geschützt | ochrona kluczy STICKER / słabsza ochrona | ochrana kľúčov STICKER / slabšia ochrana |
| backup (export of the saved STICKERs with keys) | záloha | Sicherung | kopia zapasowa | záloha |
| Run checks (Doctor) | Spusťte kontroly (Doctor) | Führen Sie die Prüfungen (Doctor) aus | Uruchom sprawdzanie (Doctor) | Spustite kontroly (Doctor) |
| turn on J-Link support / Turn on J-Link | zapnout podporu J-Linku / Zapnout J-Link | J-Link-Unterstützung einschalten / J-Link einschalten | włączyć obsługę J-Link / Włącz J-Link | zapnúť podporu J-Linku / Zapnúť J-Link |
| J-Link detection (Doctor check) / SEGGER USB devices | detekce J-Linku / zařízení SEGGER na USB | J-Link-Erkennung / SEGGER-USB-Geräte | wykrywanie J-Link / urządzenia USB SEGGER | detekcia J-Linku / zariadenia SEGGER na USB |
