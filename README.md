# Konsola sterowana gestami

Gra Snake na STM32 NUCLEO-N657X0-Q z wyświetlaczem ILI9341. Wężem steruje się dłonią widzianą przez ESP32-CAM, a cała sieć neuronowa liczy się na STM32N6.

```text
ESP32-CAM ──UART 2 Mbaud (IO14 → D0)──> STM32N6: detektor dłoni (siatka 12×12) -> strefa kadru -> gry ──SPI──> ILI9341
 96×96, skala szarości
```

## Jak się gra

Po włączeniu jest menu **GAMEBOY**: Snake, Dino, wyniki sesji i ustawienia. Wyniki pokazują 5 najlepszych rezultatów każdej gry od włączenia konsoli (po odłączeniu zasilania znikają). Menu obsługują tylko przyciski. W grach przyciski działają zawsze, a dłoń dodatkowo, gdy w ustawieniach gesty są na `TAK`. Kamera i sieć pracują tylko w trakcie gry.

| | Przyciski | Dłoń przed kamerą |
|---|---|---|
| Menu | GORA/DOL wybór, A lub START zatwierdza, B wraca | nie działa |
| Snake | strzałki skręcają, A/START start i pauza, B menu | strefa kadru skręca, pięść start i pauza |
| Dino | A lub GORA skok, DOL schylenie, START pauza, B menu | dłoń u góry lub pięść skok, dłoń na dole schylenie |

Ustawienia: gesty w grach, głośność 0-5, lustro i obrót obrazu kamery.

Zanim przyciski trafią na płytkę, zastępuje je klawiatura Maca w `tools/keys.py`: `W A S D` to strzałki, spacja lub `J` to A, `K` to B, Enter to START. `M` i `R` przełączają lustro i obrót kamery.

### Przyciski i buzzer

Wszystko wpina się w żeńskie gniazda Arduino przewodami żeńsko-żeńskimi, bez lutowania. Piny według tabeli 12 w UM3417.

| Element | Pin na płytce | Pin STM32 |
|---|---|---|
| GORA | D2 | PD0 |
| DOL | D4 | PE0 |
| LEWO | D5 | PE10 |
| PRAWO | D6 | PD5 |
| A | D7 | PE11 |
| B | D14 | PC1 |
| START | D1 | PD8 |
| Buzzer KPT1410 (pasywny) | D3 (PWM TIM1_CH1) | PE9 |

- **Przycisk 12×12 (4 nóżki):** nóżki są połączone parami wewnątrz. Jedna para idzie do pinu z tabeli, druga do GND. Wejścia mają podciąganie do 3,3 V, więc nic więcej nie trzeba.
- **Wspólne GND bez płytki stykowej:** drugą nóżką tej samej pary GND można przeciągnąć przewód do następnego przycisku i tak dalej w łańcuchu. GND jest w CN14 obok D13 oraz w CN5.
- **Buzzer:** jedna nóżka do D3, druga do GND. Głośność to wypełnienie PWM.

## Stan projektu

| Część | Stan |
|---|---|
| `core/`: protokół, filtr, Snake, strefy dłoni | gotowe, testy na Macu przechodzą |
| `esp32cam/`: firmware kamery | działa na płytce |
| `tools/`: dane z HaGRID, trening, eksport do C | detektor położenia dłoni: `prepare_grid.py`, `train_grid.py`, `export_model_c.py` |
| `n6/`: gra, podgląd, sieć na Cortex-M55 | działa na płytce, około 19 kl./s z kamery |
| Klasyfikator kierunku palca (stara wersja) | słabo rozróżniał lewo, prawo i dół; kod w `archive/classifier_v2` |

## Przygotowanie

```bash
cd tools
uv venv --python 3.12 .venv
uv pip install --python .venv/bin/python -r requirements.txt
```

PlatformIO instaluje się osobno:

```bash
uv tool install --python 3.12 platformio
```

## 1. Uruchomienie kamery

Włóż ESP32-CAM do programatora, podłącz USB i wgraj firmware:

```bash
cd esp32cam
pio run -e usb -t upload
```

Znajdź port programatora:

```bash
ls /dev/cu.*
```

Czerwona dioda z tyłu płytki:
- **wolne miganie:** obraz jest wysyłany
- **szybkie miganie:** błąd uruchamiania kamery, sprawdź taśmę kamery i zasilanie

## 2. Zbieranie danych

```bash
cd tools
.venv/bin/python collect.py --port /dev/cu.usbserial-XXXX --session ania_salon_1
```

Klawisze: `0`-`5` wybór klasy, spacja start/stop zapisu, `q` wyjście.

Wskazówki:
- **Ustawienie kamery:** zamocuj ją już teraz tak jak w konsoli. Obrót kamery po treningu zamieni kierunki.
- **Sesje:** nagraj co najmniej 4, a każda powinna mieć inną osobę, miejsce lub światło. Na start celuj w 200-400 zdjęć na klasę w sesji.
- **Klasa `none`:** nagraj puste tło, twarz, tułów i dłoń w ruchu. Bez tego model będzie widział gesty tam, gdzie ich nie ma.
- **Warunki pokazu:** jeśli konsola ma działać w konkretnej sali, nagraj tam przynajmniej jedną sesję.

## 2a. Dane z HaGRID zamiast własnych nagrań

Zamiast nagrywać gesty, można użyć próbki publicznego zbioru [HaGRID](https://github.com/hukenovs/hagrid), czyli [hagrid-sample-30k-384p](https://huggingface.co/datasets/cj-mills/hagrid-sample-30k-384p) (1 GB, licencja CC BY-SA 4.0: trzeba podać autorów, a model z niego wytrenowany najpewniej udostępniać na tej samej licencji).

```bash
cd tools
.venv/bin/python -I prepare_hagrid.py --src external/hagrid30k/unpacked --out data_hagrid
.venv/bin/python train.py --data data_hagrid --val-sessions hagrid_val
```

- **Kierunki:** pochodzą z gestu `one` (palec w górę) obróconego o 90, 180 i 270 stopni.
- **Brak gestu:** to inne gesty, dłonie bez gestu i fragmenty tła.
- **Odległość:** dłoń ma wypełniać mniej więcej połowę kadru, więc trzymaj ją blisko kamery.

## 2b. Detektor położenia dłoni (obecny model)

```bash
cd tools
.venv/bin/python -I prepare_grid.py --src external/hagrid30k/unpacked --out data_grid
.venv/bin/python train_grid.py --data data_grid --out model_grid
.venv/bin/python export_model_c.py --model model_grid/grid_int8.tflite
.venv/bin/python tests/compare_c_model.py --data data_grid/val.npz
```

- **Dane:** wycinki 96×96 ze zdjęć HaGRID z dłonią w losowym miejscu i losowej wielkości, do tego mapa 12×12 ze środkiem dłoni. Nie trzeba niczego nagrywać.
- **Sieć:** jak FOMO. Zamiast jednej odpowiedzi dla całego obrazu daje dla każdego pola siatki szansę na tło, dłoń i pięść.
- **Na N6:** `core/src/hand.c` bierze najlepsze pole, liczy środek ze średniej ważonej sąsiadów i zamienia położenie na strefę.
- **Eksport:** `export_model_c.py` zapisuje wagi do `core/include/gesture_net_data.h`, a `compare_c_model.py` sprawdza, czy silnik C liczy to samo co TensorFlow Lite.

## 3. Trening i test

```bash
.venv/bin/python train.py --val-sessions ania_salon_2
```

Sesja walidacyjna nie bierze udziału w treningu, więc wynik pokazuje działanie w nowych warunkach. Najlepiej użyć sesji z osobą lub miejscem, których nie ma w pozostałych.

Wynik trafia do `tools/model/`:
- `gesture_int8.tflite`: model dla ST Edge AI
- `model_meta.json`: trafność, macierz pomyłek i parametry kwantyzacji

Wejście modelu to obraz 96×96 w formacie int8, liczony na N6 jako `piksel - 128`. Sprawdź w `model_meta.json`, czy `input_scale` wynosi około 1/255, a `input_zero_point` to -128.

Test modelu na żywo:

```bash
.venv/bin/python live.py --port /dev/cu.usbserial-XXXX
```

## 4. Połączenie ze STM32N6

Wszystko wpina się w **żeńskie złącza Arduino** (CN4, CN5, CN13, CN14), poza diodą ekranu. Piny pochodzą z instrukcji [UM3417](docs/um3417-rev3.pdf) (tabela 12). Poziom pinów cyfrowych to 3,3 V. Podłączaj przy odłączonym zasilaniu.

Do ESP32-CAM wgraj wersję wysyłającą obraz przez UART (przez dolną płytkę-programator, potem programator odłącz):

```bash
cd esp32cam
pio run -e link -t upload
```

### Wyświetlacz ILI9341 (SPI5)

| Wyświetlacz | Nucleo | Pin STM32 |
|---|---|---|
| VCC | 3V3 (CN5 pin 4) | |
| GND | GND (CN5 pin 6) | |
| CS | D10 | PA3 |
| RESET | D8 | PD12 |
| DC/RS | D9 | PD7 |
| SDI/MOSI | D11 | PG2, SPI5 MOSI |
| SCK | D13 | PE15, SPI5 SCK |
| LED | CN3 pin 16 (męski 3V3, prawy rząd, 8. pin od góry) | |
| SDO/MISO | nie podłączaj | |

### ESP32-CAM (UART)

| ESP32-CAM | Nucleo | Pin STM32 |
|---|---|---|
| 5V | 5V (CN5 pin 5) | |
| GND | GND (CN5 pin 7) | |
| IO14 (TX) | D0 | PD9, USART3 RX |

- **IO13:** zostaw wolne. D1 zajmuje przycisk START, a STM32 i tak nic do kamery nie wysyła.
- **Karta SD w ESP32-CAM:** nie wkładaj jej, bo zajmuje te same piny.
- **Zasilanie:** jeśli ESP32-CAM lub Nucleo resetują się przy pracy, zasil kamerę z osobnego źródła 5 V i zostaw połączone masy.

Wariant zapasowy z kamerą na magistrali SPI ekranu: `pio run -e spi -t upload` dla ESP32 i `make EXTRA_CFLAGS=-DCAMERA_LINK_SPI=1` dla N6. Wymaga jednak drugiego przewodu na zegarze SCK, poza złączami Arduino.

## 5. Uruchomienie firmware'u N6

```bash
cd n6
./run.sh
```

- Program trafia do RAM, więc po odłączeniu zasilania trzeba go wgrać ponownie.
- Przed każdym wgraniem odłącz i podłącz USB od Nucleo, bo działający program blokuje debuger.
- `JP2` (`BOOT1`) musi być w pozycji do programowania.
- Na tym Macu podłączaj Nucleo przez hub, bo bezpośrednio ST-LINK zgłaszał `DEV_USB_COMM_ERR`.
- Statystyki są na porcie ST-LINK, 2 Mbaud: `tools/.venv/bin/python tools/keys.py`.
- Test zamienionych przewodów ekranu: `make clean && make EXTRA_CFLAGS=-DLCD_WIRING_SCAN`.

## 6. Start bez Maca (program na stałe w pamięci flash)

STM32N6 nie ma własnej pamięci flash, ale Nucleo ma zewnętrzną (MX25UM51245G). Po włączeniu zasilania ROM procesora kopiuje z niej program do RAM i go uruchamia, więc `run.sh` nie jest potrzebny.

1. Zworka **JP2 (BOOT1) na 1**, czyli w pozycji programowania. Podłącz Nucleo przez hub.
2. Wgraj program na stałe:

   ```bash
   cd n6
   ./flash.sh
   ```

3. Odłącz zasilanie i przełóż **JP2 na 0**. JP1 (BOOT0) zostaje na 0.
4. Włącz zasilanie, np. ładowarką USB w gnieździe ST-LINK. Konsola startuje sama.

Żeby wgrać nową wersję, przełóż JP2 z powrotem na 1 i powtórz od kroku 1. `run.sh` też działa tylko z JP2 na 1.

Bez Maca nie ma klawiatury, więc dopóki nie ma przycisków, menu obsługuje niebieski przycisk **USER** na Nucleo:
- krótko: następna pozycja (DÓŁ),
- pół sekundy: wybór (A),
- 1,5 sekundy: powrót (B).

W grach działają gesty.

## Testy bez sprzętu

```bash
cmake -S core -B build/core
cmake --build build/core
ctest --test-dir build/core --output-on-failure
tools/.venv/bin/python tools/tests/test_tools.py
```

Sprawdzenie pipeline'u treningu na danych syntetycznych. Dobry wynik oznacza tylko, że skrypty działają, a nie że model rozpoznaje dłonie:

```bash
cd tools
.venv/bin/python tests/make_synthetic.py --out /tmp/syn
.venv/bin/python train.py --data /tmp/syn --val-sessions syn_val --out /tmp/syn_model
```

## Narzędzia STM32

`STM32_Programmer_CLI` i `STM32_SigningTool_CLI` są w pakiecie STM32CubeIDE w tym Macu, ale nie ma ich w `PATH`. Kompilator Homebrew `arm-none-eabi-gcc` nie ma biblioteki standardowej, więc do N6 użyj kompilatora z CubeIDE.

Tryby startu Nucleo według dokumentacji Zephyra:

| Tryb | BOOT0 (JP1) | BOOT1 (JP2) |
|---|---|---|
| Programowanie i debugowanie | 0 | 1 |
| Normalna praca z pamięci flash | 0 | 0 |
