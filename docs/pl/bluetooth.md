# Bluetooth LE

[Dokumentacja](index.md) › Bluetooth LE

CHESTER udostępnia swoją powłokę poleceń przez Bluetooth LE (Nordic UART Service). HARDWARIO Monitor łączy się z
nią w aplikacji desktopowej i z wiersza poleceń za pomocą `hwio ble`; nie jest potrzebny J-Link ani kabel.

Powłoka przez Bluetooth działa jak konsola przez J-Link: wysyłasz polecenia i czytasz ich odpowiedzi, a komunikaty
logu wysyłane przez firmware pojawiają się jako wiersze logu.

## W aplikacji desktopowej

1. Otwórz nową kartę (<kbd>Ctrl</kbd>+<kbd>T</kbd>) i przełącz **Connect via** (połącz przez) na **Bluetooth**.
   Aplikacja zapamiętuje ten wybór dla następnej karty.
2. Lista pokazuje pobliskie urządzenia CHESTER, od najsilniejszego sygnału, i odświeża się samoczynnie. Sygnał jest
   uśredniany przez kilka sekund, a urządzenie przesuwa się wyżej tylko wtedy, gdy jest wyraźnie silniejsze (o 6 dB),
   dzięki czemu lista pozostaje stabilna; gdy wskaźnik myszy jest nad listą (lub wiersz ma fokus klawiatury),
   kolejność w ogóle się nie zmienia, a nowe urządzenia są dodawane na końcu. Można ją filtrować po nazwie albo
   zaznaczyć **Show all devices** (pokaż wszystkie urządzenia), aby zobaczyć wszystkie urządzenia Bluetooth (najpierw
   urządzenia CHESTER). Urządzenie używane w innej karcie jest oznaczone **In use (tab N)**; jego wybranie przełącza
   na tę kartę. Urządzenie używane przez inny program jest oznaczone **In use by another program** i nie można go
   wybrać.
3. Wybierz urządzenie i naciśnij **Connect** (połącz) (albo kliknij je dwukrotnie lub naciśnij <kbd>Enter</kbd>).

Karta działa jak karta J-Link: konsola z podpowiedziami, historią, wyszukiwaniem, plikami wsadowymi i plikami konsoli
([Konsola](console.md)). Panel logu pojawia się tylko wtedy, gdy urządzenie wysyła komunikaty logu. Różnice:

- Wgrywanie firmware wymaga J-Link: **Flash** jest w karcie Bluetooth nieaktywny. Aby wgrać firmware do urządzenia,
  otwórz kartę J-Link.
- **Auto-reconnect** znajduje się w menu **⋯** na pasku urządzenia i jest domyślnie wyłączone; aplikacja zapamiętuje
  je dla każdego urządzenia.
- Pierwsze połączenie z urządzeniem, które nie jest jeszcze sparowane, wyświetla **Waiting for pairing — enter the
  passkey in the system dialog** (czekanie na parowanie — wpisz passkey w oknie systemowym), a w razie potrzeby
  **Pair** (sparuj) (Linux, Windows). Zobacz [Parowanie](#parowanie).
- Jeśli nie można znaleźć urządzenia, **Choose another device** (wybierz inne urządzenie) wraca do listy.

Aplikacja uruchamia Bluetooth dopiero przy pierwszym otwarciu widoku Bluetooth, więc w macOS prosi o dostęp do
Bluetooth dopiero wtedy.

## Wyszukiwanie urządzenia (wiersz poleceń)

```sh
hwio ble scan
```

Skanowanie trwa 5 sekund (`--timeout S`, od 1 do 60) i wyświetla pobliskie urządzenia CHESTER: te, których
rozgłaszana nazwa zawiera `CHESTER`. `--all` wyświetla wszystkie urządzenia Bluetooth.

Każde urządzenie ma **ID**:

- Linux i Windows: jego adres Bluetooth, na przykład `F1:22:33:44:55:66`.
- macOS: UUID, który macOS przypisuje urządzeniu. Nie jest to adres Bluetooth i jest ważny tylko na danym Macu.

## Połączenie (wiersz poleceń)

Wybierz urządzenie po jego ID (`-a`) lub po części nazwy (`--name`, bez rozróżniania wielkości liter; pasować musi
dokładnie jedno urządzenie znalezione 5-sekundowym skanowaniem):

```sh
hwio ble console -a F1:22:33:44:55:66      # interactive console
hwio ble console --name "CHESTER Clime"
hwio ble command -a F1:22:33:44:55:66 "info show"
```

Nawiązanie połączenia może potrwać do 30 sekund; nieudane próby są w tym czasie ponawiane. `ble command` wypisuje
odpowiedź i kończy działanie przy znaku zachęty powłoki lub po `-t` sekundach (domyślnie 3).

W konsoli interaktywnej <kbd>F4</kbd> łączy ponownie, a <kbd>Ctrl</kbd>+<kbd>C</kbd> w pustym wierszu lub
<kbd>Ctrl</kbd>+<kbd>D</kbd> kończy działanie. Z `--auto-reconnect` konsola łączy się ponownie po zerwaniu łącza,
dopóki urządzenie jest w zasięgu. Konsola zapisuje plik konsoli i prowadzi historię poleceń, tak jak konsola przez
J-Link ([Konsola](console.md#pliki-konsoli)).

Z urządzeniem może być połączony tylko jeden program. Jeśli połączony jest z nim inny `hwio`, pojawi się błąd
[ble.in_use_by_other_process](troubleshooting.md#ble.in_use_by_other_process).

<a id="pairing"></a>
## Parowanie

CHESTER chroni swoją powłokę Bluetooth kluczem dostępu (passkey), więc komputer musi się z nim jednorazowo sparować
(utworzyć powiązanie, bond). Passkey to 123456, chyba że zmieniono go podczas konfiguracji urządzenia. HARDWARIO
Monitor nigdy nie przechowuje passkey i nigdy nie zapisuje go w logu.

| System | Sposób |
|---|---|
| Linux | Przy pierwszym połączeniu, przyciskiem **Pair** w aplikacji lub za pomocą `hwio ble pair -a ID`. HARDWARIO Monitor sam pyta o passkey: aplikacja wyświetla okno **Bluetooth pairing** (parowanie Bluetooth), `hwio` pyta w terminalu lub przyjmuje `--passkey N`. |
| Windows | Przy pierwszym połączeniu, przyciskiem **Pair** w aplikacji lub za pomocą `hwio ble pair -a ID`. Windows pyta o passkey. |
| macOS | Tylko przy pierwszym połączeniu; macOS pyta o passkey. `hwio ble pair` i **Pair** nie są dostępne w macOS. |

Gdy urządzenie czeka na passkey, wpisz go w ciągu 60 sekund. Połączenie czeka na sparowanie do 65 sekund.

**Linux: okno passkey.** Przy pierwszym połączeniu z urządzeniem, które nie jest sparowane, aplikacja najpierw paruje
i wyświetla okno **Bluetooth pairing** (parowanie Bluetooth) z polem passkey wypełnionym wartością 123456. Zmień ją,
jeśli passkey Twojego urządzenia został zmieniony, a następnie kliknij **Pair** (sparuj). **Cancel** (anuluj) kończy
parowanie ([ble.pairing_failed](troubleshooting.md#ble.pairing_failed), „Parowanie zostało anulowane.”); **Pair**
w panelu błędu uruchamia je ponownie. Ustawienia Bluetooth środowiska graficznego nie muszą być otwarte.

**Linux: wiersz poleceń.** `hwio ble pair`, `hwio ble console` i `hwio ble command` pytają w terminalu, gdy urządzenie
trzeba sparować:

```text
$ hwio ble pair -a F1:22:33:44:55:66
Pairing with CHESTER-ABC123 (F1:22:33:44:55:66)...
Passkey for CHESTER F1:22:33:44:55:66 [123456]:
Paired.
```

Enter akceptuje wartość w nawiasach kwadratowych. W skryptach, z `--json` lub bez terminala `hwio` nigdy nie pyta: podaj
passkey za pomocą `--passkey N` (na przykład `hwio ble pair -a F1:22:33:44:55:66 --passkey 123456`), w przeciwnym razie
parowanie kończy się błędem [ble.pairing_failed](troubleshooting.md#ble.pairing_failed) z sugestią „Run again with
--passkey N.”. `hwio mcp` również nigdy nie pyta.

**Jeśli parowanie się nie uda.** Błędny passkey lub urządzenie, które nadal ma powiązanie z innym komputerem, kończy się
od razu błędem [ble.pairing_failed](troubleshooting.md#ble.pairing_failed); aplikacja oferuje **Pair**, aby spróbować
ponownie. Jeśli urządzenie było wcześniej sparowane z innym komputerem, usuń je tam lub zresetuj jego powiązanie, a
jeśli passkey został zmieniony w urządzeniu, usuń urządzenie w systemowych ustawieniach Bluetooth i sparuj je ponownie.

**Stare parowanie na tym komputerze.** Gdy ten komputer jest nadal sparowany z urządzeniem, ale urządzenie już tego
parowania nie zna (na przykład po aktualizacji firmware), połączenie kończy się błędem
[ble.pairing_failed](troubleshooting.md#ble.pairing_failed): *Ten komputer ma nadal stare parowanie z urządzeniem, ale
urządzenie już go nie akceptuje.* Usuń urządzenie w systemowych ustawieniach Bluetooth, a następnie połącz się
ponownie; aplikacja sparuje je od nowa. Połączenie nie jest ponawiane i aplikacja nie łączy się ponownie sama. Tylko
Linux i Windows: w macOS aplikacja nie widzi, czy komputer jest sparowany.

**Jeśli połączenie się nie uda.** Przy błędach [ble.connect_failed](troubleshooting.md#ble.connect_failed) i
[ble.no_pairing_agent](troubleshooting.md#ble.no_pairing_agent) panel błędu wymienia, co sprawdzić: czy urządzenie
jest w zasięgu i włączone, czy jest połączone z telefonem lub innym komputerem, a jeśli było wcześniej sparowane z tym
komputerem, aby usunąć je w systemowych ustawieniach Bluetooth i połączyć się ponownie. **Help me fix this** (pomóż mi
to rozwiązać) otwiera kreator rozwiązywania problemów na temacie **Bluetooth**.

**Linux bez własnego agenta parowania aplikacji.** HARDWARIO Monitor rejestruje w BlueZ własnego agenta parowania. Jeśli
nie może (brak systemowej magistrali D-Bus, na przykład w piaskownicy), o passkey pyta jak dotąd agent środowiska
graficznego; niektóre środowiska graficzne (GNOME) pytają tylko wtedy, gdy ich ustawienia Bluetooth są otwarte. Jeśli
nic nie zapyta, pojawi się błąd [ble.no_pairing_agent](troubleshooting.md#ble.no_pairing_agent). Sparuj urządzenie
w systemowych ustawieniach Bluetooth lub za pomocą `bluetoothctl`:

```text
$ bluetoothctl
[bluetooth]# agent KeyboardOnly
[bluetooth]# default-agent
[bluetooth]# pair F1:22:33:44:55:66
```

## Uprawnienia i adapter

- **Linux:** Bluetooth korzysta z BlueZ. Jeśli usługa nie działa, uruchom ją poleceniem
  `sudo systemctl start bluetooth`.
- **macOS:** przy pierwszym skanowaniu macOS poprosi o dostęp do Bluetooth: w aplikacji dla HARDWARIO Monitor,
  w wierszu poleceń dla aplikacji, z której uruchamiasz `hwio` (zwykle Terminal). Jeśli odmówiono, zezwól na dostęp
  w **System Settings → Privacy & Security → Bluetooth** (**Ustawienia systemowe → Prywatność i ochrona →
  Bluetooth**); w aplikacji komunikat o błędzie oferuje **Open Privacy settings**.
- **Wszystkie systemy:** włącz adapter Bluetooth. `hwio doctor` pokazuje, czy jest gotowy.

## JSON

Z `--json` polecenie `ble scan` wypisuje urządzenia, a `ble console` wypisuje jeden wiersz JSON na każdy wiersz
konsoli, tak jak konsola przez J-Link ([Wiersz poleceń](../en/cli.md#json-output)).
