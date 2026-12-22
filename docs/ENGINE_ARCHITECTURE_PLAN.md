# Euzebia3D — architektura silnika i projektów dem

Status: koncepcja do dyskusji. Dokument opisuje kierunek rozwoju niezależny od bieżącej refaktoryzacji framebuffera, opisanej w [FRAMEBUFFER_REFACTOR_PLAN.md](FRAMEBUFFER_REFACTOR_PLAN.md).

## 1. Cel

**Jedno demo – wiele platform.** Każde demo stworzone w Euzebia3D powinno docelowo dać się zbudować i uruchomić na wszystkich platformach wspieranych przez silnik, z tego samego projektu i wspólnego kodu scen.

Wspólny silnik dostarcza mechanizmy graficzne, audio i obsługę sprzętu, a orkiestrator odpowiada za przebieg dema. Projekt konkretnego dema definiuje jego sceny, zasoby, efekty i konfiguracje platformowe. Dodanie obsługi nowej platformy do silnika powinno umożliwić uruchomienie istniejących dem również na tej platformie.

Docelowo projekt powinien dać się zbudować zarówno z wiersza poleceń, jak i z potencjalnego edytora. Wygenerowana aplikacja lub firmware korzysta z mechanizmów wybranych dla konkretnej platformy i potrzeb danego dema.

### 1.1. Zasady przenośności

- Sceny, efekty, kolejność zdarzeń i źródłowe zasoby są częścią jednego wspólnego projektu.
- Kod scen korzysta z publicznego API silnika i orkiestratora. Różnice sprzętowe są obsługiwane przez backendy i wspólne mechanizmy silnika.
- Platforma wpływa na rozdzielczość, precyzję kolorów, format bufora, jakość zasobów, dostępny budżet pamięci i wydajność renderowania.
- Profil platformy może dostosowywać parametry jakości efektów, limit prymitywów i rozmiar danych. Przebieg dema, jego zawartość i synchronizacja pozostają spójne.
- Funkcje silnika dostępne dla scen powinny posiadać przenośny kontrakt i odpowiednią implementację lub ścieżkę zastępczą na każdej wspieranej platformie. Wymagania wykraczające poza możliwości sprzętu należy wykrywać na etapie budowania i rozwiązywać przez dostosowanie profilu, zasobów lub wspólnej implementacji efektu.
- Test przenośności polega na zbudowaniu tego samego projektu dla wszystkich wspieranych platform. Różnice jakości obrazu wynikające z możliwości platform są dopuszczalne, przy zachowaniu tego samego dema.

## 2. Punkt wyjścia

Obecna architektura ma już podstawy do takiego podziału.

- `libs/engine_api/engineApi.h` udostępnia publiczne API oparte na `e3d_EngineContext`.
- `libs/CMakeLists.txt` definiuje biblioteki poszczególnych modułów i wspólny target `Euzebia3D_libs`.
- `EUZEBIA3D_PLATFORM` wybiera implementacje Windows lub Pico na etapie konfiguracji CMake. W niektórych modułach istnieją odrębne pliki implementacji platformowych.
- Główny `CMakeLists.txt` oraz README przewidują użycie silnika z nadrzędnego projektu przez `add_subdirectory()`.
- `Euzebia3D.c` pełni obecnie funkcję przykładowej aplikacji, która inicjalizuje silnik, aktualizuje scenę, renderuje klatki i obsługuje fragmenty związane z platformą.
- `storage/` przechowuje zasoby konkretnej aplikacji, a `tools/` zawiera narzędzia do konwersji modeli i grafiki oraz budowania aplikacji.

Kolejnym krokiem jest wyraźne wydzielenie wspólnego kodu prowadzącego demo oraz systemu konfiguracji i budowania projektu. Warto oprzeć je na obecnym API i istniejących bibliotekach.

## 3. Dwa moduły wykonawcze

```mermaid
flowchart TD
    DEMO[Projekt dema: sceny, efekty, zasoby] --> ORCH[Orkiestrator scen]
    ORCH --> ENGINE[Silnik Euzebia3D]
    DEMO -->|autorskie efekty i sceny C| ENGINE
    ENGINE --> WIN[Backend Windows]
    ENGINE --> PICO[Backend Pico]
    ENGINE --> OTHER[Pozostałe platformy]
```

### 3.1. Silnik (`engine`)

Moduł wykonujący podstawowe operacje graficzne i sprzętowe. Odpowiada za:

- arytmetykę, transformacje, kamery, oświetlenie, geometrie i materiały,
- rasteryzację 3D, rysowanie 2D i efekty graficzne,
- render targety, formaty kolorów, palety i prezentację obrazu,
- odtwarzanie audio i udostępnianie informacji o jego czasie,
- dostęp do zasobów, obsługę platformy i pomiary wydajności.

Silnik udostępnia funkcje pozwalające aplikacji samodzielnie budować i renderować scenę. Może być używany także poza systemem orkiestracji dem.

### 3.2. Orkiestrator scen (`orchestrator`)

Wspólny moduł wykonawczy oparty na publicznym API silnika. Odpowiada za:

- inicjalizację cyklu dema, wybór i przełączanie scen,
- czas globalny dema i lokalny czas sceny,
- synchronizację z muzyką oraz zdarzenia na osi czasu,
- cykl życia scen i ich stan, ładowanie oraz zwalnianie zasobów,
- przejścia między scenami,
- przygotowanie klatki, wykonanie rysowania wszystkich render targetów i zgłoszenie prezentacji,
- zakończenie dema oraz restart lub zapętlenie, jeśli projekt je definiuje.

Mechanizmy wyjścia obrazu i synchronizacji buforów udostępnia silnik. Orkiestrator zarządza kolejnością operacji wykonywanych przez sceny i korzysta z tych mechanizmów.

### 3.3. Projekt dema (`demo`)

Projekt zawiera treść dema oraz konfigurację sposobu wykorzystania obu modułów:

- implementacje konkretnych scen oraz ich kolejność,
- parametry i własne algorytmy animacji oraz efektów,
- modele, tekstury, grafiki, fonty, muzykę i ich dane konfiguracyjne,
- znaczniki czasu, zdarzenia i przejścia,
- wspólny manifest projektu, profile budowania dla wspieranych platform, wymagane funkcje silnika i wersję jego zależności.

Kod scen powinien mieć dostęp do Engine API również wtedy, gdy jest tworzony w edytorze. Dzięki temu zwykły kod C pozostaje sposobem wyrażania dowolnego efektu lub logiki animacji.

## 4. Kontrakt między sceną a orkiestratorem

Proponowana minimalna scena jest zbiorem funkcji cyklu życia i własnego stanu. Nazwy i dokładne sygnatury pozostają do ustalenia.

```c
typedef struct {
    bool (*init)(e3d_EngineContext *engine, void *state);
    void (*update)(e3d_EngineContext *engine, void *state,
                   const e3d_FrameTime *time);
    void (*draw)(e3d_EngineContext *engine, void *state);
    void (*destroy)(e3d_EngineContext *engine, void *state);
} e3d_DemoScene;
```

`e3d_FrameTime` może zawierać czas dema, czas sceny, numer klatki i przyrost czasu. W przypadku synchronizacji z muzyką warto ustalić wspólne źródło czasu, tak aby zmienna wydajność renderowania nie zmieniała tempa dema.

Przykładowy przebieg klatki:

```mermaid
flowchart TD
    A[Odczyt czasu dema] --> B[Wybór aktywnej sceny]
    B --> C[Aktualizacja stanu sceny]
    C --> D[Przygotowanie klatki w silniku]
    D --> E[Pobranie render targetu]
    E --> F[Rysowanie sceny w regionie]
    F --> G[Przekazanie do prezentacji]
    G --> H{Kolejny region?}
    H -->|Tak| E
    H -->|Nie| I[Zakończenie klatki]
    I --> A
```

`update()` wykonuje się raz na klatkę. `draw()` może być wywoływane wielokrotnie, dla pełnego bufora lub kolejnych pasów obrazu. Stan animacji, kamera i parametry efektów muszą pozostać spójne podczas rysowania wszystkich regionów. Przygotowanie geometrii można przenieść do oddzielnego callbacku, jeżeli będzie potrzebne do współpracy z regionalną rasteryzacją.

Przejście między scenami może chwilowo zwiększać zapotrzebowanie na pamięć. Warto przewidzieć proste przejścia możliwe wewnątrz jednego render targetu oraz przejścia wymagające dodatkowej powierzchni, zależnie od możliwości platformy.

## 5. Konfiguracja platformy i generowanie kodu

### 5.1. Profil platformowy

Profil określa konfigurację konkretnego buildu dema.

Każda wspierana platforma powinna mieć domyślny profil zapewniany przez silnik. Projekt może dostosować jego parametry, zachowując jeden zestaw scen, efektów i zasobów źródłowych. Konwertery zasobów tworzą z nich warianty odpowiednie dla wybranego profilu.

| Ustawienie | Przykładowy wariant Pico | Przykładowy wariant Windows |
| --- | --- | --- |
| Backend wyświetlacza | ST7789 | SDL |
| Render target | 160 × 120 | 640 × 480 |
| Rozdzielczość wyjściowa | 320 × 240 | rozmiar okna |
| Format obliczeniowy | RGB565 | RGB888 |
| Format bufora | Indexed8 | RGB888 |
| Organizacja bufora | dwa poziome pasy | pełna klatka |
| Zasoby | wariant dopasowany do pamięci | wariant pełnej jakości |
| Moduły | według potrzeb dema | według potrzeb dema |

Konfiguracje są ilustracyjne. Konkretne formaty i parametry zostaną ustalone podczas refaktoryzacji i pomiarów.

### 5.2. Co może być generowane

Istnieją trzy poziomy generowania kodu, które można wprowadzać stopniowo.

| Poziom | Generowane elementy |
| --- | --- |
| Konfiguracja | nagłówki konfiguracyjne, definicje CMake, zestaw wymaganych modułów i backendów |
| Aplikacja | funkcja startowa, tablica scen, parametry osi czasu, rejestr zasobów i kod ich inicjalizacji |
| Wariant silnika | zestaw źródeł potrzebnych do buildu, specjalizacje formatów kolorów, konfiguracja cache i buforów |

Propozycją początkową jest generowanie konfiguracji i integracji istniejących modułów. Dalsza specjalizacja algorytmów może wykorzystywać szablony kodu lub warianty kompilowane z odpowiednimi definicjami. Dzięki temu generator pozostaje deterministyczny, a wspólne algorytmy mają jedno źródło implementacji.

Przykład przebiegu budowania:

```mermaid
flowchart LR
    P[Projekt dema] --> B[Narzędzie budowania]
    S[Źródła silnika i orkiestratora] --> B
    T[Profil platformy] --> B
    B --> G[Generowanie konfiguracji i kodu]
    B --> A[Konwersja zasobów]
    G --> C[CMake i toolchain platformy]
    A --> C
    C --> O[Program lub firmware]
```

### 5.3. Przykładowa organizacja repozytoriów

Repozytorium Euzebia3D może początkowo zawierać wspólne moduły, wszystkie utrzymywane backendy i przykładowy projekt:

```text
Euzebia3D/
  engine/
  orchestrator/
  platforms/
    windows/
    pico/
  tools/
  examples/
    demo/
```

Osobny projekt dema mógłby mieć następującą strukturę:

```text
MyDemo/
  demo.json
  scenes/
  effects/
  assets/
  profiles/
    pico.json
    windows.json
  CMakeLists.txt
```

W tym wariancie repozytorium projektu dema przechowuje jeden zestaw kodu i danych oraz opcjonalne modyfikacje domyślnych profili platformowych. Podczas konfiguracji buildu pobierane lub dostarczane w paczce są wspólne źródła i backend aktualnie wybranej platformy. Wynik generatora może znajdować się w osobnym katalogu buildu dla każdej platformy. Z tego samego repozytorium można utworzyć program Windows, firmware Pico i kolejne warianty platformowe.

Jeśli celem jest również możliwość pobrania tylko kodu jednej platformy silnika, można rozważyć podział na wspólne repozytorium `engine` oraz osobne repozytoria lub paczki backendów platformowych. Decyzja zależy od tego, jak często poszczególne platformy będą rozwijane niezależnie i czy można utrzymywać stabilne kontrakty pomiędzy paczkami. Wybór paczki dotyczy konkretnego buildu, a projekt dema zachowuje możliwość budowania dla wszystkich platform.

## 6. Dystrybucja silnika

| Model | Zalety | Koszty |
| --- | --- | --- |
| Wspólna kopia źródeł przez `add_subdirectory()` | Najprostszy rozwój i debugowanie, pełny dostęp do kodu | Projekt musi wskazywać lokalną kopię zależności |
| Wersjonowana paczka źródłowa | Kompilacja dokładnie pod profil dema, łatwa specjalizacja | Czas budowania i potrzeba zarządzania zależnościami |
| Gotowe biblioteki statyczne | Szybsze kolejne buildy w ustalonej konfiguracji | Osobne binaria dla platform, kompilatorów, ABI i opcji kompilacji |
| Generator pakietu platformowego | Możliwość otrzymania kompletnego drzewa źródeł dla jednej platformy | Utrzymanie procesu generowania i pakowania |

Ze względu na konfigurowalny `e3d_Color`, rozmiary buforów, wybór cache i różnice pomiędzy Windows oraz Pico, proponowanym pierwszym formatem dystrybucji jest wersjonowana paczka źródłowa. Biblioteki statyczne nadal mogą być wynikiem jej kompilacji i mogą być współdzielone pomiędzy zgodnymi konfiguracjami.

Projekt powinien wskazywać konkretną wersję silnika i orkiestratora. Narzędzie budowania może pobrać zależności podczas pierwszej konfiguracji i przechowywać je lokalnie, aby kolejne buildy były możliwe również bez połączenia sieciowego. Warto przewidzieć lokalną ścieżkę nadpisującą paczkę na potrzeby równoczesnej pracy nad silnikiem i demem.

Konfiguracja projektu powinna obejmować wszystkie parametry wpływające na ABI bibliotek oraz na generowane zasoby. Pozwoli to uniknąć łączenia modułów skompilowanych z różnymi definicjami typów i rozmiarów.

## 7. Edytor dem jako docelowy produkt

Edytor może stanowić osobne narzędzie desktopowe korzystające z tych samych bibliotek i formatu projektu, których używa kompilacja z wiersza poleceń.

```mermaid
flowchart TD
    U[Edytor Euzebia3D] --> P[Format projektu]
    CLI[Narzędzie CLI i CMake] --> P
    P --> GEN[Generator i konwertery zasobów]
    P --> PREVIEW[Podgląd Windows]
    GEN --> COMPILE[Kompilacja wybranego profilu]
    COMPILE --> EXE[Program Windows]
    COMPILE --> FW[Firmware Pico]
```

### Pierwsza wersja edytora

- Tworzenie i otwieranie projektów dem.
- Lista scen, kolejność i czas ich trwania.
- Oś czasu zsynchronizowana z muzyką oraz znaczniki zdarzeń.
- Import modeli, tekstur, sprite'ów i audio przy użyciu istniejących konwerterów.
- Edycja parametrów scen i wybór profilu platformowego.
- Podgląd dema z wykorzystaniem silnika Windows.
- Budowanie programu lub firmware dla dowolnej wspieranej platformy z otwartego projektu, z możliwością sprawdzenia wszystkich profili.

### Dalsze rozszerzenia

- Podgląd ograniczeń platformy docelowej, w tym rozdzielczości, kwantyzacji kolorów i palety.
- Edycja klatek kluczowych transformacji i parametrów efektów.
- Biblioteka wielokrotnie wykorzystywanych scen i efektów.
- Integracja własnych modułów napisanych w C.
- Raport pamięci, czasu renderowania i rozmiaru zasobów dla wybranego profilu.

Podgląd na Windows powinien korzystać z tych samych danych projektu i kodu scen, które trafiają do firmware. Może symulować docelowy format i wymiary bufora. Rzeczywista wydajność Pico pozostaje przedmiotem pomiarów na sprzęcie.

Projekt musi zachować możliwość ręcznej edycji kodu. Generator zapisuje własne pliki w przewidywalnym miejscu, a edytor zachowuje kod autorskich scen. Format projektu powinien być tekstowy i wersjonowany, aby można było śledzić zmiany w Git również podczas pracy bez edytora.

## 8. Plan rozwoju

| Etap | Prace | Kryterium ukończenia |
| --- | --- | --- |
| A | Uporządkowanie Engine API, render targetów i profili platformowych | Istniejące demo działa na nowych abstrakcjach |
| B | Wydzielenie orkiestratora i kontraktu cyklu życia sceny | Przykładowe demo składa się z co najmniej dwóch scen, korzystających ze wspólnej pętli i zegara |
| C | Przeniesienie kodu i zasobów dema do osobnego projektu | Ten sam niezależny projekt buduje się i uruchamia na Windows oraz Pico z bibliotekami silnika i orkiestratora |
| D | Manifest projektu i narzędzia generowania konfiguracji | Jeden manifest wystarcza do wygenerowania listy scen, konfiguracji i rejestru zasobów |
| E | Wersjonowanie i dystrybucja paczek | Projekt dema może zbudować się z przypiętą wersją silnika i wybranym backendem |
| F | Profile platformowe i warianty pakowania | Każdy build kompiluje wyłącznie potrzebne backendy i moduły, a opcjonalnie pobiera tylko ich źródła. Jeden projekt buduje się i uruchamia na wszystkich wspieranych platformach |
| G | Podgląd i narzędzie CLI | Można utworzyć, zweryfikować, podejrzeć i zbudować projekt bez edytora |
| H | Graficzny edytor dem | Edytor otwiera ten sam projekt, zarządza scenami i osią czasu oraz buduje go przy użyciu istniejącego procesu |

Etapy A–C tworzą podstawę architektoniczną. Edytor może powstawać po ustabilizowaniu formatu projektu i procesu budowania. Poszczególne funkcje edytora można dodawać niezależnie, a projekty tworzone ręcznie pozostają poprawnymi projektami Euzebia3D.

## 9. Decyzje do przedyskutowania

| ID | Zagadnienie | Propozycja robocza |
| --- | --- | --- |
| A1 | Granica silnik–orkiestrator | Silnik udostępnia mechanizmy, orkiestrator prowadzi sceny i klatki |
| A2 | Organizacja kodu dema | Własny projekt z kodem C scen, zasobami i manifestem |
| A3 | Źródło czasu | Zegar dema powiązany z pozycją odtwarzanej muzyki, gdy projekt korzysta z synchronizacji audio |
| A4 | Kontrakt scen | `init`, `update`, `draw`, `destroy`; możliwość dodatkowego etapu przygotowania geometrii |
| A5 | Format projektu | Wersjonowany format tekstowy, np. JSON lub TOML |
| A6 | Generowanie | Najpierw konfiguracja, kod integracyjny i zasoby; później specjalizowane warianty silnika |
| A7 | Dystrybucja | Paczka źródłowa z przypiętą wersją i opcją lokalnej kopii deweloperskiej |
| A8 | Organizacja repozytoriów | Osobne repozytoria dem; wspólny silnik z backendami początkowo w jednym repozytorium, opcjonalny podział backendów później |
| A9 | Moduły opcjonalne | Jawny wybór funkcji i zależności na podstawie profilu projektu |
| A10 | Podgląd w edytorze | Wykorzystanie silnika Windows z parametrami platformy docelowej |
| A11 | Edytor | Osobna aplikacja korzystająca z formatu projektu i wspólnego procesu budowania |
| A12 | Własny kod scen i efektów | Pliki źródłowe zarządzane przez autora, generowane pliki poza nimi |
| A13 | Przenośność dem | Ustalono: jedno demo – wiele platform. Wspólny kod i zasoby źródłowe, adaptacja przez silnik i profile platformowe |

### Weryfikacja przenośności

- [ ] Utrzymywać jedno referencyjne demo wykorzystujące sceny 2D i 3D, audio, przejścia i wspólne zasoby.
- [ ] Budować je dla wszystkich wspieranych platform z wykorzystaniem wspólnych źródeł projektu.
- [ ] Uruchamiać wynikowe programy na właściwych platformach i sprawdzać kolejność scen, synchronizację, zawartość oraz działanie efektów.
- [ ] Weryfikować nowy backend na istniejących demach. Sprawdzać zgodność publicznego API i implementacji zastępczych oraz budżet pamięci.

## 10. Powiązanie z refaktoryzacją framebuffera

Plan [FRAMEBUFFER_REFACTOR_PLAN.md](FRAMEBUFFER_REFACTOR_PLAN.md) przygotowuje podwaliny dla profili platformowych. Konfiguracja render targetu, formatu koloru, pamięci i wyświetlacza będzie mogła pochodzić z manifestu projektu.

Najistotniejszym punktem wspólnym jest cykl renderowania klatki i regionów. Już podczas projektowania API regionalnego warto uwzględnić rozdzielenie aktualizacji sceny od jej rysowania. Ułatwi to późniejsze wydzielenie orkiestratora i wykorzystanie ping-pong przez wiele różnych dem.

Pierwszy niezależny projekt dema będzie dobrym sprawdzianem granic architektury. Warto osiągnąć ten stan przed rozpoczęciem właściwego edytora, ponieważ pozwoli sprawdzić, które elementy projektu można już wyrazić deklaratywnie, a które potrzebują własnego kodu.
