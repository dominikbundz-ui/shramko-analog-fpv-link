# gatereplay: wirtualne bramki Whoop Gates na nagraniu, bez gogli

`gatereplay` uruchamia na komputerze **ten sam kod**, którym mod Tinkerglass
[Whoop Gates](https://github.com/quintin-online/tinkerglass-mod-whoopgates) (v0.2.4, AGPL-3.0-or-later) szuka
AprilTagów, śledzi je i rysuje bramki w goglach. Zamiast pamięci wyświetlacza gogli czyta klatki z pliku wideo,
a bramki nakłada na nagranie. Nic nie jest instalowane ani uruchamiane na goglach.

Własny kod tego narzędzia to tylko zastępstwo wyświetlacza (`gatereplay.c`, funkcje `wg_panel_*`) i skrypty.
Znajdowanie markerów, poza, śledzenie, kalibracja obiektywu, kształty bramek i PDF są z Whoop Gates bez zmian.

## Co umie

| Polecenie | Co robi |
|---|---|
| `gatereplay sheets "A4 0 1 0 0;0 1 1 0;" gates.pdf` | PDF do druku: strona z markerem na każdą bramkę, na końcu strona kalibracyjna. Tak samo jak *Print gates* w goglach. Bramka = `kształt rozmiar kolor strona` jako numery z list Whoop Gates (`contract.json`). |
| `calibrate.sh KALIBRACJA.mp4 obiektyw_X/` | Obiektyw kamery z nagrania strony kalibracyjnej. Zapisuje `obiektyw_X/lens` w formacie Whoop Gates (ten sam plik, który gogle trzymają w folderze moda). |
| `replay.sh LOT.mp4 obiektyw_X/ WYNIK.mp4` | Nagranie z bramkami + `WYNIK.csv` (na klatkę: szukanie, znalezione markery, narysowane bramki, głębokość najbliższego markera wzdłuż osi kamery w mm). |
| `replay.sh ... --figure "gate:700:600:250@1200" --marker-mm 480 --card-tilt 45` | Figura 3D (bramka z głębią albo pudło, `figure.c`, nie z Whoop Gates) stojąca na podłodze, zakotwiczona do ręcznie zrobionego kartonu leżącego płasko albo opartego. CSV ma wtedy pozycję kartonu w mm. |
| `slam/figure_drift.py`, `slam/short_hold.py`, `slam/make_variant.py` | Pomiar, jak daleko ucieka figura bez kartonu: SLAM (ORB-SLAM3) albo tanie podtrzymanie, względem prawdziwej trajektorii z publicznego nagrania (TUM-VI). |

Opcje `replay.sh`, żeby było bliżej gogli: `--search-every 3 --half` (szukanie w całym obrazie rzadziej i
w połowie rozdzielczości, jak 2 z 3 wyszukiwań w goglach), `--ahead 16` (rysowanie z wyprzedzeniem, jak w goglach).
Domyślnie narzędzie szuka w każdej klatce w pełnej rozdzielczości, czyli pokazuje górną granicę tego, co da kod.

## Budowanie

```sh
git clone https://github.com/tinkerglass-org/tinkerglass
git clone https://github.com/quintin-online/tinkerglass-mod-whoopgates tinkerglass/mods-external/whoopgates
git -C tinkerglass/mods-external/whoopgates checkout v0.2.4
tools/gatereplay/build.sh "$PWD/tinkerglass"
```

Potrzebne: kompilator C, `ffmpeg`/`ffprobe`, `python3`. Test na symulowanym przelocie i symulowanej kalibracji
(dodatkowo `pdftoppm` i `numpy`): `tools/gatereplay/test/run_test.sh "$PWD/tinkerglass"`.

## Jeden obiektyw na kamerę

Whoop Gates w goglach trzyma **jeden** obiektyw; po zmianie drona trzeba kalibrować od nowa. Tu każdy dron ma
swój folder z plikiem `lens`. Według rejestru floty (27.12.2026) potrzebne są osobne kalibracje:

| Folder | Drony | Kamera |
|---|---|---|
| `obiektyw_o4wide_m65` | Meteor 65 Pro II | DJI O4 Wide, fabrycznie 159° |
| `obiektyw_o4wide_m75` | Meteor75 Pro II | DJI O4 Wide (wariant modułu do potwierdzenia) |
| `obiektyw_nimble65` | Nimble65 | O4 (Lite) + adapter RateFPV, soczewka nieznana |
| `obiektyw_meteorate75` | Meteorate 75 | O4 (Lite) + kanopa RATEFPV Wide FOV, jeśli założona |
| `obiektyw_e03` | Tinyhawk Aero | analog EMAX E03, po naprawie |

Dwa O4 Wide mają ten sam typ obiektywu, ale każdy egzemplarz siedzi trochę inaczej, więc najdokładniej jest
skalibrować oba. Dwóch Lite z różnymi częściami RateFPV nie łącz w jedną kalibrację.

## Jak przygotować i nagrać (bez drukarki, karton na środku pokoju)

Jedna instrukcja dla wszystkich dronów. Zastępuje poprzednią wersję z wydrukami. Kto ma drukarkę, może dalej użyć
`gates.pdf`, ale karton opisany niżej jest lepszy do figury na środku pokoju.

**A. Karton z markerem (raz, ok. 30 min).** Wzór: `wzor-kartonu-marker85.png` w plikach projektu (marker 85,
tag36h10, 8 × 8 kratek plus 1 pusta kratka marginesu dookoła).
1. Karton co najmniej **60 × 60 cm** i kratka **6 cm**. Czarny kwadrat ma wtedy 48 × 48 cm. Przytnij karton dokładnie
   do 10 × 10 kratek: figura liczy wysokość od dolnej krawędzi kartonu. Większy karton: kratka 8 cm (karton 80 cm).
   Kratka 4 cm (karton 40 cm) działa tylko w małym pokoju, do ok. 2 m.
2. Ołówkiem i linijką narysuj siatkę. **Najważniejsze są 4 rogi czarnego kwadratu**, bo z nich liczona jest pozycja:
   obie przekątne muszą być równe z dokładnością ±3 mm. Kratki w środku mają być tylko czytelne.
3. Czarne pola zaklej **matową** czarną taśmą (gaffer, taśma tekstylna). Zwykła izolacyjna błyszczy i odbija lampy.
   Jasne pola to goły karton. Jeśli karton jest ciemnobrązowy, podklej jasne pola zwykłą białą kartką.
4. Zmierz bok czarnego kwadratu w mm, na przykład 480. To liczba do `--marker-mm`.

**B. Ustawienie w pokoju.**
1. Karton na środku pokoju, **oparty pod kątem ok. 45°** (o pudełko, krzesło, stos książek), dolną krawędzią na
   podłodze, krawędzią „GÓRA” wzoru do góry, przodem do miejsca startu. Płasko na podłodze też działa, ale whoop na
   30–60 cm widzi go wtedy zbyt płasko i gubi go już od 2–3 m (symulacja: `test/floorsweep.c`).
2. Zmierz kąt oparcia (kątomierz w telefonie). To liczba do `--card-tilt`; płasko to 0.
3. Figura stoi względem kartonu: „przed” to kierunek od dolnej do górnej krawędzi kartonu, po podłodze. Zostaw
   wolne miejsce tam, gdzie ma stać figura.
4. Gołe ściany utrudnią późniejszy SLAM (figura bez kartonu). Kilka plakatów albo pasków taśmy na ścianach pomoże.

**C. Kalibracja obiektywu z ekranu (bez drukarki), osobno dla każdego drona.** Układ kartonu nie ma na nią wpływu.
1. Na laptopie lub monitorze (co najmniej 13") otwórz na pełnym ekranie `kalibracja-na-ekran-fhd.png` (albo
   `-4k.png` dla ekranu 4K). Jasność na maksimum, bez odblasków lamp i okna na ekranie.
2. Ustawienia kamery i gogli jak do lotów: te same proporcje (4:3 lub 16:9), tryb FOV, tryb transmisji i liczba
   klatek (powyżej 60 kl/s DVR gogli zapisuje co drugą klatkę). Przy RockSteady O4 ma tylko tryb Standard, więc go
   też nie zmieniaj. Każda zmiana to inny obiektyw i nowa kalibracja.
3. Dron w ręku, rozbrojony, bez śmigieł. Pole markerów ma zajmować mniej więcej połowę wysokości obrazu. Dla ekranu
   15,6" to ok. 25 cm od ekranu dla O4 Wide i ok. 35 cm dla O4 Lite bez nakładki (z modelu obiektywu, nie zmierzone).
   Dla innego ekranu: odległość ≈ wysokość pola markerów / (2 · tan(kąt pionowy / 4)).
4. Nagraj DVR w goglach przez ok. 1 minutę. Powoli przesuwaj obraz ekranu po całym kadrze, łącznie z rogami. W kilku
   miejscach przytrzymaj 1 s, raz przechyl drona w lewo i w prawo, raz w górę i w dół. Ograniczaj OSD.
5. `calibrate.sh KALIBRACJA.mp4 obiektyw_X/`. Jeśli czegoś brakuje, wypisze to (`closer`, `further`, `left`,
   `slower`, `tilt`).

**D. Nagranie lotu (DVR w goglach, z Visorem, nic na goglach się nie zmienia).**
1. Kontrola, 10 s: dron w ręku dokładnie 1,00 m przed kartonem (miarka do środka kartonu), przytrzymaj 3 s, potem
   2,00 m. To sprawdza kalibrację i rozmiar kartonu na prawdziwym obiektywie.
2. Start 3–4 m przed kartonem. Pierwsze 2–3 s leć spokojnie, z kartonem w kadrze. Z takiego fragmentu ma być
   liczona kotwica dla SLAM, czyli figury bez kartonu. Rysowanie figury przez SLAM na Twoim nagraniu to następny
   etap; teraz `replay.sh` rysuje figurę, gdy karton jest w kadrze, i jeszcze przez 0,7 s po jego zniknięciu.
3. Potem lataj normalnie: przeloty nad figurą, zakręty, powroty. Wracaj co jakiś czas z kartonem w kadrze, żeby
   figura mogła się „poprawić”.
4. Na komputerze:
   `replay.sh LOT.mp4 obiektyw_X/ WYNIK.mp4 --no-gates --marker-mm 480 --card-tilt 45 --figure "gate:700:600:250@1200"`
   (bramka 70 × 60 cm, głęboka 25 cm, 1,2 m za środkiem kartonu). Pudło: `--figure "box:300:300:300@500,-700"`.

**Ważne: w goglach na żywo karton jeszcze nie da figury 3D.** Whoop Gates 0.2.4 rysuje swoją bramkę w płaszczyźnie
kartki i zakłada marker 160 mm. Oparty karton 48 cm dałby bramkę przechyloną i w złej skali. Figura 3D jest na razie
tylko w `gatereplay`. Na żywo wymagałaby zmiany w modzie i Tinkerglass zamiast Visora.

## Co jest sprawdzone, a co nie

- Sprawdzone na komputerze: testy hosta Whoop Gates 0.2.4 na tinkerglass `965db8e` z modem Analog v0.9.0 obok
  (307 z 310 zaliczonych; 2 pominięte i 1 niezaliczony tylko dlatego, że testy szły jako root, który może
  ustawić priorytet czasu rzeczywistego).
- `test/run_test.sh` sprawdza mało: kamera symulowana testową kamerą Whoop Gates (idealne rybie oko, czyli model
  obiektywu Whoop Gates z k1 = k2 = 0, 4:3, bez rozmycia ruchu i nierównego światła). Przelot z 3 m do 0,6 m prosto
  na marker dostaje **prawdziwy** obiektyw, nie skalibrowany: bramka w 90 z 90 klatek, głębokość markera w granicach
  10 % w 90 z 90 (mediana 1,4 %). Nie ma przelotu przez bramkę i nie sprawdza położenia bramki na obrazie. Osobno
  symulowana kalibracja odtwarza znany obiektyw z dokładnością poniżej 1 piksela.
- Przegląd z rozmyciem ruchu (symulacja, nadlot z 5 m): rozmycie 2 px skraca zasięg wykrycia z 5 m do ok. 2 m,
  4 px do ok. 1 m, 7 px to brak wykrycia. Gdy bramka już jest, głębokość jest dokładna; problemem jest wykrycie.
- Karton na podłodze (`test/floorsweep.c`, renderer własny, wykrywanie i poza z Whoop Gates, idealne rybie oko
  159° i 118°, 1920 × 1080): płasko wykryty w 25–28 z 36 widoków (zawodzi przy kącie patrzenia poniżej 10°), oparty
  pod 45° w 36 z 36 (Lite 26 z 26) przy rozmyciu do 12 px; błąd punktu 1 m nad kartonem 4–6 mm (mediana). Przy
  30 px rozmycia wykrycie spada do ok. 40 %. Bez kompresji, odblasku taśmy i krzywej siatki.
- Figura 3D w `run_test.sh`: przelot nad kartonem opartym pod 45°, figura na 55 z 55 klatek z kartonem w kadrze,
  pozycja kartonu w granicach 0,26 % (mediana).
- Figura bez kartonu, offline: ORB-SLAM3 na TUM-VI room1 (fisheye, motion capture), poza z chwili klatki, kotwica
  z 2 s „widzenia kartonu”: mediana 1,2–2 cm / 0,3–0,5° do 10 s bez kartonu, także przy ruchu przyspieszonym 3×
  (zakręty do 650°/s); z rozmyciem 90. percentyl rośnie do dziesiątek cm. Szczegóły w raporcie
  `figura-bez-kartonu-2026-12-27.md` w plikach projektu. Nie sprawdzone na gołych ścianach ani na nagraniu whoopa.
- **Niesprawdzone:** prawdziwe nagranie z gogli (rozmycie ruchu, kompresja DVR, światło). Pierwsze prawdziwe nagranie
  to właściwy test.
- Narzędzie pokazuje bramki na tym samym obrazie, z którego je liczy. W goglach bramka idzie za obrazem
  z opóźnieniem (autor zmierzył typowo 0 ms na O4 Wide i 11 ms na analogu); tego narzędzie nie odtwarza.

## Licencje

Narzędzie: AGPL-3.0-or-later. Łączy się z kodem Whoop Gates (AGPL-3.0-or-later, NOTICE z warunkami toolya 7(b)),
NAPA (GPL-3.0-only), kodami AprilTag (BSD-2-Clause) i `tgc.c` platformy Tinkerglass (AGPL-3.0-or-later).
Żaden z tych plików nie jest skopiowany do tego repozytorium: `build.sh` kompiluje je z checkoutu.
