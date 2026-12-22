# Plan refaktoryzacji framebuffera i kolorów

## Cel

Euzebia3D powinien umożliwiać niezależny wybór rozdzielczości, reprezentacji koloru, formatu pikseli w pamięci, wielkości fizycznego bufora oraz sposobu prezentacji obrazu.

Docelowe przypadki użycia obejmują Windows (SDL), Pico (LCD i DVI), framebuffer indeksowany paletą oraz renderowanie fragmentów klatki z równoległą transmisją na Pico.

Plan zakłada stopniową refaktoryzację. Każdy etap powinien pozostawiać działający silnik i nadawać się do osobnego commita. Proponowane nazwy modułów, typów i funkcji są robocze i mogą się zmienić podczas dyskusji.

## 1. Założenia architektoniczne

### 1.1. Niezależne parametry

| Parametr | Przykład |
| --- | --- |
| Rozdzielczość wyjściowa | 640 × 480 |
| Rozdzielczość powierzchni renderowania | 320 × 240 |
| Format obliczeniowy koloru | RGB565 lub RGB888 |
| Format zasobów graficznych | RGB565, RGB888, Indexed8 |
| Format framebuffera | RGB565, RGB332, RGB555, RGB888, Indexed8 |
| Wielkość fizycznego bufora | cała klatka, połowa, pas linii |
| Format prezentacji | zależny od urządzenia |

Przykładowo tekstura RGB565 może być oświetlana w RGB888, rasteryzowana do Indexed8 i ostatecznie prezentowana w RGB565. Format tekstury, kolor obliczeniowy i piksel framebuffera mają odrębne znaczenie.

Renderer 3D i Painter 2D używają tej samej rozdzielczości render targetu. Skalowanie całej kompozycji do natywnej rozdzielczości ekranu odbywa się podczas prezentacji. Przykładowo scena 3D oraz HUD powstają w 320 × 240, a Display prezentuje je w 640 × 480. Koszt rasteryzacji i rozmiar framebuffera zależą od rozdzielczości render targetu.

### 1.2. Podział odpowiedzialności

```mermaid
flowchart TD
    S[Storage i materiały] --> R[Renderer 3D]
    API[Engine API] --> R
    API --> P[Painter 2D]
    R -->|spany kolorów| P
    C[Operacje na kolorach] --> R
    C --> P
    P --> T[Render target]
    T -->|skalowanie i konwersja wyjściowa| D[Display]
    D --> LCD[ST7789]
    D --> SDL[Windows SDL]
    D --> DVI[DVI]
```

- `Renderer` przygotowuje prymitywy i generuje spany w formacie obliczeniowym.
- `Painter` realizuje operacje 2D oraz zapis spanów do aktywnego render targetu.
- Moduł `color` definiuje reprezentację koloru i operacje na kanałach.
- Render target opisuje pamięć dostępną do rysowania, położenie regionu, format i paletę.
- `Display` odpowiada za prezentację, skalowanie do natywnej rozdzielczości ekranu, konwersję do formatu urządzenia i synchronizację transmisji.

Warto zachować istniejące `draw_span()`, sortowanie prymitywów, cache tekstur i interpolację stałoprzecinkową. Granica pomiędzy rasteryzacją i zapisem spanu jest naturalnym miejscem konwersji koloru.

## 2. Etapy implementacji

### Etap 1 — wspólna konfiguracja rozdzielczości

**Cel:** wszystkie moduły korzystają z tych samych wymiarów powierzchni renderowania.

Główne miejsca zmian: `libs/painter/painter.h`, `libs/painter/painter.c`, `libs/renderer/renderer.h`, `libs/renderer/renderer.c`, `libs/display/st7789/st7789.c`, `libs/painter/windows/painter_platform_win.c`, `libs/CMakeLists.txt`.

- [ ] Ustalić wspólne źródło konfiguracji szerokości i wysokości, początkowo z wartościami 320 × 240.
- [ ] Rozdzielić rozdzielczość render targetu i natywną rozdzielczość ekranu. Renderer 3D oraz Painter 2D pracują w wymiarach render targetu.
- [ ] Usunąć `render_scale`, `renderer_set_scale()`, `IRenderer.set_scale` i odpowiadającą im funkcję Engine API. Uprościć `configure_render_dimensions()` i usunąć powielanie pikseli oraz spanów w rendererze, w tym `span_scaled_buffer`.
- [ ] Wyliczać liczbę pikseli i bajtów. Usunąć niejednoznaczność `BUFFER_SIZE_HALF`, które obecnie oznacza liczbę pikseli pełnej klatki RGB565.
- [ ] Dostosować `SPAN_BUFFER_MAX` i `MAX_SHADING_SPAN_LEN`. Długie spany muszą być przetwarzane w całości lub dzielone na fragmenty z zachowaniem interpolacji.
- [ ] Przejrzeć clipping, obliczanie środka render targetu i projekcję kamery. Aktualna projekcja korzysta z przesunięć pikselowych i wymaga sprawdzenia dla różnych rozdzielczości i proporcji ekranu.
- [ ] Sprawdzić pozycje HUD, sprite'ów, animacji i zasoby pełnoekranowe zależne od konkretnej rozdzielczości.

**Warunek zakończenia:** renderer przy dawnej skali 1 i rozdzielczości 320 × 240 daje zgodny obraz, a Windows może renderować w drugiej rozdzielczości, np. 480 × 270. Sprawdzić geometrię, granice ekranu i cieniowanie spanów dłuższych niż 320 pikseli. Aplikacje korzystające z dawnej skali 2 przechodzą na mniejszy render target i skalowanie wyjściowe, co obejmuje również elementy 2D.

### Etap 2 — abstrakcja koloru z implementacją RGB565

**Cel:** reprezentacja koloru jest zdefiniowana w jednym module, a istniejący renderer nadal oblicza kolory w RGB565.

Główne miejsca zmian: `renderer_span.h`, `renderer_platform.h`, implementacje `renderer_platform_*`, `renderer.c`, `primitives.h`, `material.h`, `light.h`, fabryki materiałów i świateł, `IPainter.h`, `painter.c`, `engineApi.h` i `engineApi.c`.

- [ ] Wprowadzić `e3d_Color` oraz funkcje tworzenia, rozkładania, mieszania i cieniowania kolorów.
- [ ] Ustalić kontrakt kanałów, np. wartości 0–255 na granicy API. Implementacja RGB565 może korzystać wewnętrznie z natywnych zakresów 5/6/5 bitów.
- [ ] Przenieść operacje maskowania, przesunięć i ograniczania kanałów do modułu `color`. Zachować szybkie funkcje `static inline`.
- [ ] Zastąpić `uint16_t` używany jako kolor obliczeniowy przez `e3d_Color` w API, materiałach, światłach i spanach. Pozostawić typy rozmiarów, indeksów i danych tekstur zgodne z ich znaczeniem.
- [ ] Zachować istniejące zachowanie cieniowania, filtra tekstur 2 × 2, gradientów i efektów w RGB565, w tym dotychczasowe zaokrąglenia.
- [ ] Rozdzielić przezroczystość od reprezentacji koloru. Obecny klucz `0xf81f` powinien być interpretowany jako właściwość zasobu przy jego odczycie. Ustalić sposób przekazania maski pokrycia spanu, aby wynik cieniowania o wartości magenta mógł pozostać widoczny.
- [ ] Rozstrzygnąć migrację stałych takich jak `0xffff` w `Euzebia3D.c`, efektach i publicznym API. Kolor źródłowy RGB565 powinien mieć jawną ścieżkę konwersji.

Przykładowy kształt API:

```c
typedef uint16_t e3d_Color; /* Pierwsza implementacja. */

e3d_Color color_rgb(uint8_t r, uint8_t g, uint8_t b);
e3d_Color color_from_rgb565(uint16_t pixel);
uint16_t color_to_rgb565(e3d_Color color);
uint8_t color_get_r(e3d_Color color);
uint8_t color_get_g(e3d_Color color);
uint8_t color_get_b(e3d_Color color);
```

**Warunek zakończenia:** istniejąca scena, sprite'y, gradienty, efekty i oświetlenie działają z dotychczasowym formatem. Operacje zależne od układu bitów koloru są zlokalizowane w module `color` lub w jawnych dekoderach i enkoderach pikseli.

### Etap 3 — wydzielenie render targetu

**Cel:** Painter zapisuje do opisanej powierzchni zamiast do własnej statycznej tablicy `uint16_t buffer[]`.

Główne miejsca zmian: `painter.c`, `IPainter.h`, `painter_platform.h`, `IDisplay.h`, implementacje Windows i Pico.

Proponowana minimalna struktura:

```c
typedef struct {
    void *pixels;
    uint32_t stride_bytes;
    uint16_t width;
    uint16_t height;
    uint16_t origin_y;
    uint16_t region_height;
    e3d_PixelFormat format;
    const e3d_Palette *palette;
} e3d_RenderTarget;
```

`width` i `height` opisują całą powierzchnię renderowania, `origin_y` i `region_height` opisują aktualnie dostępny poziomy pas. `stride_bytes` określa odległość pomiędzy początkami wierszy w pamięci. Adresowanie lokalne korzysta z `y - origin_y`.

- [ ] Wybrać właściciela fizycznej pamięci i zdefiniować czas życia render targetu. Painter otrzymuje aktualnie dostępny obszar do zapisu.
- [ ] Wprowadzić `set_render_target()` lub równoważny mechanizm.
- [ ] Przenieść adresowanie pikseli oraz clipping regionu do warstwy render targetu.
- [ ] Wydzielić szybkie operacje `clear`, `write_pixel`, `write_span` i odczyt koloru na potrzeby efektów. Zachować `memcpy()` dla zgodnych spanów RGB565.
- [ ] Przejrzeć wszystkie bezpośrednie dostępy do `buffer[]` w `painter.c`, szczególnie CRT, outline, fade, scroller, gradient i `draw_image()`.
- [ ] Przekazywać do prezentacji widok powierzchni wraz z wymiarami, formatem i stride. Początkowo prezentacja pozostaje synchroniczna.
- [ ] Wprowadzić wspólny kontrakt skalowania wyjściowego określający wymiary źródła, wymiary ekranu i obszar docelowy. Początkowo obsłużyć skalowanie 1:1 oraz całkowitoliczbowe nearest-neighbor (np. 2×); decyzję dotyczącą skalowania ułamkowego i zachowania proporcji zapisać osobno.
- [ ] Wykorzystać skalowanie sprzętowe lub backendu, jeśli jest dostępne. W pozostałych przypadkach powielać piksele i wiersze podczas prezentacji, korzystając z niewielkiego bufora pomocniczego. Uwzględnić globalne położenie pasa, aby granice regionów nie wprowadzały różnic w skalowaniu.
- [ ] Ustalić spójny kierunek osi Y. Obecnie część operacji 2D odwraca współrzędne, a backend Windows odwraca wiersze podczas prezentacji.

**Warunek zakończenia:** pełny framebuffer RGB565 działa na dotychczasowych platformach, również ze stride większym niż liczba bajtów w wierszu. Zapisy poza aktywnym regionem są odrzucane. Na Windows można prezentować render target 160 × 120 jako obraz 320 × 240, skalując całą kompozycję 3D i 2D.

### Etap 4 — alternatywny format koloru i pikseli

**Cel:** zmiana formatu obliczeniowego i formatu framebuffera jest możliwa niezależnie.

- [ ] Dodać RGB888 jako drugi wariant `e3d_Color`, wybierany podczas kompilacji, np. przez CMake i `E3D_COLOR_FORMAT`.
- [ ] Ustalić reprezentację RGB888 w obliczeniach. `uint32_t` z układem `0x00RRGGBB` jest wygodny do obliczeń, a fizyczny RGB888 może mieć trzy bajty na piksel.
- [ ] Zdefiniować `e3d_PixelFormat`, początkowo RGB565 i RGB888, następnie RGB332 i RGB555 według potrzeb platform.
- [ ] Zaimplementować wyspecjalizowane operacje zapisu spanów dla par kolor obliczeniowy → format docelowy. Wybierać implementację podczas konfiguracji targetu lub kompilacji.
- [ ] Zweryfikować odczyt i konwersję zasobów RGB565 przy obliczeniach RGB888. Zachować możliwość używania dotychczasowych danych i cache tekstur.
- [ ] Dostosować SDL do prezentacji kilku formatów. Na ST7789 zapewnić konwersję do wymaganego przez backend RGB565, jeśli render target korzysta z innego formatu.
- [ ] Porównać jakość cieniowania, rozmiar spanów, czas rasteryzacji i konwersji.

**Warunek zakończenia:** działają co najmniej trzy kombinacje: obliczenia RGB565 i bufor RGB565, obliczenia RGB888 i bufor RGB565 oraz obliczenia RGB888 i bufor RGB888. Można je porównać na Windows.

### Etap 5 — framebuffer Indexed8

**Cel:** piksel w pamięci reprezentuje indeks jednego z 256 kolorów palety.

- [ ] Zdefiniować `e3d_Palette` wraz z liczbą kolorów, sposobem udostępniania i aktualizacji. Paleta powinna mieć własną reprezentację RGB o pełnej precyzji niezależną od wybranego `e3d_Color`.
- [ ] Dodać operacje zapisu, czyszczenia i odczytu Indexed8.
- [ ] Zaimplementować kwantyzację RGB → indeks z określoną metryką odległości kolorów. Na Windows można zacząć od prostego wyszukiwania najbliższego koloru jako implementacji referencyjnej.
- [ ] Dodać szybki wariant LUT. Pełne mapowanie RGB565 → Indexed8 zajmuje 64 KiB, więc na Pico należy rozważyć mniejszą tablicę z kwantyzowanym wejściem, np. RGB444 → Indexed8 (4 KiB).
- [ ] Zdefiniować moment przebudowy LUT po zmianie palety oraz stabilność palety podczas renderowania i transmisji klatki.
- [ ] Rozwijać indeksy do koloru wyjściowego w `Display`, najlepiej fragmentami lub liniami.
- [ ] Rozważyć jawne API zapisu indeksów dla efektów paletowych. W dalszej kolejności można dodać tablice cieniowania indeks × poziom światła oraz indeksowane tekstury.

**Warunek zakończenia:** pełna scena 3D i elementy 2D są widoczne w Indexed8. Zmiana palety umożliwia zmianę prezentowanych kolorów bez przepisywania zawartości indeksowanego bufora. Indeks 0 jest zwykłym kolorem, chyba że określony zasób jawnie nadaje mu znaczenie przezroczystości.

### Etap 6 — rasteryzacja regionów

**Cel:** identyczną przygotowaną scenę można rasteryzować do kolejnych pasów bez ponownego przeliczania geometrii.

- [ ] Rozdzielić przygotowanie listy prymitywów i sortowanie od rasteryzacji (obecnie `render_scene()` wykonuje sortowanie i rysowanie).
- [ ] Wprowadzić operacje odpowiadające `prepare_scene()` i `render_scene_region(y_start, y_end)` z półotwartym zakresem `[y_start, y_end)`.
- [ ] Zachować globalne współrzędne i pełne wymiary projekcji. Ograniczyć zakres scanline'ów przed teksturowaniem i cieniowaniem.
- [ ] Odrzucać prymitywy poza regionem. Dla trójkąta przecinającego jego granicę wyliczyć początkowy stan interpolacji z poprawnym przesunięciem Y.
- [ ] Dostosować punkty i linie, zachowując pokrycie pikseli na granicy pasów.
- [ ] Przejrzeć współdzielone statyczne bufory i cache. Początkowy wariant zakłada rasteryzację przez jeden wykonawczy wątek lub rdzeń.

**Warunek zakończenia:** dwa regiony złożone na Windows w pełny obraz dają wynik zgodny z pełną rasteryzacją, także dla trójkątów, linii i tekstur przecinających granicę połówek. Sprawdzić również nieparzystą wysokość obrazu oraz zgodność prezentacji skalowanej 2× dla pasów i pełnej klatki.

### Etap 7 — cykl klatki i Painter 2D w regionach

**Cel:** cała kompozycja klatki (łącznie z 2D) może zostać odtworzona w każdym regionie.

Obecna aplikacja przygotowuje scenę, renderuje ją, rysuje napisy, prezentuje bufor i czyści go. Przy mniejszym buforze kolejność tych operacji musi być powtórzona dla każdego regionu z tym samym stanem klatki.

- [ ] Rozdzielić aktualizację stanu aplikacji, przygotowanie sceny oraz rysowanie regionu. Ustalić sposób integracji z publicznym Engine API.
- [ ] Zastosować callback aplikacji rysujący bieżący region lub inną formę ponownego wykonania uporządkowanych operacji 2D i 3D. Zachować kompozycję tła, geometrii i HUD.
- [ ] Wykonać aktualizację czasu, animacji, kamery, materiałów i palety raz na klatkę. Wszystkie regiony korzystają z tego samego stanu.
- [ ] Dostosować obrazki, sprite'y, tekst, scroller, plazmę, gradienty i fade do aktywnego regionu.
- [ ] Ustalić obsługę efektów odczytujących piksele poza regionem. Efekty w obrębie jednego wiersza mogą działać w pasach, a efekty wymagające sąsiednich wierszy mogą potrzebować marginesu i dodatkowej pamięci. Efekty zależne od całej klatki wymagają pełnego bufora albo specjalnego algorytmu.
- [ ] Określić sposób obsługi efektów zależnych od zawartości poprzedniej klatki.

Przykładowy przebieg (pseudokod):

```text
update_frame_state()
prepare_scene()
for each region:
    acquire_render_target(region)
    clear_region()
    draw_background()
    render_scene_region(region)
    draw_foreground_and_hud()
    apply_supported_effects()
    present_region()
end_frame()
```

**Warunek zakończenia:** pełna scena demonstracyjna na Windows wygląda tak samo przy renderowaniu całej klatki oraz dwóch regionów, z uwzględnieniem elementów 2D. Zachowanie efektów z dostępem do całej klatki jest określone.

### Etap 8 — ping-pong na Pico

**Cel:** renderowanie jednego pasa jest wykonywane podczas transmisji drugiego.

Główne miejsca zmian: `IDisplay.h`, `st7789.c`, `painter_platform_pico2.c` oraz kod organizujący cykl klatki.

- [ ] Wprowadzić dwa bufory o konfigurowalnej wysokości pasa. Dla 320 × 240 wariant połówkowy ma po 120 wierszy.
- [ ] Przypisać buforom stany dostępny, renderowany i przekazany do transmisji. Zapewnić możliwość oczekiwania na dostępny bufor.
- [ ] Rozdzielić rozpoczęcie transmisji DMA, sprawdzenie ukończenia i zwolnienie bufora. Uwzględnić również zakończenie pracy SPI.
- [ ] W ST7789 dostosować okno zapisu lub kolejność ciągłej transmisji do pozycji aktualnego regionu.
- [ ] Uwzględnić mapowanie wierszy render targetu na wiersze ekranu podczas skalowania, czas życia buforów linii wyjściowych i koszt przesyłania natywnej rozdzielczości.
- [ ] Zapewnić stabilność pamięci i palety aż do zakończenia wszystkich odczytów backendu z przekazanego bufora.
- [ ] Pamiętać o ogrodzeniu czasu życia sceny i zasobów podczas przygotowywania kolejnej klatki. Obsłużyć przypadek, w którym CPU jest szybszy od transmisji lub odwrotnie.
- [ ] Zmierzyć rzeczywistą oszczędność czasu na Pico. Osobno mierzyć przygotowanie sceny, rasteryzację pasa, konwersję, transmisję i oczekiwanie.

| Czas | Bufor A | Bufor B |
| --- | --- | --- |
| 1 | Render górnej połowy | Dostępny |
| 2 | DMA górnej połowy | Render dolnej połowy |
| 3 | Dostępny po zakończeniu odczytu | DMA dolnej połowy |
| 4 | Render górnej połowy kolejnej klatki | DMA lub dostępny |

**Warunek zakończenia:** Pico poprawnie prezentuje kolejne klatki bez nadpisywania danych używanych przez DMA. Pomiary pokazują rzeczywisty stopień nakładania się rasteryzacji i transmisji.

### Etap 9 — powrót do DVI

**Cel:** DVI wykorzystuje nowy interfejs render targetu i prezentacji.

- [ ] Przejrzeć osobny branch DVI i przenieść potrzebne elementy backendu na aktualną architekturę.
- [ ] Ustalić rozdzielczość sygnału i render targetu. Wykorzystać wspólny kontrakt skalowania wyjściowego.
- [ ] Określić format danych wymagany przez generator sygnału i sposób konwersji RGB lub palety do tego formatu.
- [ ] Dostosować synchronizację do ciągłego odczytu DVI. Sprawdzić, czy renderowanie połówek nadąża za terminami odczytu, oraz ustalić zachowanie przy braku gotowego pasa.
- [ ] Zmierzyć zużycie pamięci i czas renderowania uwzględniające dodatkowe bufory backendu DVI.

**Warunek zakończenia:** stabilny obraz na wyjściu DVI i możliwość używania tego samego kodu renderera oraz paintera na Windows, LCD i DVI.

## 3. Pamięć i wydajność

Przykładowe rozmiary samej pamięci pikseli (bez paddingu, palet, cache i buforów transmisji):

| Rozdzielczość i format | Pełna klatka | Jeden pas o połowie wysokości | Dwa pasy |
| --- | ---: | ---: | ---: |
| 320 × 240 Indexed8 | 75 KiB | 37,5 KiB | 75 KiB |
| 320 × 240 RGB565 | 150 KiB | 75 KiB | 150 KiB |
| 320 × 240 RGB888 (3 B) | 225 KiB | 112,5 KiB | 225 KiB |
| 320 × 240 RGB888 (4 B) | 300 KiB | 150 KiB | 300 KiB |
| 640 × 480 Indexed8 | 300 KiB | 150 KiB | 300 KiB |
| 640 × 480 RGB565 | 600 KiB | 300 KiB | 600 KiB |

Dwa bufory połówkowe zajmują łącznie tyle pamięci co jedna pełna klatka. Zysk pochodzi z nakładania się rasteryzacji i transmisji. Mniejsze pasy lub niższa liczba bajtów na piksel pozwalają dodatkowo ograniczyć pamięć.

Na Pico istotny jest koszt operacji wykonywanych dla każdego piksela. Specjalizowane pętle zapisu spanów, funkcje `static inline` i LUT mogą ograniczyć narzut konwersji. Przed zmianami należy zanotować czas renderowania dotychczasowej sceny oraz rozmiar pamięci statycznej z raportu kompilacji, a następnie porównywać je po każdym etapie.

## 4. Decyzje do przedyskutowania

| ID | Decyzja | Propozycja robocza |
| --- | --- | --- |
| D1 | Wybór rozdzielczości | Początkowo konfiguracja w CMake, wymiary przekazywane w deskryptorze |
| D2 | Format obliczeniowy | Konfigurowalny w czasie kompilacji; RGB565 jako punkt wyjścia, RGB888 jako kolejny wariant |
| D3 | Format publicznego API | `e3d_Color` oraz jawne konstruktory i konwersje |
| D4 | Formaty zasobów | Początkowo zachować RGB565; później dodać deskryptor formatu tekstur i sprite'ów |
| D5 | Właściciel pamięci | Warstwa zarządzająca render targetami w porozumieniu z backendem prezentacji |
| D6 | Format fizycznego bufora | Wybór przy konfiguracji targetu; specjalizacja gorących pętli |
| D7 | Przezroczystość | Klucz w danych źródłowych oraz jawna informacja o pokryciu w trakcie rasteryzacji |
| D8 | Indexed8 | Kwantyzacja gotowych kolorów oraz opcjonalna ścieżka bezpośredniego zapisu indeksów |
| D9 | Organizacja klatki | Przygotowanie sceny raz i callback rysowania dla kolejnych regionów |
| D10 | Obsługa efektów regionalnych | Kontrakt zależny od potrzeb efektu, pełny bufor lub dodatkowy margines, gdy konieczne |
| D11 | Wielkość pasa | Początkowo połowa wysokości, później możliwość konfiguracji |
| D12 | Skala rasteryzacji 3D | Ustalono: usunięcie oddzielnej skali rasteryzatora, wspólne wymiary render targetu dla 2D i 3D |
| D13 | Skalowanie prezentacji | Wspólny kontrakt w Display; początkowo nearest-neighbor, do ustalenia skalowanie ułamkowe i sposób zachowania proporcji ekranu |

## 5. Weryfikacja zmian

- [ ] Zbudować Windows i Pico po każdym etapie wpływającym na wspólny kod.
- [ ] Zachować referencyjny obraz dla dotychczasowego RGB565 i porównywać go po zmianach zachowujących tę reprezentację. Zamrozić stan animacji i kamery.
- [ ] Sprawdzać kolory podstawowe, cieniowanie, gradient, tekstury z przezroczystymi obszarami, poprawność maskowania i clipping na krawędziach.
- [ ] Sprawdzać transformacje obrazu przy różnych rozdzielczościach i proporcjach render targetu oraz skalowanie całej klatki podczas prezentacji.
- [ ] Porównywać pełną i regionalną rasteryzację, w tym elementy 2D przecinające granicę pasa.
- [ ] Sprawdzać zmianę palety, konwersję formatu i zgodność indeksów z prezentowanymi kolorami.
- [ ] Porównywać czas rasteryzacji, czas prezentacji, pamięć statyczną i wymaganą pamięć tymczasową.
- [ ] Testować ping-pong na rzeczywistym Pico, uwzględniając chwilowe oczekiwanie na DMA i różne czasy renderowania regionów.

## 6. Punkt startowy

Pierwsze dwa etapy można wykonywać oddzielnie. Etap 1 porządkuje rozdzielczość, a etap 2 porządkuje reprezentację koloru jeszcze w istniejącym RGB565. Po ich zakończeniu warto omówić kontrakt `e3d_RenderTarget` przed rozpoczęciem szerszych zmian w Painterze i Display.

Status planu: propozycja do dyskusji. Żaden etap nie jest jeszcze oznaczony jako wykonany.
