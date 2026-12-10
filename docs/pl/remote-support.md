# Zdalne wsparcie

[Dokumentacja](index.md) › Zdalne wsparcie

Wsparcie HARDWARIO może ze swojego biura oglądać konsolę Twojego urządzenia, wysyłać polecenia, a jeśli za każdym
razem na to zezwolisz, także wgrać firmware z katalogu, skasować, odblokować (recover) lub zresetować urządzenie.
Konsolę udostępniasz jednym kliknięciem, a 6-cyfrowy kod sesji podajesz wsparciu przez telefon. Zdalne wsparcie
działa z serwerem [HARDWARIO Terminal](https://terminal.hardwario.com/) i jest zgodne z Terminalem webowym: wsparcie
może dołączyć z Terminala webowego (tylko konsola) albo z HARDWARIO Monitor.

Inne języki: [Čeština](../cs/remote-support.md) · [Deutsch](../de/remote-support.md) ·
[Slovenčina](../sk/remote-support.md) · [English](../en/remote-support.md)

<a id="share-your-console"></a>
## Udostępnianie konsoli

1. Podłącz urządzenie (J-Link lub Bluetooth) i otwórz stronę **Konsola**.
2. Kliknij **Udostępnij wsparciu…** na pasku urządzenia u góry karty. Strona wyjaśnia, co wsparcie może robić. Kliknij **Rozpocznij udostępnianie**.
3. Baner pokazuje **Udostępniono wsparciu — kod 482 913**. Podaj kod wsparciu HARDWARIO. **Kopiuj link** kopiuje
   link z kodem.
4. Gdy ktoś dołączy, HARDWARIO Monitor zapyta: *Ktoś dołączył do sesji 482 913. Zezwolić mu na wysyłanie poleceń do
   urządzenia?* Kliknij **Zezwól** tylko wtedy, gdy wsparcie HARDWARIO właśnie powiedziało Ci, że dołącza.
   **Zakończ sesję** (domyślnie) kończy sesję dla wszystkich. Bez odpowiedzi sesja kończy się po 2 minutach.
5. Polecenia od wsparcia pojawiają się w konsoli, a każde z nich poprzedza wiersz *— Zdalnie: polecenie <polecenie> —*.
6. Jeśli wsparcie poprosi o wgranie firmware, skasowanie, odblokowanie (recover) lub zresetowanie urządzenia, zobaczysz,
   o co dokładnie prosi, na przykład *Wsparcie prosi o wgranie firmware CHESTER Clime v3.2.1 (ID …) do rdzenia
   aplikacji.* Domyślna jest odpowiedź **Odmów**; prośba bez odpowiedzi zostaje odrzucona po 60 sekundach. Firmware
   pochodzi wyłącznie z katalogu HARDWARIO, a Twój HARDWARIO Monitor sam je pobiera i weryfikuje.
7. Jeśli wsparcie poprosi o aktualizację firmware LTE, pytanie podaje wersję zalecaną przez Twój HARDWARIO Monitor:
   *Wsparcie prosi o aktualizację firmware LTE do HARDWARIO LTE firmware 1.7.0. Będziesz musiał przełożyć kabel J-Link
   między złączami APP i LTE.* Po kliknięciu **Zezwól** otwiera się prowadzona
   [aktualizacja firmware LTE](flashing.md#lte-firmware-update) z tym firmware i uruchamia się sama: wykonuj jego kroki i przełóż kabel, gdy o to poprosi. Udostępnianie pozostaje
   aktywne, gdy urządzenie się rozłącza i ponownie łączy, a wsparcie widzi każdy krok i wynik.
   Zanim cokolwiek zostanie zmienione, aktualizację potwierdza wsparcie HARDWARIO; Ty tylko widzisz, co się stanie, i
   wykonujesz polecenia dotyczące przełożenia kabla (nie ma nic do kliknięcia). Jeśli nie da się zrobić kopii
   aplikacji, wsparcie decyduje, czy kontynuować bez niej. Kopia jest na końcu zawsze zapisywana z powrotem. Gdy wsparcie odpowie Nie, zobaczysz *Anulowane przez wsparcie. Nic nie zostało zmienione.* Bez odpowiedzi zobaczysz *Wsparcie nie odpowiedziało. Nic nie zostało zmienione.* Jeśli
   wsparcie nie odpowie w ciągu 60 sekund, aktualizacja zostaje anulowana, zanim cokolwiek się zmieni.
8. Gdy wsparcie opuści sesję (przyciskiem **Opuść sesję**, zamykając kartę lub zamykając HARDWARIO Monitor), konsola
   pokaże *— Zdalnie: Wsparcie opuściło sesję. —*, a baner nie mówi już, że wsparcie może wysyłać polecenia.
   Udostępnianie trwa dalej; jeśli wsparcie dołączy ponownie, musisz je ponownie dopuścić. Operacja, która już trwa,
   zostanie dokończona. Wymaga to HARDWARIO Monitor 2.0.0-rc.5 lub nowszego po obu stronach; wsparcie korzystające z
   Terminala webowego lub starszej wersji odchodzi bez powiadomienia.
9. Gdy skończysz, kliknij **Zakończ udostępnianie**.

Udostępnianie kończy się też po odłączeniu urządzenia, zamknięciu karty lub zamknięciu aplikacji, po 30 minutach
bezczynności (baner ostrzega 2 minuty wcześniej, **Kontynuuj udostępnianie** je przedłuża) i najpóźniej po 8 godzinach.

<a id="what-support-sees"></a>
## Co widzi wsparcie

**Każdy, kto zna kod sesji, widzi wyjście konsoli** od chwili połączenia, jeszcze zanim mu zezwolisz. Podawaj kod
tylko wsparciu HARDWARIO. Polecenia i operacje zawsze wymagają Twojego kliknięcia: wyjście konsoli jest widoczne, ale
bez Twojej zgody nikt nie może sterować urządzeniem.

Sesja przechodzi przez serwer HARDWARIO (`terminal.hardwario.com`) szyfrowanym połączeniem. Polecenia z tajnymi
argumentami i tajne wartości wypisywane przez urządzenie (np. claim token) są przesyłane w ukryciu, tak jak w pliku
konsoli.

Wszystko, co zdalne, jest zapisywane w pliku konsoli: początek i koniec udostępniania, każde dołączenie i Twoja
odpowiedź, każde zdalne polecenie oraz każda prośba o operację wraz z jej wynikiem. Zobacz
[Pliki konsoli](console.md#pliki-konsoli).

Na potrzeby podpowiedzi wsparcia Twój HARDWARIO Monitor wysyła wsparciu poznaną listę poleceń urządzenia, a gdy
wsparcie potrzebuje podpoleceń jakiegoś polecenia, sam odczytuje jego pomoc. Te zapytania o pomoc nie pojawiają się w
Twojej konsoli; plik konsoli zapisuje, ile ich było.

Wsparcie HARDWARIO może w sesji korzystać z asystenta AI. Jego polecenia i prośby docierają do Ciebie jako
polecenia wsparcia: ten sam wiersz *— Remote: command … —*, to samo pytanie przed każdą operacją, te same wpisy w pliku
konsoli. Twoje możliwości pozostają te same: zezwolenie wsparciu, pytanie przed każdą operacją i **Zakończ
udostępnianie**.

<a id="join-a-session"></a>
## Dołączanie do sesji (wsparcie)

1. Na stronie wyboru urządzenia w karcie kliknij **Dołącz do sesji wsparcia…**.
2. Wpisz kod sesji, który podaje Ci klient (spacje są dozwolone), albo wklej link. Link do innego serwera niż
   skonfigurowany wymaga dodatkowego potwierdzenia.
3. Otwiera się nowa karta zatytułowana **Sesja 482 913**, a potem *CHESTER-M 2159018247 — zdalnie* (lub *Sesja 482 913 —
   web Terminal lub aplikacja mobilna*, gdy klient korzysta z web Terminal lub aplikacji mobilnej HARDWARIO). Dopóki klient Ci nie zezwoli, baner pokazuje *Czekanie, aż klient
   zezwoli…*. Wyjście na żywo może się już pojawiać.
4. Po uzyskaniu zgody otrzymujesz historię konsoli klienta i możesz pracować w konsoli jak zwykle: historia,
   wyszukiwanie, filtrowanie i zapisywanie widoku.
   Gdy klient używa HARDWARIO Monitor, podpowiedzi i uzupełnianie klawiszem Tab korzystają z listy poleceń jego
   urządzenia.
   Web Terminal i aplikacja mobilna nie ukrywają sekretów; Twój HARDWARIO Monitor ukrywa je, zanim trafią do konsoli
   (na przykład `claim token: <redacted>`, `lrw config appkey <redacted>`), także w zapisanym widoku.
   Wiersze hexdumpu z dziennika urządzenia są domyślnie ukryte, tak jak w lokalnej karcie (przełącznik **H**).
5. Gdy klient używa HARDWARIO Monitor, strona **Wgraj** oferuje **Poproś o wgranie** (identyfikator firmware z
   katalogu), **Poproś o skasowanie**, **Poproś o recover** i **Poproś o reset** dla rdzenia aplikacji lub LTE. Każda
   prośba czeka na potwierdzenie klienta; wynik zgłasza Monitor klienta. Gdy klient używa Terminala webowego, dostępna
   jest tylko konsola.
   Wynik podaje operację i godzinę, na przykład *Urządzenie klienta zresetowane (14:02).*, i jest też zapisywany jako
   wiersz w konsoli. Sukces znika, gdy opuścisz stronę **Wgraj** lub poprosisz o kolejną operację; błąd pozostaje, dopóki
   go nie zamkniesz (×).
6. Gdy wybrany jest **Rdzeń modemu LTE**, **Poproś o aktualizację firmware LTE** prosi o prowadzoną aktualizację LTE do
   wersji zalecanej przez HARDWARIO Monitor klienta (bez identyfikatora firmware). Klient przekłada kabel J-Link między
   złączami APP i LTE; widzisz każdy krok (na przykład *oczekiwanie na J-Link na złączu LTE*) i wynik. Jeśli
   aktualizacja zakończy się bez zapisania aplikacji z powrotem, wynikiem jest `remote.application_not_restored`.
   Przed wymazaniem aplikacji karta pyta: *Aplikacja na urządzeniu CHESTER klienta zostanie wymazana. … Kontynuować?*
   (**Kontynuuj** · **Anuluj**); jeśli nie da się zrobić kopii aplikacji, pyta *Nie udało się skopiować aplikacji.
   Kontynuować bez kopii?*. Nie lub brak odpowiedzi w ciągu 60 sekund anuluje aktualizację, zanim cokolwiek się zmieni.
   Kopia jest zapisywana z powrotem automatycznie. Po Twoim Nie karta pokaże *Aktualizacja firmware LTE anulowana przez Ciebie (14:02). Nic nie zostało zmienione.* Klient ze starszym HARDWARIO Monitor odpowiada na te pytania sam.

Kreator połączenia, kreator rozwiązywania problemów i wgrywanie z kreatorem działają z urządzeniem podłączonym do
Twojego komputera: na karcie sesji wsparcia się nie otwierają (*Ten kreator działa tylko z urządzeniem podłączonym do
tego komputera, nie w sesji wsparcia.*), a sesja trwa dalej.

Aby opuścić sesję, kliknij **Opuść sesję** na pasku urządzenia (lub naciśnij Ctrl+Shift+D). Karta pozostaje otwarta
razem z konsolą, więc nadal możesz ją zapisać; konsola pokazuje *— opuściłeś sesję —*. **Dołącz ponownie** dołącza do
tego samego kodu, a klient musi Cię ponownie dopuścić. Dopóki trwa operacja, o którą poprosiłeś, przycisk czeka na jej
zakończenie. Klient z HARDWARIO Monitor 2.0.0-rc.5 lub nowszym widzi, że wyszedłeś (także po zamknięciu karty lub
aplikacji), a polecenia wysłane potem nie docierają do urządzenia, dopóki klient ponownie Cię nie dopuści.

**Asystent AI.** Gdy włączone jest **Ustawienia › Asystenci AI (MCP) › Klienci AI mogą korzystać z sesji
zdalnego wsparcia**, klient AI, na przykład Claude Code, może pracować w karcie zdalnej, gdy zezwolisz mu na to dla
danej sesji: czyta konsolę z ukrytymi wartościami tajnymi, wysyła polecenia i prosi o wgranie firmware z katalogu,
aktualizację LTE lub reset tak jak Ty. Klient widzi jego polecenia jako Twoje. Baner pokazuje *Aktywny klient AI:
Claude Code* z przyciskiem **Zatrzymaj AI**; operacja, o którą poprosił klient AI, jest na stronie **Wgrywanie**
oznaczona *AI:* z przyciskiem **Przestań czekać**. Zobacz [Serwer MCP](../en/mcp.md#remote-support-sessions) (po
angielsku).

HARDWARIO Monitor nie zawsze rozpozna, że klient zakończył udostępnianie: serwer tego nie ogłasza. Po 30 minutach bez
żadnej aktywności baner o tym informuje i oferuje **Zamknij kartę**. Dopóki jej nie zamkniesz, karta pozostaje otwarta,
więc nadal możesz zapisać konsolę.

Wsparcie i klient mogą używać różnych wersji HARDWARIO Monitor. Nowsza wersja działa ze starszą i z Terminalem
webowym: to, czego druga strona nie obsługuje, nie jest oferowane, a błędy docierają do starszej wersji jako błąd,
który zna.

<a id="command-line"></a>
## Wiersz poleceń

```
hwio remote host                          # share the J-Link console; prints the code and the link
hwio remote host --ble -a F1:22:33:44:55:66
hwio remote join 482913                   # interactive console
hwio remote join 482913 --command "info show"
hwio remote join 482913 --flash 0123456789abcdef0123456789abcdef
hwio remote join 482913 --reset --target lte
hwio remote join 482913 --lte-update      # prowadzona aktualizacja LTE (klient przekłada kabel)
```

`hwio remote host` pyta w terminalu, zanim zezwoli na dołączenie lub operację. Bez terminala na stdin dołączenie
nigdy nie jest dozwolone. Zobacz [Wiersz poleceń](../en/cli.md#remote-support-hwio-remote).

W terminalu `hwio remote join --lte-update` zadaje pytania aktualizacji LTE z `[y/N]`.

<a id="settings"></a>
## Ustawienia

**Ustawienia** › **Ekspert** › **Serwer wsparcia** (w [trybie](getting-started.md#modes) Ekspert) zmienia serwer (na
przykład na serwer testowy). Akceptowane są tylko adresy `https`. Pozostaw puste, aby używać
`https://terminal.hardwario.com`.
