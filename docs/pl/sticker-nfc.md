# STICKER przez NFC

[Dokumentacja](index.md) › STICKER przez NFC

> Dostępne od HARDWARIO Monitor 2.1.

HARDWARIO Monitor konfiguruje HARDWARIO STICKER przez czytnik NFC podłączony do komputera, oferując funkcje aplikacji
mobilnej HARDWARIO Manager. Komunikuje się z firmware STICKER 2.0 przez jego skrzynkę NFC (mailbox). Firmware nie można
zaktualizować przez NFC (STICKER nie ma do tego bootloadera); wgraj go przez J-Link: zobacz
[Aktualizacja firmware STICKER](sticker-firmware.md).

- **Aplikacja desktopowa** pokazuje informacje o urządzeniu, wykonuje polecenia i edytuje konfigurację, łącznie z
  alarmami ([W aplikacji desktopowej](#desktop-app)). Jej strona **Narzędzia** odczytuje historię, obsługuje sloty
  1-Wire, klucze LoRaWAN i zmiany kluczy, stosuje szablony konfiguracji i odczytuje lub zmienia wiele urządzeń
  STICKER jedno po drugim ([Narzędzia](#tools), [Szablony STICKER](#templates)).
- **Zapisane urządzenia STICKER** przechowuje urządzenia STICKER odczytane przez Monitor wraz z ich kluczami tajnymi,
  chronionymi na tym komputerze; pliki CSV w formacie aplikacji HARDWARIO Manager je importują i eksportują
  ([Zapisane urządzenia STICKER](#saved-stickers)).
- **Wiersz poleceń** (`hwio sticker`, `hwio nfc`) robi to samo z terminala lub ze skryptu
  ([Wiersz poleceń](#command-line)).
- **Asystenci AI** otrzymują narzędzia MCP tylko do odczytu ([Serwer MCP](../en/mcp.md)).

<a id="nfc-reader"></a>
## Czytnik NFC

Potrzebny jest czytnik PC/SC obsługujący ISO 15693 (NFC-V) z „wymianą transparentną” (transparent exchange) PC/SC.
Przetestowany jest **ACS ACR1552**; inne czytniki mogą działać i są oznaczone w `hwio nfc readers` jako **untested**
(nieprzetestowany).

- **Windows, macOS:** usługa kart inteligentnych jest częścią systemu. Podłącz czytnik.
- **Linux:** zainstaluj usługę kart inteligentnych i sterownik CCID, a następnie odłącz i ponownie podłącz czytnik:

  ```sh
  sudo apt install pcscd libccid
  ```

  Pakiet Debian HARDWARIO Monitor instaluje je automatycznie. Jeśli `hwio doctor` zgłasza **NFC reader access**
  (dostęp do czytnika NFC), odłącz czytnik i podłącz go ponownie (usługa otrzymuje potrzebne uprawnienia dostępu tylko
  przy nowym połączeniu).

Sprawdź czytnik:

```sh
hwio nfc readers
```

ACR1552 pokazuje dwie pozycje; ta z **PICC** to slot NFC (slot **SAM** służy do modułów kart inteligentnych). Połóż
STICKER płasko na czytniku, stroną z anteną NFC w dół. STICKER potrzebuje baterii: skrzynka NFC działa tylko wtedy,
gdy urządzenie jest zasilane.

<a id="lift-and-replace"></a>
Firmware STICKER budzi się, gdy pojawia się pole NFC czytnika, dlatego Monitor musi czasem uruchomić pole ponownie: po
restarcie urządzenia STICKER (`--save`, polecenia restartu, resetu i zmiany kluczy) oraz po około dwóch minutach bez
odpowiedzi. Tylko w ACR1552 Monitor wyłącza i włącza w tym celu pole; w innych czytnikach może to spowodować, że
czytnik straci tag, dopóki nie zostanie odłączony (zaobserwowano w ACS ACR1581). W takich czytnikach Monitor zamiast
tego prosi: gdy aplikacja (na pasku urządzenia karty i w postępie wykonywanego polecenia) pokaże **Podnieś STICKER i
połóż go z powrotem.** albo wiersz poleceń wypisze **Lift the STICKER and place it back.**, podnieś na chwilę STICKER
i połóż go z powrotem na czytniku. `hwio nfc readers` pokazuje metodę w kolumnie **FIELD RECOVERY** (`rf-off-on` lub
`ask-user`).

<a id="desktop-app"></a>
## W aplikacji desktopowej

<a id="connect-via-nfc"></a>
### Połączenie przez NFC

1. W karcie **Nowe urządzenie** wybierz **Połącz przez** › **NFC**. **Odczytaj STICKER** wyświetla czytniki NFC
   podłączone do tego komputera ze stanem **Tag obecny** lub **Brak tagu**; lista odświeża się sama. Jedyny czytnik
   zostaje wybrany automatycznie; czytnik używany przez inną kartę pokazuje **W użyciu (karta N)**.
2. Połóż STICKER na czytniku. Wiersz stanu zmienia się z **Połóż STICKER na czytniku.** na **Odczytywanie
   STICKER…**, a STICKER otwiera się w karcie.

Bez czytnika strona pokazuje **Brak czytnika NFC** z przyciskiem **Uruchom sprawdzanie**, który otwiera raport
diagnostyczny (sprawdza on także usługę kart inteligentnych). STICKER położony na czytniku później otwiera się we
własnej karcie; STICKER, który ma już kartę, wraca do tej karty.

<a id="sticker-tab"></a>
### Karta STICKER

Karta nosi nazwę urządzenia STICKER (jego nazwę na stronie [Zapisane urządzenia STICKER](#saved-stickers), na
przykład **STICKER · Front door**).
Jej strony to **Informacje**, **Polecenia**, **Konfiguracja** i **Narzędzia** (<kbd>Ctrl</kbd>+<kbd>1</kbd> do
<kbd>Ctrl</kbd>+<kbd>4</kbd>).

**Pasek urządzenia** u góry pokazuje czytnik i stan urządzenia STICKER: **Na czytniku**, **Odczytywanie STICKER…**,
**Oczekiwanie na restart urządzenia STICKER (do 2 min)…**, **Podnieś STICKER i połóż go z powrotem.**
([dlaczego](#lift-and-replace)), **Nie ma na czytniku — połóż go z powrotem, aby kontynuować** lub **Zatrzymano —
odczytaj STICKER ponownie**. Ma dwa przyciski:

- **Odczytaj ponownie** ponownie odczytuje STICKER leżący na czytniku; strony pokazują nowe wartości.
- **Wybierz inne urządzenie** przywraca kartę do strony **Wybierz urządzenie**.

Gdy podniesiesz STICKER z czytnika, karta zachowuje odczytane dane i pokazuje je tylko do odczytu. Połóż ten sam
STICKER z powrotem, a karta odczyta go ponownie sama, także po anulowanym poleceniu. Inny STICKER położony na
czytniku otwiera się we własnej karcie.

<a id="info-page"></a>
### Informacje

- Pierwsza karta pokazuje **Nazwa**, **Numer seryjny**, **Firmware**, **Wersja konfiguracji**, **Przejęcie** (**Otwarty
  do przejęcia** lub **Nieotwarty do przejęcia**), **Bateria** i **Ostatnia usterka** oraz flagi stanu urządzenia
  STICKER jako etykiety (na przykład **Słaba bateria** lub **Czas nieustawiony**). **Odczytaj ponownie** odczytuje ją
  ponownie; **Zaktualizuj firmware przez J-Link…** otwiera [Aktualizacja firmware STICKER](sticker-firmware.md) w
  nowej karcie; **Pokaż na stronie Zapisane urządzenia STICKER** otwiera jego wiersz na stronie
  [Zapisane urządzenia STICKER](#saved-stickers).
- **Radio** pokazuje stan łącza LoRaWAN i jego liczniki.
- **Czujniki** pokazuje wartości po naciśnięciu **Zmierz teraz**. STICKER odczytuje wszystkie czujniki i wysyła
  wartości także przez LoRaWAN.

<a id="commands-page"></a>
### Polecenia

Polecenia są podzielone na trzy grupy:

| Grupa | Polecenia |
|---|---|
| **Narzędzia** | **Synchronizuj czas**, **Próbkuj dane**, **Dołącz do LoRaWAN**, **Brzęczyk** |
| **Konserwacja** | **Zapisz ustawienia**, **Uruchom ponownie**, **Wyzeruj liczniki**, **Tryb kalibracji** |
| **Reset** | **Reset urządzenia**, **Reset LoRaWAN**, **Reset fabryczny** |

Każdy wiersz opisuje, co robi polecenie. Polecenia z grup **Konserwacja** i **Reset** najpierw pytają i podają
skutek, na przykład **STICKER uruchomi się ponownie i utraci sesję LoRaWAN.** dla **Reset LoRaWAN**. Wynik pojawia się
pod poleceniem. Po poleceniu, które restartuje STICKER, strona czeka do około dwóch minut, aż znów odpowie
(**Oczekiwanie na restart urządzenia STICKER (do 2 min)…**, z przyciskiem **Anuluj**). Gdy polecenie jest wykonywane,
zamknięcie karty wymaga potwierdzenia.

<a id="configuration-page"></a>
### Konfiguracja

Strona odczytuje konfigurację urządzenia STICKER przy otwarciu karty; **Odczytaj z urządzenia** odczytuje ją ponownie.
Ustawienia są w sekcjach **LoRaWAN**, **Pomiary i raportowanie**, **Czujniki**, **Historia**, **Alarmy** i **Klucze**.

- Zmienione ustawienie jest wyróżnione i pokazuje wartość w urządzeniu STICKER (**W urządzeniu: 900 s**). Nieprawidłowa
  wartość pokazuje, co jest dozwolone (na przykład **Wpisz liczbę całkowitą od 60 do 86400.**), i blokuje zapis.
- **Historia** wybiera **Rejestrowane wartości** (do 24) i szacuje, jak długo STICKER je przechowuje (**STICKER
  przechowuje historię z około ….**).
- **Klucze** pokazuje klucze LoRaWAN zamaskowane; **Pokaż** odsłania klucz na tej stronie i umożliwia jego edycję.
- Pasek na dole pokazuje **Brak zmian** lub **Zmienione ustawienia: N** i **Wiadomości NFC do zapisu: N**.
  **Przywróć odczytane wartości** odrzuca zmiany. **Zapisz w urządzeniu** zapisuje tylko zmienione ustawienia; STICKER
  je zachowuje i się restartuje. Przed **Zapisz w urządzeniu** nic nie jest wysyłane do urządzenia STICKER.
- **Eksportuj…** zapisuje konfigurację odczytaną z urządzenia STICKER (nie niezapisane zmiany) do pliku JSON lub CSV
  w formacie aplikacji HARDWARIO Manager. **Importuj…** wczytuje taki plik do formularza (wpis tego urządzenia
  STICKER lub jedyny wpis pliku); zmienia tylko formularz, więc sprawdź zmiany i naciśnij **Zapisz w urządzeniu**.
  Plik ze starszego firmware zostaje przekonwertowany, a strona wyświetla, co przekonwertowano.

<a id="alarms"></a>
**Alarmy** wyświetla reguły alarmów urządzenia STICKER (do 16), każdą z przełącznikiem, który ją włącza lub wyłącza,
oraz z **Edytuj** i **Usuń**. **Dodaj alarm** i **Edytuj** otwierają w karcie kreator z trzema krokami: **Czujnik**
(wbudowany czujnik lub slot 1-Wire), **Wartość** (mierzona wartość do obserwowania) i **Warunek** (na przykład dolna i
górna granica oraz jak długo wartość musi pozostawać poza nimi). Jego ostatni przycisk, **Dodaj alarm** lub **Zastosuj
zmiany**, zmienia tylko formularz; alarm zostaje zapisany dopiero przez **Zapisz w urządzeniu**. Gdy kreator jest
otwarty, nadal można przeglądać pozostałe strony karty. **Usuń** najpierw pyta; STICKER zachowuje alarm do **Zapisz w
urządzeniu**.

<a id="unsaved-changes"></a>
Niezapisane zmiany (także otwarty kreator alarmu) nie przepadają bez ostrzeżenia. **Odczytaj z urządzenia**,
**Przywróć odczytane wartości**, zamknięcie karty, **Wybierz inne urządzenie** i zamknięcie HARDWARIO Monitor najpierw
pytają: **Odrzuć** czy **Zostań**. Opuszczenie strony **Konfiguracja** pyta tylko wtedy, gdy zmieniono ustawienia.
Przełączenie na inną kartę lub do Ustawień zachowuje zmiany i o nic nie pyta.

<a id="tools"></a>
### Narzędzia

Strona **Narzędzia** wyświetla narzędzia karty STICKER. **Wsad**, **Historia**, **Sloty 1-Wire**, **Klucze LoRaWAN**
i **Narzędzia debugowania** otwierają się jako osobne strony z przyciskiem **Wstecz**; **Zastosuj szablon**, **Zmień
klucz tajny** i **Reset producenta** otwierają kreator w karcie. Trwający wsad lub pobieranie historii jest
kontynuowane, gdy przełączysz się na inną stronę lub kartę.

- **Wsad** obsługuje wiele urządzeń STICKER kładzionych na czytniku jedno po drugim, w dwóch trybach: **Odczytaj** i
  **Zmień**. Każdy STICKER jest wyświetlany raz, według numeru seryjnego (po ponownym położeniu jego wiersz zostaje
  odświeżony), z kolumnami **Nazwa**, **Firmware** i **Wynik**. **Zatrzymaj** kończy wsad; **Wyczyść listę** opróżnia
  listę (mieści ona najwyżej 1000 urządzeń STICKER). Podczas wsadu urządzenia STICKER położone na czytniku nie otwierają
  kart.
  - **Odczytaj** odczytuje każdy STICKER: naciśnij **Rozpocznij odczyt**, a następnie kładź urządzenia STICKER na
    czytniku. Każdy odczytany STICKER zostaje dodany do [zapisanych urządzeń STICKER](#saved-stickers). STICKER bez
    zapisanego klucza jest wyświetlany, ale jego konfiguracji nie można odczytać. **Eksportuj wszystko…** zapisuje
    konfiguracje z listy do pliku JSON lub CSV (nigdy klucze).
  - **Zmień** zmienia wybrane ustawienia w każdym urządzeniu STICKER. Zaczyna od pustego formularza konfiguracji:
    wypełnij tylko to, co ma się zmienić. Wypełnione ustawienie jest zaznaczone (przełącznik lub wybór wybierasz,
    zaznaczając go); odznacz ustawienie, aby je pominąć. **Wypełnij z szablonu** (z szablonem wybranym obok) i
    **Wypełnij z pliku…** (plik konfiguracji JSON lub CSV) wypełniają formularz; ustawienia, których nie można zmieniać
    we wsadzie, są wymienione jako pominięte. Tabela alarmów to jedno ustawienie: **Zastąp wszystkie alarmy poniższymi
    (N)** zastępuje wszystkie alarmy każdego urządzenia STICKER wymienionymi alarmami, które dodaje się i edytuje tym
    samym kreatorem co na stronie **Konfiguracja**. Adresów czujników 1-Wire i typów slotów nie można wybrać; ustaw je
    osobno dla każdego urządzenia STICKER narzędziem **Sloty 1-Wire**. DevEUI, JoinEUI, DevAddr i cztery klucze
    LoRaWAN należą do jednego urządzenia STICKER, więc także ich nie ma w formularzu: **Wypełnij z szablonu** i
    **Wypełnij z pliku…** je pomijają i wymieniają (**Nie przeniesiono, należą do jednego urządzenia STICKER: …**);
    zmieniaj je osobno dla każdego urządzenia STICKER na stronie **Konfiguracja**. Formularz pokazuje
    **Ustawienia do zmiany w każdym urządzeniu STICKER: N**; **Rozpocznij** uruchamia wsad; po naciśnięciu
    **Zatrzymaj** przycisk **Zmień wybór** wraca do formularza.

    Następnie kładź urządzenia STICKER na czytniku jedno po drugim, podnosząc każde przed położeniem następnego. Każdy
    STICKER jest najpierw odczytywany i zapisywane są tylko ustawienia, które się różnią; STICKER je zachowuje i
    uruchamia się ponownie (narzędzie nie czeka na ponowne uruchomienie). Wynik pokazuje wiersz i kolorowy sygnał:
    - **Zmienione ustawienia: N. STICKER uruchamia się ponownie.**
    - **Ma już te ustawienia.** (nic nie zapisano). Połóż STICKER ponownie, aby sprawdzić, czy ma te ustawienia.
    - **Niepotwierdzone — połóż go ponownie, aby sprawdzić.**
    - Wiersz z niepowodzeniem podaje, co poszło nie tak, i **Co zrobić: …**, na przykład gdy klucz urządzenia STICKER
      nie jest zapisany lub jest błędny, ma firmware 1.4 lub nieobsługiwaną wersję konfiguracji albo odrzuca wartość.
      Wsad jest kontynuowany z następnym urządzeniem STICKER; zatrzymuje go tylko błąd czytnika.

    Liczniki pokazują **Zmieniono N · Już ustawione N · Niepowodzenie N** (niepotwierdzony STICKER liczy się jako
    niepowodzenie). Gdy jest włączony **Dźwięk wsadu** (**Ustawienia › STICKER**, domyślnie wyłączony), każdy wynik
    odtwarza też krótki dźwięk: jeden, gdy STICKER jest gotowy (zmieniony lub już ustawiony), i inny, gdy wystąpiło
    niepowodzenie, więc nie musisz patrzeć na ekran. Każdy wynik zostaje zapisany na stronie
    [Zapisane urządzenia STICKER](#saved-stickers) (ostatni wynik urządzenia STICKER i jego dziennik zmian).
    **Eksportuj raport…** zapisuje plik CSV z numerem seryjnym, nazwą, wynikiem, nazwami zmienionych
    ustawień, identyfikatorem błędu i czasem każdego urządzenia STICKER; nigdy nie zawiera kluczy ani wartości ustawień.
- **Zastosuj szablon** zapisuje [szablon](#templates) do urządzenia STICKER leżącego na czytniku w pięciu krokach:
  **Szablon** (wybór szablonu), **Odczyt** (konfiguracji urządzenia STICKER), **Przegląd** (każde ustawienie szablonu,
  kolumny **W urządzeniu STICKER** i **Szablon**, najpierw zmienione), **Zapis** i **Wynik**. **Zapisz w urządzeniu
  STICKER** zapisuje zmienione ustawienia, a STICKER się restartuje; gdy nic się nie zmienia, nie ma czego zapisywać.
  Gdy STICKER odrzuci ustawienie, wynik je wymienia.
- **Historia** odczytuje historię pomiarów urządzenia STICKER: **Odczytaj historię** (później **Odczytaj ponownie**)
  odczytuje ją strona po stronie z postępem; **Anuluj** zatrzymuje odczyt i zachowuje dotychczas odczytane strony.
  Odczyt całej historii może potrwać kilka minut; pozostaw STICKER na czytniku. Strona pokazuje **Podsumowanie**
  (rekordy, interwał, najstarszy i najnowszy rekord, czy zegar był zsynchronizowany), wykres dla każdej rejestrowanej
  wartości i tabelę, od najnowszych (najwyżej 4000 rekordów). **Eksportuj CSV…** ją zapisuje.
- **Sloty 1-Wire** pokazuje cztery sloty czujników 1-Wire: **Odczytaj sloty** je odczytuje, **Skanuj magistralę**
  wyświetla urządzenia 1-Wire podłączone do urządzenia STICKER. **Do N** przypisuje znalezione urządzenie do slotu N
  (opuszcza ono przy tym inny slot, w którym było), **Wyczyść** opróżnia slot, **Zamień z N** zamienia dwa sąsiednie
  sloty. **Zapisz w urządzeniu** zapisuje zmienione sloty, a STICKER się restartuje; **Przywróć** odrzuca zmiany.
  Niezapisane sloty nie przepadają bez ostrzeżenia: **Wstecz**, **Odczytaj sloty**, zamknięcie karty, **Wybierz inne
  urządzenie** i zamknięcie HARDWARIO Monitor najpierw pytają: **Odrzuć** czy **Zostań**.
- **Klucze LoRaWAN** odczytuje klucze LoRaWAN urządzenia STICKER leżącego na czytniku (**Odczytaj klucze**) i zbiera
  kilka urządzeń STICKER na liście (najwyżej 100; ponowny odczyt urządzenia STICKER zastępuje jego wpis). Klucze są
  zamaskowane, dopóki nie naciśniesz **Pokaż**. **Kopiuj** kopiuje je wszystkie, **Eksportuj…** zapisuje je do pliku
  JSON, CSV lub tekstowego, **Wyczyść listę** opróżnia listę. Klucze dają dostęp do ruchu LoRaWAN urządzeń STICKER:
  eksportuj je lub kopiuj tylko po to, aby przekazać je do swojego serwera sieciowego
  ([bezpieczeństwo kluczy](#key-file-security)).
- **Zmień klucz tajny** nadaje urządzeniu STICKER nowy klucz tajny; użyj go, gdy obecny klucz mogą znać inne osoby.
- **Reset producenta** wymazuje wszystko oprócz numeru seryjnego i tokenu producenta, nadaje urządzeniu STICKER nowy
  klucz tajny i je restartuje; użyj go, gdy klucz tajny został utracony lub STICKER trafia do nowego właściciela.
  Wymaga klucza producenta urządzenia STICKER zapisanego na stronie [Zapisane urządzenia STICKER](#saved-stickers).

  Oba kreatory mają kroki **Opis**, **Potwierdzenie**, **Postęp** i **Wynik**. Nowy klucz jest zapisywany na stronie
  [Zapisane urządzenia STICKER](#saved-stickers) **przed** wysłaniem; jeśli nie można go zapisać, do urządzenia
  STICKER nic nie jest wysyłane. Wynik podaje, który klucz jest teraz ważny: nowy, stary lub jeszcze nieznany
  (zapisane urządzenia STICKER zachowują wtedy oba klucze i pokazują **Zmiana klucza niedokończona**; **Odczytaj
  informacje o urządzeniu** sprawdza STICKER). Podczas wysyłania klucza kreatora nie można anulować. Po zmianie
  klucza ponownie [wyeksportuj klucze](#backup).
- **Narzędzia debugowania** są wyświetlane tylko w [trybie](getting-started.md#modes) **Ekspert**. **Otwórz ponownie
  przejęcie** ponownie otwiera okno przejęcia urządzenia STICKER, a **Zapisz kod przejęcia** zapisuje kod przejęcia
  (32 cyfry szesnastkowe); oba najpierw pytają, a STICKER się restartuje. **Surowa konsola NFC** (**Otwórz konsolę**)
  zatrzymuje sesję STICKER i wysyła surowe ramki ISO 15693 (**Ramka do wysłania**, **Wyślij**); polecenia blokady są
  odrzucane, ponieważ na zawsze czynią tag tylko do odczytu. **Zamknij konsolę** ponownie odczytuje STICKER.

<a id="templates"></a>
### Szablony STICKER

Szablon to część konfiguracji urządzenia STICKER (podstawy LoRaWAN, interwały, czujniki, historia, alarmy; nigdy
klucze), którą stosujesz do innych urządzeń STICKER. Pliki są zgodne z aplikacją HARDWARIO Manager. Strona **Szablony
STICKER** znajduje się na pasku bocznym (także bez urządzenia STICKER) i otwiera się tak jak Ustawienia.

- **Folder** pokazuje, gdzie są przechowywane szablony; **Zmień…** wybiera inny folder, **Domyślny** wraca do
  domyślnego (także w **Ustawienia › STICKER**).
- **Nowy szablon**: wpisz nazwę w polu **Nazwa** i wybierz, skąd pochodzą wartości: **Z urządzenia STICKER** (odczytuje
  konfigurację urządzenia STICKER z otwartej karty), **Z formularza konfiguracji** (wartości ze strony
  **Konfiguracja** tej karty, także te jeszcze niezapisane), **Pusty** lub **Ciąg hex** udostępniony z aplikacji
  Manager (**Dodaj z hex**). **Importuj…** dodaje plik szablonu; szablon o tej samej nazwie zostaje zastąpiony po
  potwierdzeniu.
- Każdy szablon ma **Edytuj**, **Zmień nazwę**, **Eksportuj…**, **Kopiuj hex** i **Usuń** (najpierw pyta; plik
  zostaje usunięty z folderu).
- **Edytuj** otwiera szablon z sekcjami strony **Konfiguracja**. Szablon zawiera tylko ustawione w nim wartości:
  opróżnij liczbę, aby ją pominąć; zastosowanie szablonu zmienia tylko te ustawienia. Alarmy dodaje się i zmienia tym
  samym kreatorem co na stronie **Konfiguracja**. **Zapisz szablon** go zachowuje, **Przywróć** odrzuca zmiany;
  **Wstecz** przy niezapisanych zmianach pyta: **Odrzuć** czy **Zostań**.
- Szablon ze starszego firmware zostaje przekonwertowany; strona wyświetla, co przekonwertowano.

Aby zapisać szablon do urządzenia STICKER, użyj **Zastosuj szablon** na stronie [Narzędzia](#tools); dla wielu
urządzeń STICKER użyj **Wsad** w trybie **Zmień** z **Wypełnij z szablonu**.

<a id="unknown-sticker"></a>
### STICKER bez zapisanego klucza

Bez klucza tajnego karta pokazuje **Klucz urządzenia STICKER N nie jest zapisany** oraz to, co można odczytać bez
klucza: **Numer seryjny**, **Firmware**, **Wersja konfiguracji** i **Przejęcie** (z tokenem przejęcia, dopóki okno
przejęcia jest otwarte). **Dodaj jego klucz…** otwiera stronę [Zapisane urządzenia STICKER](#saved-stickers) z
wypełnionym numerem seryjnym; możesz też zaimportować plik zawierający ten STICKER. Następnie **Odczytaj ponownie**
otwiera strony karty.

<a id="saved-stickers"></a>
<a id="key-file"></a>
## Zapisane urządzenia STICKER

Wszystko poza numerem seryjnym i wersją firmware jest szyfrowane kluczem tajnym urządzenia. HARDWARIO Monitor
przechowuje odczytane lub dodane przez Ciebie urządzenia STICKER wraz z ich kluczami we własnej bazie na tym
komputerze. Strona **Zapisane urządzenia STICKER** znajduje się na pasku bocznym (także bez urządzenia STICKER), obok
**Szablony STICKER**.

- Tabela pokazuje **Nazwa**, **Numer seryjny**, **Etykiety**, **Firmware**, **Ostatnio widziane** i **Klucz**:
  **Klucz zapisany**, **Brak klucza** lub **Zmiana klucza niedokończona**. Wyszukuj według nazwy, numeru seryjnego lub
  etykiety; kliknij nagłówek kolumny, aby sortować.
- Każdy STICKER odczytany w aplikacji, w wierszu poleceń lub przez asystenta AI zostaje dodany, także bez klucza, aby
  można go było znaleźć i później nadać mu klucz.
- **Dodaj…** zapisuje STICKER: jego numer seryjny, nazwę, etykiety i klucz tajny (32 cyfry szesnastkowe), opcjonalnie
  klucz producenta. Klucze są zapisywane zaszyfrowane i nigdy więcej nie są wyświetlane; można je tylko zastąpić.
- **Zmień nazwę**, **Etykiety** i **Usuń…** zmieniają wybrane urządzenia STICKER. Usunięcie najpierw pyta: klucze
  również zostają usunięte, a bez klucza urządzenia STICKER nie można konfigurować przez NFC. Jeśli mogą być potrzebne,
  najpierw je wyeksportuj.
- **Dziennik zmian** wyświetla, co Monitor odczytał z wybranego urządzenia STICKER lub do niego zapisał: firmware i
  zmienione ustawienia, nigdy klucze. **Ustawienia › STICKER › Dziennik zmian** określa, jak długo wpisy są
  przechowywane (**30 dni**, **60 dni**, **90 dni** lub **Wyłączone (bez limitu wieku)**; najwyżej 200 wpisów na
  urządzenie STICKER).

**Ustawienia › STICKER** pokazuje, ile urządzeń STICKER jest zapisanych i ile z nich ma klucz (**Otwórz** otwiera
stronę), jak chronione są klucze oraz ostatni eksport z kluczami.

<a id="key-protection"></a>
### Jak chronione są klucze

Klucze w bazie są szyfrowane jednym kluczem głównym. Monitor przechowuje klucz główny w **systemowym pęku kluczy**
(Menedżer poświadczeń systemu Windows, pęk kluczy macOS, usługa Secret Service pulpitu systemu Linux, na przykład
GNOME Keyring lub KWallet). Jeśli przy tworzeniu bazy żaden pęk kluczy nie jest dostępny, przechowuje klucz główny w
pliku klucza w folderze danych Monitora, który może odczytać tylko Twoje konto użytkownika; Ustawienia i `hwio doctor`
pokazują wtedy **słabsza ochrona** (w wierszu poleceń **less protected**). **Chroń systemowym pękiem kluczy** w
**Ustawienia › STICKER** przenosi go do pęku kluczy, gdy tylko jakiś będzie dostępny.

Kluczy można używać tylko tam, gdzie można odczytać klucz główny: w Twojej sesji pulpitu na tym komputerze. W sesji
SSH lub na innym koncie użytkownika pęk kluczy może być niedostępny; Monitor wtedy zgłasza **Nie można odblokować
zapisanych kluczy urządzeń STICKER.** i nadal odczytuje to, co nie wymaga klucza. Nowy komputer, ponownie
zainstalowany system lub usunięty wpis w pęku kluczy sprawiają, że zapisanych kluczy nie da się odczytać: pozostaje
wtedy tylko Twój eksport ([kopia zapasowa](#backup)).

<a id="import-export"></a>
### Import i eksport

**Importuj…** wczytuje plik CSV w formacie aplikacji HARDWARIO Manager, na przykład jej eksport lub plik kluczy,
którego używano wcześniej:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (dziesiętnie) jest wymagany; `name`, `secret_key`, `vendor_key` (każdy po 32 cyfry szesnastkowe; dozwolone
  są `0x`, spacje, `:` i `-`) oraz `tags` (rozdzielone `;`) są opcjonalne. Pozostałe kolumny są ignorowane.
- Zanim cokolwiek zostanie zmienione, import pokazuje, co by zrobił: **Nowe: N · Zaktualizowane: N · Bez zmian: N ·
  Pominięte: N**, wiersze, których nie może użyć, i dlaczego, oraz zapisane urządzenia STICKER, dla których plik ma
  inny klucz. Dla nich wybierz jednorazowo dla całego importu: **Zachowaj zapisane klucze** (wybrane domyślnie) lub
  **Użyj kluczy z pliku** (zastąpiony klucz zostaje zachowany jako poprzedni klucz). Brak nazwy lub klucza w pliku
  nigdy nie usuwa zapisanych; etykiety są dodawane.
- **Eksportuj…** zapisuje plik CSV `saved-stickers-<date>.csv`, który aplikacja Manager może zaimportować: **Bez
  kluczy** (domyślnie) lub **Z kluczami**, **Klucze producenta** (wyłączone) i **Etykiety** (włączone), wszystkich
  zapisanych urządzeń STICKER lub wybranych.

Gdy HARDWARIO Monitor 2.1 zostanie uruchomiony po raz pierwszy, a we wcześniejszej wersji był wybrany plik kluczy,
zaimportuje ten plik jednorazowo do pustej bazy i to zgłosi. Sam plik nie zostaje zmieniony; możesz go usunąć, gdy
masz eksport z kluczami w bezpiecznym miejscu.

<a id="backup"></a>
### Kopia zapasowa

Baza jest jedyną kopią kluczy na tym komputerze. Zachowaj kopię: **Eksportuj…** z zaznaczonymi **Z kluczami** i
**Klucze producenta** oraz wszystkimi zapisanymi urządzeniami STICKER. Ustawienia i `hwio doctor` przypominają, gdy od
ostatniego takiego eksportu dodano lub zmieniono klucze. Aby przywrócić klucze, zaimportuj plik na nowym komputerze.

<a id="key-file-security"></a>
**Eksport z kluczami zawiera klucze tajne w postaci jawnego tekstu.** Każdy, kto ma ten plik, może konfigurować lub
resetować Twoje urządzenia. Przechowuj go na zaszyfrowanym dysku, nie wysyłaj go e-mailem i przekazuj go tylko osobom,
które zarządzają urządzeniami. Monitor nigdzie indziej nie zapisuje kluczy: ani w logach, ani w raportach
diagnostycznych, ani w dzienniku zmian, ani w wyjściu `--json`, ani w narzędziach MCP.

Ta sama ostrożność dotyczy plików z **Klucze LoRaWAN** (**Eksportuj…**, **Kopiuj**): zawierają klucze LoRaWAN w
postaci jawnego tekstu. Szablony i eksporty konfiguracji z aplikacji pomijają klucze. W wierszu poleceń
`hwio sticker config get` ukrywa klucze LoRaWAN, chyba że dodasz `--with-keys`; `--out FILE` zapisuje je w eksporcie
konfiguracji, aby `hwio sticker config set --from FILE` mógł ponownie zastosować plik. Chroń taki plik tak samo jak
klucze.

<a id="command-line"></a>
## Wiersz poleceń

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

Wiersz poleceń używa tych samych [zapisanych urządzeń STICKER](#saved-stickers) co aplikacja. Klucze nigdy nie są
podawane jako argumenty (zachowałaby je historia powłoki): `hwio sticker db add SERIAL --secret-key-file FILE`
odczytuje klucz z pliku lub, z `-`, ze standardowego wejścia.

Ustawienia mają nazwy `<section>.<name>` jak w firmware STICKER (`hwio sticker config get` je wyświetla). Bez `--save`
zmiany pozostają przygotowane do następnego restartu; `--save` je zapisuje, a STICKER się restartuje. Monitor czeka,
aż znów odpowie (do około dwóch minut); pozostaw STICKER na czytniku albo podnieś go i połóż z powrotem, gdy wiersz
poleceń lub aplikacja o to poprosi ([dlaczego](#lift-and-replace)).

Polecenia, które restartują, resetują lub zmieniają klucze, pytają o potwierdzenie przed wykonaniem; w skryptach dodaj
`--yes`. Wszystkie polecenia opisuje [Wiersz poleceń](../en/cli.md#sticker-over-nfc-hwio-sticker).

<a id="trouble"></a>
## Gdy coś nie działa

| Komunikat | Co zrobić |
|---|---|
| The smart-card service (PC/SC) is not available. | Linux: zainstaluj `pcscd` i `libccid`, odłącz i ponownie podłącz czytnik, uruchom `hwio doctor`. |
| No NFC reader is connected. | Podłącz czytnik; w systemie Linux odłącz go i podłącz ponownie po zainstalowaniu `libccid`. |
| No STICKER on the reader. | Połóż STICKER płasko na czytniku, anteną w dół; odczekaj kilka sekund. |
| The STICKER does not respond. | Sprawdź baterię; po jej włożeniu odczekaj kilka sekund. |
| This STICKER runs firmware 1.4 … | [Zaktualizuj firmware przez J-Link](sticker-firmware.md) (**Aktualizuj przez J-Link…** w aplikacji) lub użyj aplikacji Manager na Androidzie. |
| The STICKER firmware does not answer. | Firmware 2.0 się zawiesił: wyjmij baterię, włóż ją ponownie i połóż STICKER z powrotem na czytniku. |
| The STICKER was not lifted and placed back. | Podnieś STICKER, gdy aplikacja lub wiersz poleceń o to poprosi, połóż go z powrotem i spróbuj ponownie. |
| The STICKER was moved away from the reader. | Pozostaw go na czytniku. Jeśli leżał na nim cały czas, odłącz czytnik i podłącz go ponownie. |
| The STICKER rejected the command. | Zapisany klucz nie jest kluczem urządzenia. Sprawdź klucz na stronie [Zapisane urządzenia STICKER](#saved-stickers). |
| The STICKER did not answer. | Spróbuj ponownie; jeśli to się powtarza, sprawdź klucz. |
| There is no key for this STICKER. | Dodaj jego klucz na stronie [Zapisane urządzenia STICKER](#saved-stickers) lub zaimportuj plik, który go zawiera. |
| The database of saved STICKERs cannot be opened. | Uruchom `hwio doctor` (**Saved STICKERs**). Przywróć dane z ostatniego [eksportu z kluczami](#backup). |
| The saved STICKER keys cannot be unlocked. | Uruchom Monitor w swojej sesji pulpitu albo ponownie zaimportuj wyeksportowane klucze ([jak chronione są klucze](#key-protection)). |
