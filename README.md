# REMOTE START ENABLER – odblokowanie zdalnego startu w EntryNav2

Mała, samodzielna aplikacja iDrive (PluginApp) dla **EntryNav2 / EntryEVO**, która odblokowuje wyszarzoną pozycję
**zdalnego startu** w menu klimatyzacji. Powstała z narzędzia diagnostycznego CdsScan po tym, jak na konkretnym aucie
(F40, EntryEvo ID5 2211) udało się tak uruchomić zdalny start.

Menu: **ConnectedDrive → REMOTE START**. Można ją mieć zainstalowaną obok GaugeApp i CdsScan — ma inne identyfikatory.

## Dlaczego pozycja jest wyszarzona

W EntryNav2 menu *Klimatyzacja → Ogrzewanie / wentylacja postojowa* wyszarza zdalny start, gdy sterownik klimatyzacji
(IHKA) przysyła niezerową wartość *ClimateFunctionAvailability* — a w F-serii prawie zawsze ją przysyła (zawiera stany
klimatyzacji, nie tylko dostępność). Steruje tym jedna instrukcja w HMI:

```
CDevCarClimate::onACFrontAvailabilityAndStates():  dla polityki widoku 8:  movne r2,#1
```

czyli „ustaw politykę 8, gdy IHKA wysłała cokolwiek ≠ 0”, a menu wyszarza pozycję, dopóki polityka 8 jest ustawiona.
Zmiana tego jednego bajtu `0x01` → `0x00` (`movne r2,#0`) sprawia, że polityka 8 nigdy się nie ustawia, więc pozycja
jest klikalna. Pozostałe polityki zostają nietknięte. Samo kliknięcie obsługuje już wątek HMI (bezpośrednie
wywołanie z wtyczki wywracało HMI).

## Ekran

Trzy wiersze (naciśnięcie = akcja):

1. **Stan w aucie** – ustawienie zdalnego startu odczytane z IHKA (tylko odczyt): `WYLACZONY` / `WLACZONY` /
   `brak w klimatyzacji` / `nieczytelny`. Naciśnięcie = odczytaj ponownie. Odświeża się też sam co 2 s.
2. **Odblokuj pozycje w menu** – naciśnięcie robi zmianę jednego bajtu w pamięci HMI. Po udanej zmianie:
   `Odblokowano – otworz menu klimatyzacji`.
3. **Podpowiedź** – co zrobić dalej.

## Jak używać w aucie

1. Zainstaluj (niżej) i zrób `reboot`.
2. **ConnectedDrive → REMOTE START**. Wiersz 1 pokaże stan zdalnego startu w IHKA.
3. Naciśnij **wiersz 2** („Odblokuj pozycje w menu”). Powinno pojawić się „Odblokowano”.
4. Przełącz raz klimatyzację albo odszranianie tylnej szyby, żeby IHKA wysłała nową wartość i menu się odświeżyło.
5. Wejdź w **Klimatyzacja → Ogrzewanie / wentylacja postojowa** – pozycja zdalnego startu powinna być aktywna.
   Kliknij ją normalnie i włącz zdalny start.
6. Ustawienie „wł.” jest zapisywane w IHKA, więc zostaje też po restarcie. Samo odblokowanie menu jest tylko w RAM i
   znika po restarcie iDrive — do zmiany ustawienia po restarcie trzeba je powtórzyć (wiersz 2).

Realne uruchomienie silnika zależy jeszcze od IHKA, BDC i DME (zamknięte auto, paliwo, **akumulator**). Przy słabym
lub oznaczonym jako zużyty akumulatorze rozruch może być odrzucony mimo włączonej funkcji — najpierw napraw akumulator.

## Bezpieczeństwo

- Zmiana jest wpisywana **tylko do pamięci RAM tego procesu** (`mprotect` + zapis bajtu + unieważnienie cache
  instrukcji, prywatna kopia kodu). **Plik na dysku nie jest ruszany**, a restart iDrive cofa zmianę. Działa też przy
  `/` tylko do odczytu.
- Wykonywana **tylko gdy 14 bajtów wokół miejsca zgadza się co do bajtu** z wersją EntryEvo ID5 2211 (sprawdzone na
  tej jednostce). Inny firmware nie jest ruszany (wiersz pokaże „Inny firmware – nie ruszono”).
- Odczyty stanu wywołują wyłącznie gettery `const` HMI, każdy sprawdzany po nazwie przez `dladdr`.
- Plik-znacznik `ungrey.started` blokuje ponowienie, gdyby HMI padło w trakcie.
- Ochrona przed pętlą restartów: 3 restarty HMI w ciągu 2 min od załadowania wyłączają aplikację (usuń
  `/var/local/data/RemoteStart/app-guard` po sprawdzeniu logu). Wyłącznik: `touch /var/local/data/RemoteStart/app.disable`.
- Log: `/var/local/data/RemoteStart/remote-start.log` (512 KB, rotowany); pusty plik `remote-start.log` na pendrivie
  włącza log tam.

**To zmienia kod działającego HMI w pamięci.** Kontrola bajtów chroni przed trafieniem w złe miejsce, ale w razie
problemu możliwy jest restart iDrive (plik na dysku i tak nie jest ruszony).

## Instalacja (EntryNav2)

Paczka: `dist/remote-start-entrynav2.tar` (ok. 40 KB).

```sh
scp dist/remote-start-entrynav2.tar root@169.254.1.0:/tmp/
ssh root@169.254.1.0
```

Na jednostce:

```sh
cd /tmp && rm -rf rse && mkdir rse && tar -xf remote-start-entrynav2.tar -C rse && cd rse
md5sum -c MD5SUMS
mount -o remount,rw /
mkdir -p /opt/hmi/data/ro/Plugins/RemoteStart
rm -f /opt/hmi/data/ro/Plugins/RemoteStart/*
cp opt/hmi/data/ro/Plugins/RemoteStart/* /opt/hmi/data/ro/Plugins/RemoteStart/
chmod 755 /opt/hmi/data/ro/Plugins/RemoteStart/libRemoteStart.so
sync
cd / && md5sum -c /tmp/rse/MD5SUMS
mount -o remount,ro /
reboot
```

**`mount: / is busy` przy aktualizacji jest normalne** (HMI trzyma jeszcze otwartą starą bibliotekę). Pliki są już
zapisane (`sync` + `md5sum -c` wyżej), więc wystarczy `reboot`. `rm -f` przed `cp` jest ważne — nie nadpisuj w miejscu
biblioteki, z której HMI korzysta.

Odinstalowanie:

```sh
mount -o remount,rw /
rm -rf /opt/hmi/data/ro/Plugins/RemoteStart
sync
mount -o remount,ro /
rm -rf /var/local/data/RemoteStart
reboot
```

## Budowanie

- `python3 make_db.py`: XML, teksty, ikona, `src/enabler_ids.hpp` (bez Pillow).
- `make check` (WSL, g++): testy cyklu życia i logiki na atrapie frameworka, dla obu wariantów.
- EntryNav2: obraz Dockera `gauge-entrynav2-tc` (ten sam co GaugeApp/CdsScan), z PowerShella:
  `docker run --rm -v "${PWD}:/work" -w /work gauge-entrynav2-tc make entrynav2-dist`.
- NBT Evo (niesprawdzone; odblokowanie dotyczy tylko EntryNav2): `build_nbt.bat`.
- Biblioteki BMW w `lib/` nie są częścią projektu (`.gitignore`). Biblioteka wymaga tylko `GLIBC_2.4`; symbole HMI
  (`hmiplugin`, `CDevCarClimate`, `CPxyClimate`) są rozwiązywane przez `dlsym` w czasie działania, więc ich brak nie
  blokuje załadowania.

## Jak to znaleziono

Adres i bajty instrukcji wyszarzającej, ścieżka do obiektu klimatyzacji i mapowanie wariantów kodowania wyszły z
analizy `HmiMain3D` i `libhmicoding.so` tej jednostki — opisane w historii narzędzia `../HU_Tools/CdsScan`.

Licencja: PolyForm Noncommercial 1.0.0 (wzorce z NbtAad / entry-aad).
