# postgres_profiler

Wielowątkowy profiler obciążeniowy PostgreSQL w C++ (praca inżynierska). Generuje obciążenie z wielu wątków,
w tych samych przedziałach czasu próbkuje zasoby kontenera Docker (CPU, RAM, I/O) przez Docker Engine API,
zapisuje surowe dane, a skrypty Pythona liczą wskaźniki i generują wykresy oraz raporty.
Cała obsługa odbywa się w jednym programie z interfejsem terminalowym (`profiler`).

## Instrukcja wdrożenia

Opis kolejnych czynności prowadzących od czystego komputera z systemem Windows do działającego profilera. Polecenia systemowe uruchamia się w terminalu dystrybucji Linux działającej w WSL2, o ile nie zaznaczono inaczej.

### 1. WSL2 i Ubuntu 24.04

W PowerShell uruchomionym z uprawnieniami administratora:

```powershell
wsl --install -d Ubuntu-24.04
```

Po restarcie komputera należy dokończyć konfigurację dystrybucji, ustawiając nazwę użytkownika i hasło.

### 2. Docker Desktop

Należy zainstalować Docker Desktop dla systemu Windows z włączoną integracją z WSL2 (Settings → Resources → WSL integration, wybrać dystrybucję Ubuntu). Poprawność instalacji potwierdza polecenie `docker version` w terminalu Ubuntu, które powinno zwrócić wersję klienta i serwera. Docker Desktop musi działać podczas pomiarów, ponieważ profiler komunikuje się z kontenerem przez Docker Engine API. Zasoby dostępne dla kontenerów określa konfiguracja WSL2 (limity pamięci i liczby procesorów w pliku `.wslconfig` w katalogu domowym użytkownika Windows); limity ustawiane w eksperymentach nie mogą ich przekraczać.

### 3. Pakiety systemowe

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build libpq-dev zlib1g-dev nlohmann-json3-dev libgtest-dev python3-venv
```

Biblioteki libpqxx i FTXUI nie są instalowane z pakietów systemowych: są pobierane z GitHuba przy pierwszej konfiguracji projektu i budowane razem z nim, więc potrzebny jest wtedy dostęp do Internetu.

### 4. Przygotowanie kodu

Kod należy umieścić w katalogu w systemie plików dystrybucji Linux (np. w katalogu domowym), a nie na dysku Windows, ponieważ dostęp przez system plików Windows jest znacznie wolniejszy i wydłuża budowanie. W katalogu projektu trzeba utworzyć plik `.env` z danymi dostępowymi do bazy (jest pomijany przez git); hasło należy zastąpić własnym:

```bash
printf 'POSTGRES_USER=profiler\nPOSTGRES_PASSWORD=<hasło>\nPOSTGRES_DB=profiler_db\n' > .env
```

### 5. Budowanie i środowisko Pythona

```bash
cmake -S . -B build -G Ninja && cmake --build build
python3 -m venv .venv && .venv/bin/pip install -r python/requirements.txt
```

Pierwsza konfiguracja trwa dłużej, bo obejmuje pobranie i kompilację bibliotek zewnętrznych. Wynikiem jest `build/profiler`, a `.venv` zawiera NumPy, pandas, Matplotlib i pytest w wersjach z `python/requirements.txt`.

### 6. Testy

```bash
ctest --test-dir build --output-on-failure
.venv/bin/python -m pytest python
```

Testy integracyjne wymagają działającego Docker Desktop i pliku `.env`; bez bazy danych są pomijane, a testy jednostkowe nadal się wykonują.

### 7. Uruchomienie

Z katalogu projektu:

```bash
build/profiler
```

Jeżeli kontener z bazą nie działa, aplikacja uruchamia go sama z limitami wybranymi w konfiguracji pomiaru. Przy pierwszym pomiarze każdej bazy ładowane są dane dla wybranego wariantu normalizacji, co wydłuża pierwszy przebieg. Wyniki trafiają do katalogu `wyniki/<eksperyment>`, a raport PDF otwiera się z aplikacji przyciskiem po zakończeniu pomiaru lub na ekranie wyników poprzednich pomiarów.

W menu: **Pomiar OLTP** (scenariusze `join_read` i `write_tx`) / **Pomiar OLAP** (scenariusz `analytical`) z wyborem badanej
bazy, wariantów normalizacji, wątków, limitów CPU i RAM kontenera, liczby powtórzeń i monitoringu (podgląd liczby przebiegów
i czasu), **Ocena narzutu profilera** oraz **Wyniki poprzednich pomiarów** (otwarcie raportu PDF, ponowna analiza).
Jeśli kontener bazy nie działa, aplikacja uruchamia go sama z wybranymi limitami. Po pomiarach automatycznie wykonywana jest
analiza w Pythonie i powstaje raport PDF, który otwiera przycisk na ekranie końcowym (w WSL2 w przeglądarce PDF systemu Windows).
Klawisze: `↑↓`/`Tab` nawigacja, `Spacja`/`Enter` wybór, `Esc` powrót, `q` wyjście.

## Struktura

| Ścieżka | Zawartość |
| --- | --- |
| `src/main.cpp`, `src/version.*` | punkt wejścia |
| `src/config/` | konfiguracja eksperymentu, walidacja, presety OLTP/OLAP, połączenie z `.env` |
| `src/catalog/` | definicja badanej bazy: wczytanie i walidacja `bazy/<id>/baza.json` |
| `src/workload/` | połączenie z PostgreSQL (`session`), ładowanie danych (`dataset_loader`), operacje z definicji bazy i wątki obciążenia |
| `src/monitor/` | własny klient HTTP po gnieździe UNIX, klient Docker API, wątek próbkujący zasoby kontenera |
| `src/experiment/` | orkiestrator przebiegów, macierz parametrów, zapis surowych danych (CSV gzip + `metadata.json`) |
| `src/app/` | logika interfejsu: model edytora, kontroler kampanii (pomiary → analiza), plany |
| `src/tui/` | widoki interfejsu (FTXUI) |
| `src/util/` | zegar, logowanie, uruchamianie procesów |
| `python/` | analiza: wczytanie, wskaźniki, wykresy, raport PDF, narzut, porównanie z pgbench; testy w `python/tests/` |
| `bazy/<id>/` | jedna badana baza (patrz niżej): `sklep`, `pilka`, `iot` |
| `tests/` | testy C++ (`unit/`, `integration/`) i próbka odpowiedzi Docker API |
| `docker-compose.yml` | kontener PostgreSQL 18 (limity CPU/RAM podawane przez aplikację) |
| `CMakeLists.txt`, `.clang-format`, `.gitignore` | budowanie i styl |
| `wyniki/` | **generowane** (poza repozytorium): `wyniki/<eksperyment>/{raw,processed,report}` (`report/report.pdf`) |

## Jak to działa

- Dla każdego przebiegu (kombinacja: baza × wariant schematu × scenariusz × wątki × limity CPU/RAM × powtórzenie)
  aplikacja ładuje dane (przy zmianie wariantu), ustawia limity kontenera przez Docker API, czyści stan bazy
  i jednocześnie zwalnia wszystkie wątki obciążenia (rozgrzewka → pomiar → wygaszanie).
- Każdy wątek ma własne połączenie libpqxx i bufor wyników; zapytania i próbki Docker API mają czas z jednego zegara monotonicznego (`steady_clock`), dzięki czemu leżą na wspólnej osi czasu.
  Para (zegar monotoniczny, zegar ścienny) w `metadata.json` pozwala przeliczyć znacznik czasu z Docker API.
- Obciążenie działa w pętli zamkniętej (kolejna operacja zaraz po poprzedniej), więc wynik to maksymalna
  przepustowość dla danej liczby połączeń i limitów zasobów.
- Dane generuje serwer (`generate_series`) i są deterministyczną funkcją `(skala, ziarno)`: zawartość logiczna
  jest taka sama we wszystkich trzech wariantach schematu (sprawdza to zapytanie `check` każdej bazy).

Scenariusze są wspólne dla wszystkich baz: `join_read` (odczyt z łączeniem tabel), `write_tx` (transakcja zapisu)
i `analytical` (zapytania analityczne). Każda baza w `baza.json` przypisuje im własne operacje z wagami, więc te same
scenariusze można porównywać między bazami.

## Badane bazy

Każda baza leży w osobnym katalogu `bazy/<id>/` i w osobnej bazie PostgreSQL `profiler_<id>`; wybiera się ją
w oknie pomiaru, a identyfikator trafia do parametrów przebiegu, `metadata.json` i nazwy eksperymentu
(`wyniki/oltp-pilka/...`). Dostępne: `sklep` (sklep internetowy, średnio szerokie tabele), `pilka`
(replika części Transfermarkt: bardzo szerokie tabele, daty, wartości logiczne), `iot` (telemetria czujników:
wąska tabela pomiarów, `jsonb`, `inet`, `macaddr`, tablice).

Nowa baza = nowy katalog (najprościej skopiować `bazy/sklep` i zmienić zawartość); program wykrywa ją przy
starcie, a błędy definicji pokazuje w menu. Katalogi zaczynające się od `_` są pomijane.

| Plik | Zawartość |
| --- | --- |
| `baza.json` | `id` (= nazwa katalogu), `title`, `description`, `sizes` (liczba wierszy: stała albo `"N*scale"`), `operations` (zapytanie + generatory parametrów: `int`, `float`, `text`, `choice`, `date`, `seq`; operacje zapisu z listami i pętlą `foreach`), `scenarios` (operacja → waga dla każdego z 3 scenariuszy) |
| `dane.sql` | generator danych w schemacie `nf3` (podstawienia: `{scale}`, `{seed}` i każdy rozmiar z `sizes`) |
| `nf3/` | `schema.sql`, `indexes.sql`, `queries.sql` |
| `nf2/`, `nf1/` | to samo oraz `populate.sql` (wypełnienie z `nf3.*`) |

Zapytania w `queries.sql` mają postać `-- name: <nazwa>` + SQL z parametrami `$1, $2...`. Każdy wariant musi
mieć zapytanie `check` (odcisk zawartości, taki sam we wszystkich wariantach) oraz `cleanup`, jeśli baza ma
operacje zapisu (usuwa wiersze o identyfikatorach >= `{generated_base}` utworzone przez obciążenie).

## Format wyników

Przebieg = katalog `wyniki/<eksperyment>/raw/<czas>-<baza>-<wariant>-<scenariusz>-t<wątki>-c<cpu>-m<ram>-r<n>/`:
`metadata.json` (parametry, konfiguracja, granice faz, środowisko, wersje, zużycie zasobów samego profilera),
`queries.csv.gz` (operacja: wątek, typ, start, czas, wynik), `resources.csv.gz` (próbki Docker API: CPU, pamięć,
odczyt i zapis dysku). Czasy w CSV liczone są w ns od chwili startu obciążenia.
Do analizy brane są tylko operacje z okna pomiarowego. `processed/` zawiera tabele zbiorcze (średnia, mediana,
p95/p99, przepustowość, CPU/RAM/IO, przedziały ufności 95% z powtórzeń), `report/` raport PDF i wykresy PNG (`plots/`).

## Ocena narzutu

Okno „Ocena narzutu profilera” wykonuje to samo obciążenie bez monitoringu i z monitoringiem Docker API
co 1000, 100 i 10 ms (powtórzenia przeplatane), porównuje wyniki z przedziałem ufności
różnicy średnich, podaje zużycie CPU i pamięci przez sam profiler oraz porównuje z `pgbench`
(z obrazu `postgres:18`). Ocena jest wykonywana na bazie `sklep` ze stałymi parametrami.

## Testy

```bash
ctest --test-dir build --output-on-failure     # C++; testy integracyjne używają bazy z .env (bez niej są pomijane)
.venv/bin/python -m pytest python              # Python
cmake -S . -B build-asan -G Ninja -DPROFILER_SANITIZER="address,undefined" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  && cmake --build build-asan && ctest --test-dir build-asan
cmake -S . -B build-tsan -G Ninja -DPROFILER_SANITIZER=thread -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  && cmake --build build-tsan && setarch -R ctest --test-dir build-tsan   # TSan wymaga wyłączonego ASLR (WSL2)
```

Uwaga: libpqxx jest budowana razem z projektem (FetchContent), bo pakiet systemowy Ubuntu jest zbudowany
w C++17 i nie linkuje się z kodem C++20.
