# Test na goglach z firmware 01.00.1600: A/B dekodera analogowego (tryb „try” z v0.5.3)

> **Wersja:** instrukcja jest dla **v0.5.3-alpha** (zalecana dla 01.00.1600). Od v0.5.2 różni się tylko poprawką
> `end`/`remove` w programie Shramko Goggles Link 1.7.1 (panel analogowy). Uruchamianie `analog_menu.ps1` z
> rozpakowanego folderu, jak w tej instrukcji, działa tak samo jak w v0.5.2. Paczka tinkerglass i dekoder
> `analog_view` są te same, więc wszystkie sumy SHA-256 w tej instrukcji się nie zmieniają. Plik wydania
> `analog-v0.5.3-alpha.zip`: 1 739 079 bajtów, SHA-256
> `353f5c73f99653db5be635d791ed8f4f549773292365f5a72927bea47f419ecc` (sprawdziliśmy u siebie). Inna suma: nie rozpakowuj.

Zestaw dla pilota. Krok po kroku, po polsku. Gogle: DJI Goggles 3 (`e3t_zv902`), firmware **01.00.1600**, na których
jest **zainstalowany Visor** (zamknięty, płatny mod analogowy). Z Visorem robisz tylko część 0 i część A; część B
(tinkerglass „try”) tylko na goglach **bez** zainstalowanego Visora (zasada 3a). Komputer: Windows, PowerShell (jak w release v0.5.3)
oraz Git Bash (do skryptu kontrolnego i do testu A).

## Najpierw zasady (nie do negocjacji)

1. **Gogle mają działać po teście.** Jeżeli coś wygląda inaczej niż w tej instrukcji: stop, wyłącz gogle, wyślij nam
   pliki (część C). Nie próbuj niczego „naprawiać” na własną rękę.
2. **Visora nie ruszamy.** Nie odinstalowujemy, nie nadpisujemy, nie przenosimy i nie zmieniamy żadnego pliku Visora.
   **Nasz dekoder ani tinkerglass nigdy nie działają, gdy Visor jest aktywny** (wspólne radio i wspólna płaszczyzna
   obrazu). Nie wiemy, jakie pliki ma Visor ani jak jest zainstalowany. Dlatego każdy test zaczyna się od odczytu
   „śladu” gogli (część 0) i ten odczyt powtarzamy przed i po każdym kroku.
3. **Jeżeli Visor używa tinkerglass albo tych samych plików startowych co my, test z dronem jest niemożliwy.** Skrypt
   kontrolny mówi wtedy `GATE: STOP`. Kończymy w tym miejscu. To nie jest błąd, tylko odpowiedź.
3a. **Część B (tinkerglass „try”) tylko na goglach bez zainstalowanego Visora.** Publiczne źródła (stan 14.12.2026)
   mówią zgodnie „jeden mod naraz” (FPV Know-It-All), a jeden użytkownik IntoFPV opisuje, że Visor blokuje innym
   narzędziom root przez ADB i nie działa obok innych modów (relacja niepotwierdzona przez Visor). Visor nie ujawnia,
   jakie pliki zmienia, a jego wyłącznik w menu dotyczy pojedynczego pluginu, nie całego Visora. Z zainstalowanym
   Visorem robisz więc **tylko część 0 (odczyt) i część A (bench na PC)**. Czy odinstalować Visora (na stronie Visora:
   Device Management → Remove; ponowna instalacja może wymagać zgody Visora, a forum wspomina limit ok. 4
   deinstalacji), decydujesz Ty; ta instrukcja tego nie wymaga i tego nie opisuje. Źródła: Dodatek 3.
4. **Nie latamy.** README v0.5.3 mówi wprost: „Alpha, bench only, never to fly”. Dron w tym teście **stoi albo jest
   niesiony w ręku, bez śmigieł**. Nikt nie lata, patrząc w te gogle w trybie ANALOG.
5. **Żadnego odblokowywania mocy, regionu ani „FCC”.** Gogle tylko odbierają analog. Odblokowanie mocy nadawania jest
   w Polsce i w UE nielegalne i zapisuje konfigurację regionu. Nie jest częścią tego projektu i nie opisujemy go.
6. **Binarki tylko z własnej kompilacji.** Nie uruchamiaj na goglach żadnego pliku, który ktoś Ci przysłał. Każdy
   plik, który sam zbudujesz, sprawdzasz SHA-256 (tu podajemy, jaki wynik ma wyjść).
7. **Jedno urządzenie adb.** Do komputera podłączone są tylko gogle. Skrypty odmawiają pracy, gdy widzą więcej niż jedno
   urządzenie albo model inny niż dokładnie `e3t_zv902`.

### Oznaczenia przy krokach

- **[RADIO: nie]** krok nie używa radia 5,8 GHz gogli. **[RADIO: odbiór]** gogle odbierają analog 5,8 GHz.
  **[RADIO: VTX drona]** nadaje nadajnik video drona (Twój sprzęt, Twoja moc: najniższa, 25 mW).
- **[ZAPIS: nie]** krok tylko czyta. **[ZAPIS: …]** krok coś zapisuje na goglach; zawsze piszemy co i jak to cofnąć.
- **[PC]** krok tylko na komputerze, gogle niepotrzebne.

## Co da się sprawdzić na 1600, a czego nie (uczciwie)

- Na 1600 obraz analogowy daje **tinkerglass z release v0.5.3**, tryb **„try”** (tymczasowy). Dekoder to plik
  `mods/analog/bin/analog_view` z paczki tinkerglass (SHA-256
  `262c413d878f1f325703dd8044d25b327832369810c14617c23ddb4892d04a5c`, 160856 bajtów). Jego źródło to
  `release/v0.4/source/tinkerglass-analog/view/*.c` (`fm_cvbs_demod.c`, `settings.c`, …). Sprawdziliśmy to: z tych
  źródeł, kompilatorem Android NDK r27d, wychodzi plik bajt w bajt taki sam (dodatek 2).
- **Test A/B na goglach dotyczy jednego ustawienia: „Click filter”** (`Single samples` kontra `Phase impulses`). To
  jest punkt B7 przeglądu DSP: filtr „Single samples” (w kodzie `CVBS_CLICK_SPIKES`) w symulacji dawał 1,5–6 razy więcej
  białych i czarnych kropek. Od v0.5.2 domyślne jest już `Phase impulses`, więc test sprawdza w powietrzu, czy to
  prawda także na Twoim sprzęcie. To ustawienie zmienia się w menu gogli, bez nowego pliku.
- **Poprawki S5 (synchronizacja), „rank 11” (atan + krok Newtona) i filtr luma zależny od CNR wymagają nowej binarki.**
  Release v0.5.3 odrzuca każdy plik inny niż oryginalny (sprawdza SHA-256 paczki, plików w paczce i kopii `tgd` na goglach). Bezpiecznej i
  sprawdzonej drogi podmiany dekodera w trybie „try” nie ma. **Te poprawki nie są częścią tego testu.** Możesz za to
  sam sprawdzić, że oryginalny dekoder powstaje z naszych źródeł (dodatek 2, tylko PC).
- **Kolor na żywo (colour-live) i poprawki dec7/OWNLVL z v0.3.1 nie dadzą się przetestować w powietrzu na 1600.**
  Działają tylko w ścieżce `cvbs_stream` z v0.3.1, a ta działa wyłącznie na firmware 01.00.1400. Na 1600 możesz
  jedynie zmierzyć obciążenie procesora przez dekoder koloru na nagraniu, bez radia (część A).

---

## Część 0. Przygotowanie i pierwszy odczyt „śladu” gogli

### 0.1 Komputer [PC] [RADIO: nie] [ZAPIS: nie]

> **Najprościej:** po przygotowaniu komputera (punkty 1–4 niżej) całą część 0 robi jeden skrypt. W Git Bash:
> `bash ~/shramko-analog-fpv-link/tools/pilots/part0_1600.sh <folder v0.5.3 z analog_menu.ps1>`. Skrypt sprawdza sumy
> wydania, uruchamia tylko `status` i odczyty, sam prosi o kroki na goglach (wtyczka włączona, wyłączona, restart),
> zapisuje Twoje odpowiedzi i pakuje wszystko do jednego pliku `.tar`, który nam wysyłasz. `try`, `end` ani `remove`
> nie uruchamia nigdy.

1. Pobierz release **v0.5.3-alpha** (`analog-v0.5.3-alpha.zip`, 1 739 079 bajtów). Zanim rozpakujesz, sprawdź w
   PowerShell `Get-FileHash .\analog-v0.5.3-alpha.zip -Algorithm SHA256`: ma wyjść
   `353F5C73F99653DB5BE635D791ED8F4F549773292365F5A72927BEA47F419ECC`. Inny wynik: nie rozpakowuj, napisz nam. Potem rozpakuj. W katalogu `v0.5.3` są `analog_menu.ps1`, `analog_menu.sh`,
   `README.md`. Przeczytaj `README.md`.
2. Zamknij **DJI Assistant 2** (skrypt i tak odmówi, gdy działa).
3. Zainstaluj **Git for Windows** (daje Git Bash) i sklonuj repozytorium projektu, w którym jest ten plik:
   `git clone -b claude/test-1600-ab https://github.com/dominikbundz-ui/shramko-analog-fpv-link.git shramko-analog-fpv-link`
   (ta gałąź forka; skryptu nie ma jeszcze w głównym repozytorium). Skrypt kontrolny to
   `tools/pilots/footprint_1600.sh`.
4. Pierwsze uruchomienie skryptu w PowerShell pobiera adb i Pythona i sprawdza ich SHA-256 (opis w `README.md` v0.5.3). Tego
   samego `adb.exe` używamy w Git Bash, żeby na komputerze nie walczyły dwa różne serwery adb.

W **Git Bash**, w każdym nowym oknie (podmień ścieżki na swoje):

```bash
export FP_ADB="$(cygpath -u "$LOCALAPPDATA")/ShramkoAnalogFPVLink/tools/adb/platform-tools/adb.exe"
export FP_OUT="$HOME/test1600/fp"          # tu lądują odczyty
export FP=~/shramko-analog-fpv-link/tools/pilots/footprint_1600.sh
bash "$FP" --dry-run snap probny           # nic nie wysyła do gogli: pokazuje, co dokładnie zostanie odczytane
```

`--dry-run` wypisuje cały skrypt odczytu. Są w nim tylko odczyty: `getprop`, `getenforce`, `id`, `find`, `stat`,
`sha256sum`, `readlink`, `cat`, `grep` i odczyt listy procesów z `/proc`. Nie ma w nim żadnego zapisu.

### 0.2 Visor wyłączony

Visor ma być **nieaktywny w tej sesji gogli**. Visor ma własny wyłącznik pluginów w swoim menu. Pilot testowy
opisał go jako „joystick w prawo, potem plugin”; jedyne publiczne źródło (blog.unmanned.tech) pisze, że menu Visora
otwiera się górnym joystickiem **w lewo, w stronę soczewek**, i pojawia się **po prawej stronie** (działy Plugins,
Settings, Design). Zapisz w raporcie, który ruch działa u Ciebie i jak nazywają się pozycje. Używamy tylko tego
wyłącznika. Nie odinstalowujemy Visora i nie zmieniamy jego plików. Pamiętaj: to wyłącza **plugin** (Analog VRX),
nie samego Visora, który według źródeł startuje przy każdym włączeniu gogli (dlatego zasada 3a).

1. Wyłącz Visora w jego menu, tak jak wyżej.
2. Wyłącz i włącz gogle. Przełącz na analog i sprawdź, czy Visor znowu się uruchamia. Jeżeli tak, wyłącznik nie
   przetrwał restartu: wyłącz go jeszcze raz i **nie wyłączaj już gogli** aż do końca testu (część B nie potrzebuje
   restartu; jedyny restart przed nią jest po benchu w części A, wtedy wyłącz Visora jeszcze raz). Zapisz w raporcie, który z tych dwóch przypadków był u Ciebie.
3. Odczyty `snap` w części 0.4 pokażą, czy po wyłączeniu w procesach nie zostało nic Visora.

Jeżeli Visora nie da się wyłączyć bez zmiany jego plików, **test z dronem jest niemożliwy**: zatrzymaj się tutaj
i napisz nam to.

Dodatkowo, gdy masz już adb z kroku 0.3 (z Visorem zwykle go nie ma: wtedy skrypt robi tylko odczyty USB), zrób trzy odczyty w trybie cyfrowym, każdy ok. minuty po starcie gogli:
z włączonym pluginem (`bash "$FP" snap 01-plugin-on`), po wyłączeniu pluginu (`snap 02-plugin-off`) i po restarcie
z wyłączonym pluginem (`snap 03-po-restarcie`; po restarcie najpierw znowu `analog_menu.ps1 status`, bo adb działa do
wyłączenia gogli). Potem `bash "$FP" compare 01-plugin-on 02-plugin-off none` i
`bash "$FP" compare 02-plugin-off 03-po-restarcie none`. Różnice pokażą, co Visor uruchamia w każdym stanie. Wyślij
nam te pliki. Tutaj `compare` może pokazać STOP: przy tych trzech odczytach różnice są oczekiwane i to one są
wynikiem. Odczyty tylko czytają.

### 0.3 Status (adb) [RADIO: nie] [ZAPIS: nie na dysku; bez Visora: adb do wyłączenia gogli]

> **Gogle z Visorem: bez trybu serwisowego, czyli zawsze z `-NoServiceMode`.** Tryb serwisowy to komenda DUML 0x64,
> którą wysyła Shramko Goggles Link (`--cli --scan-report`). Na dysku gogli nic nie zapisuje i znika po wyłączeniu.
> Ale: Goggles Link nie ma ochrony specyficznej dla Visora (z innych modów rozpoznaje tylko tinkerglass);
> `--scan-report` czyta obszar `/dev/mem` (zwykle ok. 32 MB, maks. 64 MB) i kilka adresów przez `devmem`, czego na 1600
> nie potwierdziliśmy (najgorzej: restart gogli); na komputerze może podpiąć sterownik WinUSB (okno administratora)
> i zamknąć DJI Assistant 2. Nie wiemy, czy Visor reaguje na włączone ADB (według recenzji przed instalacją Visora
> gogle z włączonym kiedyś ADB trzeba przywrócić do czystego stanu). `status` bez `-NoServiceMode`, gdy adb nie widzi
> gogli, sam uruchamia instalator Goggles Link 1.6.6–1.7.0 o znanym SHA-256, jeśli leży w Pobranych. Dlatego przy
> Visorze nie trzymaj go w Pobranych, a `tools/pilots/part0_1600.sh` woła `status -NoServiceMode`. Tryb serwisowy
> tylko świadomie (`FP_SERVICE_MODE=1`), najlepiej dopiero bez Visora.

Gogle przez USB do komputera: najpierw kabel, potem włącz gogle. W PowerShell, w katalogu `v0.5.3`:

```powershell
# gogle z Visorem:
powershell -ExecutionPolicy Bypass -File analog_menu.ps1 status -NoServiceMode
# gogle bez Visora:
powershell -ExecutionPolicy Bypass -File analog_menu.ps1 status
```

Po włączeniu gogle na 1600 nie mają adb. Bez Visora `status` uruchamia Shramko Goggles Link (1.6.6–1.7.0, sprawdzany
po SHA-256), który włącza tryb serwisowy (adb) **do wyłączenia gogli**; sam `status` tylko czyta. Oczekiwany wynik:
`not_installed`. Z Visorem (`-NoServiceMode`) oczekiwany wynik to kod `needs_service_mode` (kod wyjścia 3): adb nie
ma, dalej tylko odczyt USB w Windows (skrypt robi to sam), a kroki z adb (0.4 i dalej) pomijasz.

Jeżeli widzisz inny stan niż `not_installed` albo, z `-NoServiceMode`, inny kod niż `needs_service_mode` (np.
`leftovers`, `temporary_until_power_off`, `on_at_power_on`, `turned_off`): **stop**, wyślij nam wynik.

### 0.4 Pierwszy odczyt i bramka [RADIO: nie] [ZAPIS: nie]

W Git Bash:

```bash
bash "$FP" snap 00-start            # odczyt do $FP_OUT/00-start.txt
bash "$FP" snap 00-start-2          # drugi odczyt zaraz po pierwszym
bash "$FP" compare 00-start 00-start-2 none
bash "$FP" gate 00-start
```

Co jest w odczycie: lista i SHA-256 plików w `/vendor/tinkerglass`, `/data/tinkerglass`, `/data/vendor/tinkerglass`,
`/data/shramko-analog`, `/cache/upgrade_test`, `/vendor/lib64/gps.default.so`, `/vendor/etc/init`, `/data/local/tmp`;
czy pliki startowe w `/cache/upgrade_test` zawierają start tinkerglass; stan SELinux; czy powłoka adb ma roota;
model i firmware; właściwości regionu/kraju (`getprop`, jeżeli da się je odczytać, tylko odczyt); montowania
`/vendor`, `/data`, `/cache`; działające programy (nazwa i ścieżka); biblioteki i zmienne `LD_` w `dji_glasses` i
`dji_sdrs_agent`; `bcdDevice` USB, jeżeli da się go odczytać; liczba urządzeń adb (bez numeru seryjnego).

- `compare … none` musi dać `RESULT: OK`. Jeżeli dwa odczyty jeden po drugim już się różnią, coś na goglach pracuje
  samo (może Visor). Zrób trzeci odczyt; jeżeli różnica zostaje: **stop**.
- `gate` musi dać `GATE: OK`. `GATE: STOP` pojawia się, gdy znajdzie: `/vendor/tinkerglass`, `/data/tinkerglass`
  albo `/data/vendor/tinkerglass`; start tinkerglass w `/cache/upgrade_test`; USB w trybie tinkerglass (`0x0540`);
  coś z „visor” w nazwie (własne wzorce dodasz przez `FP_VISOR='wzorzec1|wzorzec2'`); program uruchomiony spoza
  katalogów firmware; obcą bibliotekę albo `LD_PRELOAD` w programach DJI; SELinux inny niż `Enforcing`; powłokę bez
  roota; firmware inny niż build 38460.
- **Przy `GATE: STOP` nie uruchamiaj ani części A, ani B.** Wyślij `00-start.txt` (część C). Jeżeli powodem jest
  ścieżka Visora w `/vendor/tinkerglass` albo `/data/tinkerglass`: **test z dronem jest niemożliwy**, bo „try” tworzy
  `/vendor/tinkerglass`, a `end` kasuje cały `/data/tinkerglass`.
- `GATE: OK` nie jest dowodem, że Visor nie działa: nie znamy jego śladu. Jest tylko warunkiem koniecznym. `gate`
  wypisuje też SHA-256 pliku `/vendor/lib64/gps.default.so` (ładuje go `dji_sys`; mody tego typu potrafią się tam
  podpiąć). Nie mamy sumy oryginału z 1600, więc tę linię wyślij nam razem z odczytem. Jeżeli
  wiesz, że Visor w tej sesji działa, nie idź dalej.
- Jeden program może być fałszywym alarmem: `adbd` z trybu serwisowego, jeżeli startuje spoza `/system`. Wtedy też
  się zatrzymaj i wyślij odczyt. Ocenimy go i dopiszemy wyjątek.

Każdy następny krok ma tę samą formę: **odczyt przed, krok, odczyt po, `compare` z nazwą kroku**. `compare`
przepuszcza tylko to, co dany krok ma prawo zmienić, a wszystko inne oznacza `STOP`:

| Krok (`STEP`) | Co może się zmienić |
|---|---|
| `none` | nic (oprócz krótkich programów samego odczytu) |
| `bench` | powstanie pustego katalogu `/data/local/tmp/odji`; programy `nb_daemon_*` |
| `try` | `/vendor/tinkerglass` (RAM-dysk i pusty katalog), `/data/tinkerglass`, SELinux, montowania, programy tinkerglass, PID `dji_glasses`, biblioteka tinkerglass w `dji_glasses`; `/cache/upgrade_test` tylko „wcześniej nie do odczytu, teraz do odczytu” |
| `session` | pliki w `/data/tinkerglass` (ustawienia, logi), programy tinkerglass |
| `end` | jak `try` plus `/data/shramko-analog` |
| `final` | po wyłączeniu i włączeniu względem `00-start`: pusty `/vendor/tinkerglass`, `/data/shramko-analog`, `/data/local/tmp/odji`, PID-y |

Start tinkerglass w plikach `/cache/upgrade_test` to zawsze `STOP`.

---

## Część A. Bench bez drona: dekoder koloru na nagraniu (colour-live, scalar kontra NEON)

**Po co:** zmierzyć, ile procesora gogli zjada dekoder z kolorem (colour-live) w wersji zwykłej i NEON. To dane do
ścieżki koloru, której na 1600 nie da się sprawdzić w powietrzu.

**Gdzie jest skrypt:** `colour-live/tools/neon_daemon_bench.sh` jest **tylko na gałęzi `claude/live-sync-92`
forka `dominikbundz-ui/shramko-analog-fpv-link`** (nie ma go w `main` projektu).

**Ważne:** ten bench **nie** chodzi w trakcie sesji „try”. Skrypt sam o tym mówi: „analog/tinkerglass must NOT be
running: it shares the cores”. Uruchamiasz go **przed `try` albo po `end`** (najlepiej w osobnej sesji gogli), tylko
przez adb.

### A.1 Zbuduj sam [PC] [RADIO: nie] [ZAPIS: nie]

W Git Bash, w osobnym katalogu:

```bash
git clone https://github.com/dominikbundz-ui/shramko-analog-fpv-link.git fork && cd fork
git checkout 63b7300c3d8fafb0a523a56e3e1a2dd9626febf7   # dokładnie ten commit gałęzi claude/live-sync-92
pip install ziglang==0.17.1
PY=python bash colour-live/source/rebuild.sh bin_scalar
DAEMON_CFLAGS="-DCVS_NEON=1" PY=python bash colour-live/source/rebuild.sh bin_neon
sha256sum bin_scalar/daemon_s2_sdr_daemon_c1 bin_neon/daemon_s2_sdr_daemon_c1
```

Oczekiwane wyniki (sprawdziliśmy u siebie, Linux, zig 0.17.1, commit `63b7300`). Gałąź idzie dalej: na nowszym
commicie (`1ca8980`) te same polecenia dają inne sumy (`DIFF`), więc zawsze buduj z commitu `63b7300`:

- `bin_scalar`: `EQUAL daemon_s2_sdr_daemon_c1`, SHA-256
  `4f0332d30f5a4f8b83035c86f594accc6d25044137163391186b102e6e8f0d92` (ta sama co w `colour-live/SHA256SUMS.txt`).
- `bin_neon`: skrypt napisze `DIFF`, bo w `SHA256SUMS.txt` nie ma wersji NEON. To jest oczekiwane. U nas dwie
  kompilacje dały ten sam plik: `5efd87279a0248bb9f7ded19800975019fa34aefbe2dd051c42c302532e52819`. Zbuduj dwa razy
  i porównaj. Jeżeli Twój wynik jest inny niż nasz, nie uruchamiaj go, tylko napisz.
- `sdr_plane_out_c1` (writer) może dać `DIFF`. U nas dał `DIFF`. Bench go nie używa.
- Zapisz swoje dwie sumy w pliku `SHA256SUMS.txt` obok binarek. Bez wpisu w tym pliku nie uruchamiasz binarki.

Nagranie wejściowe (z prawdziwego I/Q w repo):

```bash
python -m ziglang cc -O2 -Icolour-live/source/daemon_c1/stream -Irelease/v0.3.1/source/ctl_b13/stream \
    colour-live/tools/iq1_to_ph.c -o iq1_to_ph.exe
mkdir -p ph && ./iq1_to_ph.exe demod/data/s8_6.iq ph/s8_6_15m36.ph
sha256sum ph/s8_6_15m36.ph   # ma być 2dbf2e89d57d025c1f36c685495fc3ecc61b0f1d1bcd79c6ccfe17be98fa03b8
```

U nas wyszła dokładnie ta suma, ta sama co w `colour-live/SHA256SUMS.txt`. Nie używaj `cbars_full.ph`: u nas
generator dał inną sumę niż zapisana (`ceaeac5c…` zamiast `8e0f9361…`).

### A.2 Uruchom [RADIO: nie] [ZAPIS: tak, sprzątane na końcu]

Najpierw część 0 (odczyt, `GATE: OK`). Potem:

```bash
bash "$FP" snap 05-przed-bench
NB_ADB="$FP_ADB" bash colour-live/tools/neon_daemon_bench.sh --accept-risk \
    bin_scalar/daemon_s2_sdr_daemon_c1 bin_neon/daemon_s2_sdr_daemon_c1 ph/s8_6_15m36.ph 20 2
bash "$FP" snap 06-po-bench
bash "$FP" compare 05-przed-bench 06-po-bench bench
```

**Co zapisuje (według notatek samego skryptu i naszego odczytu kodu):**
- `/data/local/tmp/odji/nb_daemon_scalar`, `nb_daemon_neon`, `nb_input.ph`, `nb_status.txt` i `/tmp/nb_rows.shm`
  (RAM). Wszystko jest kasowane przy wyjściu: przy normalnym końcu, przy Ctrl+C i przy błędzie.
- Katalog `/data/local/tmp/odji` tworzy `mkdir -p` i **nie jest kasowany** (tego notatki skryptu nie mówią).
  `compare … bench` pokazuje go jako `ok`. Jest pusty i nasz. Możesz go zostawić.

**Czego nie robi:** nie otwiera radia ani USB (`--replay` czyta plik), nic nie rysuje, nie dotyka ekranu. Przed
startem sprawdza: jedno urządzenie adb, model `zv902`, działający `dji_glasses`, wolne miejsce w `/data`, że nie
działa inny `nb_daemon`, że da się pisać w `/tmp`. Po każdej rundzie sprawdza, że PID `dji_glasses` się nie zmienił.
Jeżeli się zmienił, przerywa.

**Ręczne cofnięcie**, gdy połączenie zerwie się w połowie (z notatek skryptu):

```bash
"$FP_ADB" shell 'for p in $(pidof nb_daemon_scalar nb_daemon_neon); do kill $p; done'
"$FP_ADB" shell 'rm -f /data/local/tmp/odji/nb_* /tmp/nb_rows.shm'
```

Potem wyłącz i włącz gogle, zrób `snap` i `compare 05-przed-bench <nowy> final`.
Jeżeli w 0.2 wyłącznik Visora nie przetrwał restartu, wyłącz Visora znowu w jego menu, zanim przejdziesz do części B.

**Wynik:** katalog `colour-live/runs/neon_HHMMSS/` (`table.txt`, `log.txt`). Wyślij go.

---

## Część B. A/B z dronem w trybie „try”: Click filter `Phase impulses` kontra `Single samples`

**Tylko na goglach bez zainstalowanego Visora (zasada 3a).** Z Visorem zainstalowanym kończysz na części A.

### B.0 Co jest porównywane

- **A** = oryginalny tinkerglass z v0.5.3, ustawienie **Click filter = Phase impulses** (domyślne).
- **B** = ten sam oryginalny tinkerglass, **Click filter = Single samples**.
- Kolejność przebiegów: **A1, B, A2**. Drugie A pokazuje, czy coś się zmieniło po drodze (bateria, ludzie, pogoda).
- Plik dekodera jest ten sam, oryginalny. **Żadnej obcej binarki.** Poprawek S5 i „rank 11” tu nie testujemy (patrz
  wyżej).

### B.1 Dron [RADIO: nie] [ZAPIS: nie]

- **Zdejmij śmigła.** Dron nie jest uzbrajany.
- Kamera **NTSC** (instrukcja: [PREPARE-YOUR-DRONE.md](PREPARE-YOUR-DRONE.md)).
- VTX: kanał **R4 = 5769 MHz**, **najniższa moc (25 mW)**. Ten sam kanał i ta sama moc przez cały test.
- Ustawienia kamery bez zmian między przebiegami.
- Miejsce: otwarta, prosta droga albo łąka, co najmniej 200–300 m w jednej linii. Bez ludzi na trasie.
- Pachołki albo kartki z numerami co 25 m (`25`, `50`, `75`, …). Pomocnik pokazuje kartkę kamerze drona przy każdym
  znaczniku, więc odległość widać na samym obrazie.

### B.2 Odczyt przed „try” [RADIO: nie] [ZAPIS: nie]

Ta sama sesja gogli co część 0 (bez wyłączania). Jeżeli w tej sesji był bench, ten krok robisz po nim.

```bash
bash "$FP" snap 10-przed-try
bash "$FP" compare 00-start 10-przed-try none     # po benchu: compare 06-po-bench 10-przed-try none
bash "$FP" gate 10-przed-try                      # musi być GATE: OK
```

### B.3 Start „try” [RADIO: odbiór po wybraniu ANALOG] [ZAPIS: tak]

W PowerShell, katalog `v0.5.3`:

```powershell
powershell -ExecutionPolicy Bypass -File analog_menu.ps1 try -AcceptRisk
```

**Co „try” zapisuje i jak to jest cofane:**

| Zapis | Gdzie | Cofa to |
|---|---|---|
| SELinux na permissive (1 bajt w pamięci jądra przez `/dev/mem`) | RAM | tylko wyłączenie gogli (`end` tego nie cofa) |
| RAM-dysk (tmpfs) z tinkerglass na `/vendor/tinkerglass` (25 plików planu, razem 1 230 399 bajtów, plus plik `index`) | RAM | wyłączenie gogli albo `end` |
| pusty katalog `/vendor/tinkerglass` (punkt montowania; tgd przemontowuje `/vendor` do zapisu, żeby go utworzyć) | dysk, zostaje po wyłączeniu gogli | `end` (README v0.5.3: zostaje „until you run `end`”; `end` sprawdza, że nie ma w nim `current` ani `boot.rc`). Jeżeli pusty katalog jednak zostanie, jest nasz i nic nie uruchamia, ale `status` pokaże `leftovers` |
| `/data/tinkerglass` (`uploads/<uuid>`, potem ustawienia, logi) | dysk | `end` (kasuje cały `/data/tinkerglass`) |
| nic w `/cache/upgrade_test` | – | – |
| filmy nagrane DVR gogli w trybie ANALOG na karcie SD (`/mnt/media_rw/sdcard0/DCIM/`): mod analogowy poprawia w nich znaczniki czasu **w miejscu** (tak deklaruje kanał wydania v0.5.3) | karta SD | nie cofa się; dlatego w B.6 włóż **osobną, pustą kartę SD** albo nie nagrywaj DVR gogli |

„try” odmawia bez zapisu, gdy na goglach już działa tinkerglass, który nie jest nasz, albo gdy jest zainstalowany
tryb Permanent. Jeżeli tinkerglass nie stanie się „healthy” w 60 s, „try” sam go kończy.

Zaraz potem:

```bash
bash "$FP" snap 11-po-try
bash "$FP" compare 10-przed-try 11-po-try try     # musi być RESULT: OK
"$FP_ADB" shell date; date                        # tylko odczyt: zegar gogli i komputera, do zestawienia z logiem
```

**Kabel USB zostaje podłączony do końca testu.** Sesja „try” żyje w grupie adbd na goglach i kończy się, gdy adb na
goglach się zrestartuje albo zmieni się układ USB. Nie sprawdzaliśmy, czy przetrwa odłączenie kabla. Dlatego pilot z
goglami i laptopem stoi w miejscu, a idzie pomocnik z dronem.

### B.4 Wybór ANALOG i kanału [RADIO: odbiór] [ZAPIS: ustawienie trybu w /data/tinkerglass]

W goglach: *Status > Switch > ANALOG*, pasmo R, kanał 4 (5769 MHz). Dron włączony, 2–3 m od gogli. Ma być obraz.

### B.5 Ustawienie A i sprawdzenie [RADIO: odbiór] [ZAPIS: /data/tinkerglass/config/analog.conf]

1. Konsola tinkerglass: na ekranie głównym gogli joystick w lewo (ustawienie „Joystick left opens tinkerglass”). W
   ustawieniach modułu Analog znajdź **Click filter**. Ustaw **Phase impulses**. Zmiana działa od razu. (Dokładnej
   ścieżki w menu na 1600 nie sprawdzaliśmy. Jeżeli nie znajdziesz tej pozycji, zrób zdjęcie menu i przejdź do B.5a.)
2. Pozostałe ustawienia zostaw domyślne: Bandwidth 20 MHz, Antennas All four, Channel filter, Steady black level,
   Sync flywheel, Hold lost lines, Temporal filter: włączone.
3. Odczyt:

```bash
bash "$FP" snap 12-A1
bash "$FP" compare 11-po-try 12-A1 session
"$FP_ADB" exec-out cat /data/tinkerglass/config/analog.conf     # tylko odczyt: ma tam być click_filter=Phase impulses
```

**B.5a: tylko gdy menu nie ma tej pozycji** [ZAPIS: jeden plik, z kopią przed zapisem]:

```bash
mkdir -p ~/test1600/conf && cd ~/test1600/conf
"$FP_ADB" shell 'ls -l /data/tinkerglass/config/analog.conf' > orig.ls 2>&1; cat orig.ls
"$FP_ADB" exec-out 'cat /data/tinkerglass/config/analog.conf' > analog.conf.orig; sha256sum analog.conf.orig | tee orig.sha
# nowy plik = oryginał bez linii click_filter + jedna nowa linia
grep -v '^click_filter=' analog.conf.orig > analog.conf.A; echo 'click_filter=Phase impulses' >> analog.conf.A
grep -v '^click_filter=' analog.conf.orig > analog.conf.B; echo 'click_filter=Single samples' >> analog.conf.B
"$FP_ADB" push analog.conf.A /data/tinkerglass/config/analog.conf
```

Przywrócenie: jeżeli `orig.ls` pokazywał plik, `"$FP_ADB" push analog.conf.orig /data/tinkerglass/config/analog.conf`
i porównaj `sha256sum` z `orig.sha` (`"$FP_ADB" exec-out cat … | sha256sum`). Jeżeli pliku nie było („No such file”):
`"$FP_ADB" shell rm /data/tinkerglass/config/analog.conf`. Na końcu i tak `end` kasuje cały `/data/tinkerglass`.

### B.6 Przebieg A1: odejście z dronem i panoramy [RADIO: VTX drona + odbiór] [ZAPIS: logi tinkerglass]

1. Włącz nagrywanie: **telefon przez okular gogli** (statyw albo uchwyt, ostrość na obraz, cały kadr) i, jeżeli gogle
   nagrywają w trybie ANALOG, ich DVR (tego nie sprawdzaliśmy; jeżeli plik jest czarny albo go nie ma, wystarczy
   telefon). DVR gogli tylko na **osobnej, pustej karcie SD**: mod poprawia nagrane pliki w miejscu (tabela w B.3). Na początku powiedz do telefonu: „A1, Phase impulses, godzina …”.
2. Pomocnik stoi przy goglach z dronem, kamera na wprost. 10 s spokojnie.
3. Pomocnik idzie prosto od gogli. Przy każdym znaczniku (25 m, 50 m, …):
   - pokazuje kamerze kartkę z numerem (2 s),
   - 10 s kamera poziomo, na wprost,
   - **panorama niebo:** 10 s kamera w niebo,
   - **panorama ziemia:** 10 s kamera w ziemię,
   - idzie dalej.
4. Antena drona zawsze w tej samej pozycji, dron na wysokości piersi, pomocnik nie zasłania anteny ciałem.
5. Koniec przebiegu: znacznik, przy którym obraz znika na stałe. Zapisz go. Pomocnik wraca tą samą drogą.
6. Ty przy goglach notujesz w tabeli (poniżej), przy jakim znaczniku pojawiają się kropki, przy jakim obraz się rwie
   albo przewija, a przy jakim znika.

### B.7 Przebieg B [RADIO: VTX drona + odbiór] [ZAPIS: analog.conf, logi]

Dron z powrotem przy goglach. Zmień **Click filter na Single samples** (menu albo B.5a z plikiem `analog.conf.B`).
Potem:

```bash
bash "$FP" snap 13-B
bash "$FP" compare 12-A1 13-B session
```

Powtórz B.6 dokładnie tak samo, z napisem „B, Single samples”.

### B.8 Przebieg A2 [RADIO: VTX drona + odbiór] [ZAPIS: analog.conf, logi]

Wróć do **Phase impulses**, `snap 14-A2`, `compare 13-B 14-A2 session`. Powtórz B.6 z napisem „A2, Phase impulses”.

### B.9 Kopia logów z gogli [RADIO: nie] [ZAPIS: nie]

**Przed `end`**, bo `end` kasuje `/data/tinkerglass`. W Git Bash (nie w PowerShell: PowerShell psuje dane binarne
przy `>`):

```bash
mkdir -p ~/test1600/logi && cd ~/test1600/logi
"$FP_ADB" shell 'ls -laR /data/tinkerglass/config /data/tinkerglass/data/analog /data/tinkerglass/log' > lista.txt 2>&1
"$FP_ADB" exec-out 'tar -cf - /data/tinkerglass/config /data/tinkerglass/data/analog /data/tinkerglass/log 2>/dev/null' > tinkerglass-logi.tar
tar -tvf tinkerglass-logi.tar | head -50      # ma pokazać pliki; pusta lista = stop, NIE uruchamiaj end
# gdy na goglach nie ma tar: "$FP_ADB" pull /data/tinkerglass/config ; "$FP_ADB" pull /data/tinkerglass/data/analog ; "$FP_ADB" pull /data/tinkerglass/log
bash "$FP" snap 15-po-logach
bash "$FP" compare 14-A2 15-po-logach session
```

`tar -cf -` wysyła archiwum na komputer i nic nie zapisuje na goglach. Najważniejsze pliki:
- `data/analog/radio.log`: co 10 s liczby obrazu i radia, z godziną. Każda przerwa w strumieniu jest zapisana od razu;
- `data/analog/analog.status`;
- `config/analog.conf`: ustawienia;
- `log/`: logi tinkerglass.

### B.10 Koniec: `end` [RADIO: nie] [ZAPIS: kasuje to, co zapisał „try”]

```bash
bash "$FP" snap 19-przed-end
```

```powershell
powershell -ExecutionPolicy Bypass -File analog_menu.ps1 end -AcceptRisk
```

```bash
bash "$FP" snap 20-po-end
bash "$FP" compare 19-przed-end 20-po-end end
```

`end` kończy sesję, uruchamia `tgd uninstall --purge` z kopii w `/data/shramko-analog` (root, 0700; ten katalog zostaje)
i sprawdza, że nie ma `/vendor/tinkerglass/current`, `/vendor/tinkerglass/boot.rc`, `/data/tinkerglass`,
`/data/vendor/tinkerglass` ani startu tinkerglass w `/cache/upgrade_test`. Samego pustego katalogu `/vendor/tinkerglass`
nie sprawdza. Swoją kopię `tgd` po pracy kasuje. Ekran gogli jest przez 3–10 s czarny,
potem wraca menu DJI. **SELinux zostaje permissive aż do wyłączenia gogli.**

### B.11 Wyłącz i włącz gogle, ostatni odczyt [RADIO: nie] [ZAPIS: nie]

1. Wyłącz gogle. Włącz.
2. PowerShell: `analog_menu.ps1 status` (włącza adb do wyłączenia gogli). Wynik: `not_installed`. Jeżeli pokazuje
   `leftovers` z samym `/vendor/tinkerglass`, `end` nie usunął pustego katalogu (README v0.5.3 mówi, że `end` go
   usuwa; nie sprawdzaliśmy tego na goglach): zrób jeszcze raz `end`, a gdy zostaje, wyślij nam wynik. **Każdy `end`
   znowu przełącza SELinux na permissive** (do wyłączenia gogli). Po drugim `end` wyłącz i włącz gogle jeszcze raz
   i znowu `status`, zanim zrobisz krok 3. Uwaga: `end` w stanie `leftovers` kasuje `/data/tinkerglass`,
   `/data/vendor/tinkerglass` i zawartość `/vendor/tinkerglass` bez sprawdzania, czyje to jest; dlatego część B
   tylko na goglach bez innych modów (zasada 3a), a w odczycie `00-start` tych ścieżek nie było (`GATE: OK`), więc wszystko, co `end` skasuje, powstało w tej sesji.
3. Git Bash:

```bash
bash "$FP" snap 30-final
bash "$FP" compare 00-start 30-final final      # musi być RESULT: OK
bash "$FP" gate 30-final                        # SELinux znowu Enforcing; pusty /vendor/tinkerglass da tu STOP (patrz niżej)
```

`compare … final` przepuszcza tylko: pusty `/vendor/tinkerglass`, `/data/shramko-analog`, `/data/local/tmp/odji`
(po benchu) i inne PID-y. Jeżeli pusty `/vendor/tinkerglass` jednak został, `gate` pokaże STOP, a `status` `leftovers`:
następny test zacznij dopiero po `end`, który go usunie, albo po naszej odpowiedzi. **Dopiero gdy `compare … final` jest OK, gogle są gotowe na inne mody (np. ponowną instalację Visora).**

### B.12 Tabela do wypełnienia

| Przebieg | Ustawienie | Kropki od [m] | Rwanie / przewijanie od [m] | Niebo: obraz trzyma? | Ziemia: obraz trzyma? | Obraz znika na stałe [m] | Uwagi |
|---|---|---|---|---|---|---|---|
| A1 | Phase impulses | | | | | | |
| B | Single samples | | | | | | |
| A2 | Phase impulses | | | | | | |

Plus: godzina startu każdego przebiegu (zegar komputera i gogli z B.3), pogoda, gdzie stały gogle, model drona, kamery
i VTX, wersja Goggles Link.

---

## Część C. Kontrola przed i po, przywracanie, co gdy coś pójdzie źle

### Zasada każdego kroku

1. `snap` przed. 2. Krok. 3. `snap` po. 4. `compare <przed> <po> <krok>`. Dalej idziesz tylko przy `RESULT: OK`.

Linia programu (`P|…`) może mignąć. Wtedy zrób jeszcze jeden `snap` i porównaj ponownie. Każda inna linia ze `STOP`
oznacza, że coś, czego nie zrobił ten zestaw, zmieniło gogle.

### Gdy `compare` albo `gate` mówi STOP

- **Nie uruchamiaj `end`**, jeżeli `STOP` dotyczy czegoś obcego (np. pliku spoza naszej listy albo czegoś, co może
  należeć do Visora). `end` kasuje cały `/data/tinkerglass`, a nie wiemy, czyje są te pliki.
- **Wyłącz gogle.** To kończy RAM-dysk, sesję „try” i SELinux permissive. Na dysku zostają tylko pusty
  `/vendor/tinkerglass` i `/data/tinkerglass`.
- Wyślij nam wszystkie pliki z `$FP_OUT` i katalog `runs/` z v0.5.3. Zdecydujemy, czy `end` jest bezpieczny.

### Gdy coś innego pójdzie źle

| Co widzisz | Co robisz |
|---|---|
| `try` odmawia („refused”, „not_ours”, „Permanent”) | Nic nie zostało zmienione albo tylko SELinux (do wyłączenia). Wyłącz gogle, wyślij `runs/`. |
| `try` mówi, że nie wystartował „healthy” i go zakończył | Gogle pracują na oryginale. `snap`, `compare 10-przed-try <nowy> end`. Dwie linie STOP `SE|Enforcing` → `SE|Permissive` są tu oczekiwane (samo cofnięcie „try” przełącza SELinux na permissive do wyłączenia gogli); każda inna linia STOP: zatrzymaj się i wyślij wynik. Potem wyłącz gogle, B.11. |
| Czarny ekran, zamrożony obraz, menu DJI wraca samo | Mechanizm awaryjny tinkerglass przywraca menu DJI. Skopiuj logi (B.9), potem `end`, B.11. |
| adb zniknął w trakcie (kabel, Goggles Link) | Obraz ANALOG się kończy. Wyłącz gogle. `/data/tinkerglass` zostaje do `end`: zacznij od 0.3, `status` pokaże `leftovers`, wtedy `end` i B.11. |
| Gogle po włączeniu nie wracają do menu DJI | Wyłącz i włącz jeszcze raz. „try” nic nie zapisuje w startach gogli, więc po wyłączeniu nic z niego nie startuje. Nie uruchamiaj DJI Assistant 2 ani aktualizacji firmware. Napisz do nas od razu. |
| Visor po teście nie działa jak wcześniej | Nie zmienialiśmy jego plików. Wyślij `00-start.txt` i `30-final.txt`: porównanie pokaże każdą różnicę. Nie przeinstalowuj niczego przed tym porównaniem. |

Czego ten zestaw nigdy nie robi: nie pisze do `/system`, bootloadera, slotu startowego, partycji „raw”, firmware radia,
`cali`, `env` ani NVRAM; nie restartuje gogli; nie zmienia regionu ani mocy.

---

## Jak wysłać wyniki

1. Zrób jeden folder: `$FP_OUT` (wszystkie odczyty), `runs/` z katalogu v0.5.3, `~/test1600/logi/`, tabela z B.12,
   wynik części A (`colour-live/runs/neon_*`), Twoje `SHA256SUMS.txt` z części A.
2. **Przed wysłaniem** sprawdź, czy w plikach nie ma Twojego numeru seryjnego gogli ani drona:
   `grep -ri 'TWÓJ_NUMER' folder/`. Odczyty `footprint` nie zapisują numeru seryjnego (tylko liczbę urządzeń adb). Log
   Goggles Link (`runs/*/goggles_link.txt`) sprawdź szczególnie.
3. Filmy (telefon, DVR): wrzuć na dysk albo YouTube jako „niepubliczne” i daj link.
4. Wyślij w zgłoszeniu release v0.5.3: <https://github.com/AndriiShramko/shramko-analog-fpv-link/issues/57>, tytuł
   „TEST-1600-AB”. Napisz też, czy Visor był w tej sesji wyłączony i jak.

---

## Dodatek 1: skąd są liczby

Wszystkie poniższe liczby i sumy pochodzą z poleceń uruchomionych przy pisaniu tego zestawu (commit `d1cdab6`), bez gogli:

- Paczka tinkerglass w v0.5.3: `menu/goggles-mods/dist-tinkerglass/tinkerglass-0.3.0-dev-f5042f0.zip`, SHA-256
  `d1f2f30648288a326166c221151be9229c0285ba0a90d32162fd8094b274b454`. `analog_view` w niej: SHA-256 `262c413d…4a5c`.
- Plan „try” (`analog_menu.py` `_plan` dla 01.00.1600, bez startu przy włączeniu): 25 plików, 1 230 399 bajtów,
  katalog `v0.3.0-dev-f5042f0-676981d8`.
- Ustawienia i wartości domyślne: `bundle.json` w paczce oraz `release/v0.4/source/tinkerglass-analog/view/settings.c`.
  Plik ustawień: `/data/tinkerglass/config/analog.conf`, czytany co sekundę, gdy działa usługa.
- S5: `fm_cvbs_demod.c:1217` (`0.75f * … + 0.25f * mid`, stałe w kodzie). `CVBS_ATAN_TERMS` domyślnie 2
  (`fm_cvbs_demod.c:79-80`), stałe kompilacji. Domyślny filtr biblioteki `CVBS_CLICK_SPIKES` (`:987`) nadpisuje
  `settings.c` wartością `Phase impulses`.
- colour-live (gałąź `claude/live-sync-92`, commit `63b7300`): daemon scalar `4f0332d3…`, `EQUAL`; NEON
  `5efd8727…`, dwie kompilacje identyczne; `s8_1_15m36.ph` i `s8_6_15m36.ph` zgodne z `SHA256SUMS.txt`;
  `cbars_full.ph` niezgodny.
- Skrypt `tools/pilots/footprint_1600.sh`: `bash -n` czysty; `snap`, `gate` i `compare` (`none`, `try`, `session`,
  `end`, `final`) przetestowane offline z udawanym adb na udawanym systemie plików. **Na prawdziwych goglach nie był
  uruchamiany.** Pierwszy prawdziwy odczyt może pokazać fałszywe alarmy (np. `adbd` trybu serwisowego). Wtedy
  zatrzymaj się i wyślij odczyt.

## Dodatek 2 (opcjonalny, tylko PC): sprawdź, że dekoder z v0.5.3 powstaje z naszych źródeł

[PC] [RADIO: nie] [ZAPIS: nie]. Potrzebny Android NDK **r27d** (27.3.13750724) z developer.android.com, zgodny z sumą
podaną na stronie Google. W Git Bash, w katalogu `release/v0.4/source` repozytorium (podmień `NDK`):

```bash
NDK=/c/android-ndk-r27d; TB=$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin; SRC=tinkerglass-analog
OUT=~/test1600/stockview; mkdir -p $OUT/o
COMMON="-O2 -g0 -Wall -Wextra -Wno-unused-parameter -std=gnu11 -ffunction-sections -fdata-sections -fstack-protector-strong -D_FORTIFY_SOURCE=2"
LD="-Wl,--gc-sections -Wl,-z,max-page-size=4096 -Wl,--build-id=none -Wl,-z,relro,-z,now"
UNIT="-O3 -DCVBS_OUT_YUV"
MAP="-ffile-prefix-map=$PWD/$SRC=tinkerglass-analog -ffile-prefix-map=$PWD=."
for c in $SRC/view/*.c; do $TB/clang.exe --target=aarch64-linux-android28 $COMMON $UNIT $MAP -I $SRC/sdk -fPIE -c -o $OUT/o/$(basename $c .c).o $c; done
$TB/clang.exe --target=aarch64-linux-android28 $COMMON $UNIT -fPIE -pie $LD -Qunused-arguments -o $OUT/analog_view $OUT/o/*.o -ldl -lm
$TB/llvm-strip.exe --strip-all $OUT/analog_view
sha256sum $OUT/analog_view    # ma być 262c413d878f1f325703dd8044d25b327832369810c14617c23ddb4892d04a5c
```

U nas (Linux, NDK r27d `linux-x86_64`) wyszło `262c413d…4a5c`, 160856 bajtów, tak samo jak w paczce. Z jednym
ostrzeżeniem kompilatora (`impulse_e` nieużywana). Na Windows tego nie sprawdzaliśmy. To tylko sprawdzenie: tej
binarki **nie** wgrywasz na gogle (v0.5.3 wgrywa własną, identyczną). zig nie nadaje się do tej kompilacji: nie ma
bibliotek Androida (bionic).

## Dodatek 3: co wiadomo publicznie o Visorze (sprawdzone 14.12.2026)

- Obsługiwany jest tylko DJI Goggles 3 z firmware 01.00.1600: <https://oscarliang.com/dji-goggles-3-visor-analog-hack/>.
- Visor nie ujawnia, jakie pliki zmienia; instalacja przetrwa restart („Changes a DJI file: not disclosed”,
  „Survives a reboot: yes”): <https://www.fpvknowitall.com/dji-goggles-3-analog-mods-info-brief/>. Regulamin:
  „Visor modifies the software environment of your goggles”: <https://visor.technology/terms/>.
- „Jeden mod naraz”: „Several of them hook the same parts of the goggles. Fully uninstall one before you try
  another.” (FPV Know-It-All, jak wyżej).
- Jeden użytkownik forum: Visor blokuje root ADB innym narzędziom, nie działa obok innych modów, blokuje DJI
  Assistant 2 do czasu deinstalacji; limit ok. 4 deinstalacji (niepotwierdzone przez Visor):
  <https://intofpv.com/t-dji-goggles-3-on-analog?page=2>, <https://intofpv.com/t-dji-goggles-3-on-analog?page=3>.
- Menu Visora: górny joystick w lewo, w stronę soczewek; pluginy można włączać i wyłączać osobno:
  <https://blog.unmanned.tech/dji-goggles-3-visor-mod-osd-usb/>.
- Deinstalacja: strona Visora, Device Management → Remove; ponowna instalacja może wymagać zgody:
  <https://visor.technology/>.
- Nieznane publicznie: ścieżki plików Visora, czy wyłączony plugin zostaje wyłączony po restarcie, czy powrót do O4
  zatrzymuje procesy Visora. Dlatego odczyty w części 0.
- **Nasz pomiar (pilot, 14.12.2026, Goggles 3 na 01.00.1600 z Visorem, `part0_1600.sh` w trybie tylko-USB, nic nie
  wysłane do gogli):**
  - menu Visora otwiera się joystickiem **w lewo** (zgodnie z blog.unmanned.tech);
  - wyłączony plugin Analog VRX **zostaje wyłączony po restarcie**: w Status > Switch nie ma pozycji Analog;
  - obraz USB w Windows jest **identyczny** przy wtyczce włączonej, wyłączonej i po restarcie: `2CA3:0020`,
    `REV_0504`, MI_00 RNDIS, MI_02 pamięć masowa, MI_03…MI_07 interfejsy DJI (tu ze sterownikiem `libusb0` z DJI
    Assistant 2), **bez interfejsu ADB**. To układ, który Goggles Link (`orchestrator/winpnp.py`, `mode()`) opisuje
    jako fabryczny. Visor nie zostawia więc włączonego adb i nie da się go rozpoznać po USB (tinkerglass ma
    `REV_0540`). Plotki o „blokowaniu ADB” ten pomiar nie potwierdza ani nie obala: adb po prostu nie jest włączone.
  - Wniosek: z Visorem i bez trybu serwisowego części A i B (wymagają adb) nie da się zrobić.
- **Nasz pomiar z trybem serwisowym (ten sam pilot, 14.12.2026, `FP_SERVICE_MODE=1`, Goggles Link 1.7.0
  `e8395676…`, wtyczka Visora włączona):**
  - 1. próba (18:18): tryb serwisowy włączył się w ok. 75 s mimo Visora; `status`: `not_installed`,
    `stock_now: true`, `ro.build.version.incremental` 38460, `ro.dji.build.version` 10.00.67.17.
  - Pierwszy odczyt `snap` urwał się po kilku sekundach, w trakcie listy procesów; adb zniknęło, a Windows znowu
    pokazywał fabryczny układ USB (bez ADB), choć gogle były włączone. Kto wyłącza adb, nie wiemy (Visor? system?).
  - Z części odczytu: SELinux **Permissive** zaraz po starcie (fabrycznie Enforcing; nasz `status` i
    `--scan-report` go nie zmieniają, strażnik Goggles Link nie działał), `/vendor` tylko do odczytu,
    `gps.default.so` `57a7043d…`, brak plików tinkerglass i naszych. W `/data/local/tmp` leżą pozostałości po
    wcześniejszym użyciu Goggles Link jako monitora PC (`natartos_watchdog.sh` = wersja 1.7.0 bajt w bajt, log, stan
    `acting`, bez `.pid`, więc nic nie działa).
  - 2. próba (18:32, `tools/pilots/adbwatch_1600.sh`): `status` odmówił (kod 3) po ok. 5 min; adb się nie pojawiło.
    Pilot przerwał dalsze próby. Otwarte: czy Visor wyłącza adb lub blokuje ponowne włączenie trybu serwisowego.
  - Wniosek na dziś: na goglach z Visorem adb jest niestabilne; części A i B odkładamy do czasu bez Visora.
- Po deinstalacji tinkerglass może zostać `/vendor/tinkerglass` (tinkerglass #153):
  <https://github.com/tinkerglass-org/tinkerglass/issues/153>. Ma to znaczenie, jeżeli Visor przy ponownej instalacji
  sprawdza, czy gogle są „czyste”.
