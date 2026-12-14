# Aktualizacja firmware STICKER

[Dokumentacja](index.md) › Aktualizacja firmware STICKER

> Dostępne od HARDWARIO Monitor 2.1.

STICKER nie ma bootloadera, więc jego firmware nie można zaktualizować przez NFC ani drogą radiową. HARDWARIO Monitor
wgrywa go przez SEGGER J-Link podłączony do złącza SWD urządzenia STICKER. Wgrywanie zachowuje numer seryjny, klucze i
konfigurację urządzenia STICKER.

Do konfiguracji urządzenia STICKER (informacje, polecenia, konfiguracja) użyj zamiast tego czytnika NFC: zobacz
[STICKER przez NFC](sticker-nfc.md).

<a id="not-verified"></a>
> **Jeszcze niezweryfikowane na prawdziwym urządzeniu STICKER.** Wgrywanie firmware do urządzenia STICKER w HARDWARIO
> Monitor zostało przetestowane tylko na symulowanym sprzęcie. Na prawdziwym urządzeniu STICKER nie potwierdzono
> jeszcze: drugiej próby połączenia, w której J-Link trzyma linię resetu („connect under reset”), 60-sekundowego okna
> na wybudzenie uśpionego urządzenia STICKER ([poniżej](#sleeping-sticker)) oraz tego, że wgrywanie z HARDWARIO
> Monitor zachowuje numer seryjny i klucze (HARDWARIO potwierdziło to dla wgrywania za pomocą J-Link Commander).

<a id="what-you-need"></a>
## Co jest potrzebne

- SEGGER J-Link i J-Link Software ([Instalacja](install.md#segger-j-link-software)).
- Kabel do **10-pinowego złącza SWD JP1** urządzenia STICKER (raster 1,27 mm, pin 1 = VDD).
- **Naładowana bateria** w urządzeniu STICKER: J-Link pobiera napięcie zasilania urządzenia STICKER z pinu 1, więc
  STICKER musi być zasilany.

Przed wgrywaniem zamknij inne programy korzystające z J-Link (na przykład J-Link Commander): z J-Link może naraz
korzystać tylko jeden program.

<a id="flash-in-the-app"></a>
## Wgrywanie w aplikacji desktopowej

1. W karcie **Nowe urządzenie** wybierz **Połącz przez** › **J-Link**, wybierz programator, w sekcji **Urządzenie**
   wybierz **STICKER** i naciśnij **Połącz**. Karta ma strony **Konsola** i **Wgraj FW**. Jeśli **Połącz przez** nie
   oferuje **J-Link**, włącz go w **Ustawienia › Ogólne › J-Link**
   ([Włączanie i wyłączanie J-Link](getting-started.md#jlink)).

   Z karty STICKER [czytnika NFC](sticker-nfc.md#sticker-tab) przycisk **Zaktualizuj firmware przez J-Link…** na
   stronie **Informacje** (lub **Aktualizuj przez J-Link…**, gdy STICKER ma firmware 1.4) otwiera nową kartę na
   stronie **Połącz przez J-Link** ze wstępnie wybranym **STICKER** i kreatorem połączenia, którego krok **Kabel**
   pokazuje podłączenie urządzenia STICKER.
2. Otwórz stronę **Wgraj FW**. Krok 1 ma jedną kartę, **Firmware STICKER**:
   - Wstępnie wybrany jest **STICKER 2.0.0 (zalecane)**: firmware wydania z
     [hardwario/sticker-firmware](https://github.com/hardwario/sticker-firmware). Przy pierwszym użyciu zostaje
     pobrany, sprawdzony pod kątem sumy SHA-256 i zachowany w pamięci podręcznej.
   - W [trybie](getting-started.md#modes) **Ekspert** lista oferuje także **STICKER debug 2.0.0** (z konsolą przez
     J-Link) i **STICKER provisioning 2.0.0**.
   - **Użyj własnego pliku…** przyjmuje plik `.hex` lub plik `.bin` z adresem początkowym (domyślnie `0x08000000`).

   Karta zawsze informuje **Wgrywanie zachowuje numer seryjny, klucze i konfigurację urządzenia STICKER.**, a odnośnik
   **Aktualizacja z firmware 1.4? ↗** prowadzi do [listy kontrolnej poniżej](#updating-from-firmware-1-4).
3. Naciśnij **Wgraj**. Postęp pokazuje poszczególne kroki; gdy STICKER śpi, zobacz
   [Uśpiony STICKER](#sleeping-sticker).
4. Wynik brzmi na przykład **Do urządzenia STICKER wgrano 2.0.0.** oraz **Odłącz J-Link i włóż baterię ponownie:
   z podłączonym programatorem STICKER nie może przejść w uśpienie i rozładowuje baterię.**

Wgrywanie wymazuje tylko te strony pamięci flash, do których zapisywany jest nowy firmware. Ostatnie 16 KiB pamięci
flash (`0x0803C000`–`0x0803FFFF`) zawiera numer seryjny, klucz tajny, token przejęcia, klucze LoRaWAN i konfigurację;
HARDWARIO Monitor nigdy ich nie zapisuje podczas wgrywania. Plik z danymi w tym zakresie zostaje odrzucony z
komunikatem „Ten plik nadpisałby tożsamość i ustawienia urządzenia STICKER (0x0803C000-0x0803FFFF). Użyj obrazu
firmware STICKER.” ([`firmware.out_of_range`](troubleshooting.md#firmware.out_of_range)). Dla urządzenia STICKER nie
ma opcji **Najpierw wymaż cały układ**.

Plik firmware nie zawiera informacji o wersji, więc HARDWARIO Monitor nie potrafi odróżnić starszego firmware od
nowszego. Wgrywaj tylko firmware przeznaczony dla Twojego urządzenia STICKER; powrót z 2.0.0 do starszej wersji nie
jest obsługiwany.

Firmware wydania nie ma konsoli. Konsolę mają tylko firmware debug i provisioning, na stronie **Konsola**; HARDWARIO
Monitor ukrywa tam wartości poufne (klucze i tokeny), które firmware wypisuje.

<a id="sleeping-sticker"></a>
## Uśpiony STICKER

STICKER z firmware wydania przez większość czasu śpi i wtedy nie odpowiada na J-Link. Gdy pierwsze połączenie się nie
powiedzie, HARDWARIO Monitor próbuje jeszcze raz, a J-Link trzyma przy tym linię resetu. Jeśli STICKER nadal nie
odpowiada, strona informuje:

**STICKER śpi. Wyjmij baterię i włóż ją ponownie — Monitor będzie próbował przez 60 sekund.**

wraz z **Kolejne próby jeszcze przez N s** i **Anuluj**. Wyjmij baterię, włóż ją ponownie, a wgrywanie rozpocznie się,
gdy tylko STICKER odpowie. Gdy 60 sekund minie bez odpowiedzi, wgrywanie kończy się błędem
[`target.connect_failed`](troubleshooting.md#target.connect_failed): sprawdź kabel i baterię i spróbuj ponownie.

W ten sam sposób można pomóc urządzeniu STICKER, którego firmware się zawiesił (nie reaguje już przez NFC ani drogą
radiową): wgraj go ponownie. Numer seryjny, klucze i konfiguracja pozostają.

Po wgraniu **odłącz J-Link i włóż baterię ponownie**. Dopóki programator jest podłączony, STICKER nie może przejść w
uśpienie i rozładowuje baterię.

<a id="updating-from-firmware-1-4"></a>
## Aktualizacja z firmware 1.4

Firmware 2.0 zmienia sposób konfiguracji urządzenia STICKER. Zanim zaktualizujesz STICKER z firmware 1.4, przejdź
przez tę listę:

- [ ] **Zaktualizuj aplikację HARDWARIO Manager** w telefonie razem z firmware. HARDWARIO Monitor odczytuje i
      konfiguruje STICKER przez NFC tylko z firmware 2.0 lub nowszym.
- [ ] **Zachowane:** numer seryjny, klucz tajny oraz tożsamość i klucze LoRaWAN (DevEUI, AppKey). STICKER nie musi
      być ponownie provisionowany.
- [ ] **Przywrócone do wartości domyślnych:** ustawienia kontroli łącza radiowego (link check) i funkcje pinów GP.
      Ustaw je ponownie na [stronie Konfiguracja](sticker-nfc.md#configuration-page).
- [ ] **Do ponownego ustawienia:** reguły alarmów, typy czujników 1-Wire i kanały historii (**Rejestrowane
      wartości**).
- [ ] **Zapisana historia zostanie utracona:** po aktualizacji historia zaczyna się od zera. Przed aktualizacją
      odczytaj, czego potrzebujesz.
- [ ] **Stare rekordy NFC:** pamięć NFC nadal zawiera rekordy zapisane przez firmware 1.4, w tym token przejęcia
      w postaci jawnego tekstu, dopóki nie zostaną wyczyszczone. Firmware 2.0 nie usuwa ich sam. W firmware debug
      czyści je polecenie konsoli `nfc clear`; HARDWARIO Monitor nie ma do tego osobnej funkcji.
- [ ] **Bez powrotu:** powrót z 2.0.0 do 1.4 nie jest obsługiwany.

<a id="maintenance"></a>
## Konserwacja

**Konserwacja — STICKER** na dole strony **Wgraj FW** oferuje, zależnie od [trybu](getting-started.md#modes):

| Akcja | Działanie | Tryb | Pyta najpierw |
|---|---|---|---|
| **Reset** | Restartuje STICKER | każdy tryb | nie |
| **Wymaż firmware (zachowuje tożsamość)** | Wymazuje firmware (`0x08000000`–`0x0803BFFF`); numer seryjny, klucze i konfiguracja pozostają | Zaawansowany, Ekspert | nie |
| **Wymaż wszystko (stan fabryczny)…** | Wymazuje cały układ | Ekspert | tak, wpisaniem słowa |

**Wymaż wszystko (stan fabryczny)…** przywraca STICKER do czystego stanu fabrycznego. Wymazuje **numer seryjny**,
**klucz tajny**, **token przejęcia**, **klucze LoRaWAN**, **konfigurację** i **firmware**. Tylko HARDWARIO może
ponownie provisionować STICKER; tego nie można cofnąć. Pytanie prosi o wpisanie słowa **wymazać**, zanim będzie można
nacisnąć **Wymaż wszystko** (w innym języku aplikacji jest to słowo w tym języku; pytanie je pokazuje).

STICKER z ochroną przed odczytem nie może być jeszcze odblokowany przez HARDWARIO Monitor: odblokowanie układu STM32WL
nie zostało zweryfikowane na prawdziwych układach. Aplikacja nie oferuje **Odblokuj**, a wiersz poleceń kończy się
błędem [`target.unlock_not_available`](troubleshooting.md#target.unlock_not_available). Firmware 2.0.0 nie włącza
ochrony przed odczytem; jeśli Twój STICKER mimo to jest chroniony, skontaktuj się ze wsparciem HARDWARIO.

<a id="command-line"></a>
## Wiersz poleceń

To samo w wierszu poleceń, za pomocą `hwio sticker app` (polecenia J-Link; `hwio sticker` bez `app` komunikuje się
ze STICKER przez NFC):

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

`--wait-for-wake` przyjmuje od 0 do 300 sekund (domyślnie 60). Wszystkie opcje opisuje
[Wiersz poleceń](../en/cli.md#sticker-app).

<a id="ai-assistants-mcp"></a>
## Asystenci AI (MCP)

Asystent AI połączony przez [MCP](../en/mcp.md) może wgrać firmware do urządzenia STICKER przez J-Link (także
przygotowane wydanie STICKER 2.0.0), zresetować je i wymazać jego firmware z zachowaniem tożsamości, za każdym razem
po Twojej zgodzie, tak jak w przypadku CHESTER. Nie może:

- wymazać całego układu ani go odblokować: takie żądania są odrzucane, zanim padnie jakiekolwiek pytanie;
- odczytać ostatnich 16 KiB pamięci flash, w których STICKER przechowuje swój numer seryjny, klucze i konfigurację;
- zobaczyć wartości poufnych w konsoli firmware debug: są ukryte, a polecenia ustawiające klucz, token lub numer
  seryjny albo wymazujące ustawienia urządzenia STICKER nie są wysyłane.

Szczegóły opisuje [Serwer MCP](../en/mcp.md#allowing-changes).
