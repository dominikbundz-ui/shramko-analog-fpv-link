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

## Jak nagrać (bez zmian w goglach, z Visorem)

1. **Wydrukuj** `gates.pdf` w skali 100 % („rozmiar rzeczywisty”, nie „dopasuj”), na matowym papierze, bez
   laminowania. Sprawdź linijką: linia na dole strony ma 100 mm, czarny kwadrat markera bramki 160 mm.
   Przyklej kartki do kartonu albo pianki, żeby były płaskie.
2. **Te same ustawienia przy kalibracji i przy lotach:** te same proporcje (4:3 albo 16:9), ten sam tryb FOV, ten sam
   tryb transmisji i liczba klatek (przy kamerze powyżej 60 kl/s DVR gogli zapisuje co drugą klatkę). RockSteady
   według DJI nie zmienia obrazu na żywo, ale przy nim O4 ma tylko tryb Standard, więc też go nie zmieniaj.
   Każda zmiana tych ustawień to inny obiektyw i nowa kalibracja.
3. **Nagrywaj DVR w goglach** (to, co widzisz), a nie nagranie z kamery drona: to ma inną rozdzielczość i kadr.
   Jeśli nagrywanie pozwala pominąć OSD, pomiń je; jeśli nie, ogranicz elementy OSD Betaflight na czas nagrań,
   bo napisy w rogach mogą zasłaniać markery przy kalibracji.
4. **Kalibracja, osobno dla każdego drona** (rozbrojony, najlepiej bez śmigieł, dron w ręku): połóż ostatnią stronę
   PDF płasko. **Pole markerów** (5 rzędów, ok. 22 cm) ma zajmować mniej więcej połowę wysokości obrazu, czyli
   krawędzie kartki prawie przy górze i dole kadru. To mniej więcej 25–42 cm dla O4 Wide i 33–55 cm dla O4 Lite
   bez nakładki (wyliczone z modelu obiektywu, nie zmierzone). Nagraj ok. 1 minuty: powoli przesuwaj kartkę po
   całym kadrze, wszystkie 4 kolumny i 3 rzędy, łącznie z rogami. W kilku miejscach przytrzymaj ją 1 s, raz pochyl
   drona w lewo i prawo, raz w górę i dół. Ruch ma być wolny, bez rozmycia, pokój jak najjaśniejszy.
   `calibrate.sh` wypisze, czego brakuje (`closer`, `further`, `left`, `slower`, `tilt`), jeśli nagranie nie wystarczy.
5. **Kontrola kalibracji, 10 s:** dron w ręku dokładnie 1,00 m przed markerem bramki (miarka), przytrzymaj 3 s,
   potem 2,00 m. Kolumna `depth_mm` w CSV pokaże wtedy błąd kalibracji na prawdziwym obiektywie.
6. **Lot. Nie wieszaj kartek na ścianie:** bramka leży w płaszczyźnie kartki, więc kartka na ścianie daje bramkę
   narysowaną na ścianie. Postaw kartkę pionowo na wolno stojącej, sztywnej podpórze (oparcie krzesła, pudło,
   statyw), przodem do kierunku nadlotu; kartka działa tylko od przodu. Bramka „medium” (otwór 483 mm) ustawiona
   „LEFT” stoi ok. 19–73 cm w lewo od środka markera i ±26 cm w pionie wokół niego, więc potrzebujesz ok. 80 cm
   wolnego miejsca po stronie bramki, środka markera na wysokości ok. 0,5 m lub wyżej i miejsca na wylot za kartką.
   Nadlot w ostatnim 1–2 m prowadź prosto: przy rozmyciu ruchu marker przestaje być czytany.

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
- **Niesprawdzone:** prawdziwe nagranie z gogli (rozmycie ruchu, kompresja DVR, światło). Pierwsze prawdziwe nagranie
  to właściwy test.
- Narzędzie pokazuje bramki na tym samym obrazie, z którego je liczy. W goglach bramka idzie za obrazem
  z opóźnieniem (autor zmierzył typowo 0 ms na O4 Wide i 11 ms na analogu); tego narzędzie nie odtwarza.

## Licencje

Narzędzie: AGPL-3.0-or-later. Łączy się z kodem Whoop Gates (AGPL-3.0-or-later, NOTICE z warunkami toolya 7(b)),
NAPA (GPL-3.0-only), kodami AprilTag (BSD-2-Clause) i `tgc.c` platformy Tinkerglass (AGPL-3.0-or-later).
Żaden z tych plików nie jest skopiowany do tego repozytorium: `build.sh` kompiluje je z checkoutu.
