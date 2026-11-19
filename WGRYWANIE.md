# Wgrywanie konsoli GAMEBOY (bez kompilowania)

Gotowe pliki są w folderze [`firmware/`](firmware):

| Plik | Dokąd |
|---|---|
| `esp32cam_uart.bin` | kamera ESP32-CAM |
| `gameboy_n6_flash.bin` | Nucleo STM32N6, na stałe do pamięci flash |

Pobierz oba: kliknij plik, a potem przycisk pobierania (strzałka w dół) po prawej.

## 1. Kamera ESP32-CAM

1. Załóż ESP32-CAM na dolną płytkę-programator i podłącz go kablem USB do komputera.
2. W przeglądarce **Chrome** albo **Edge** otwórz https://espressif.github.io/esptool-js/
3. Baudrate zostaw domyślny. Kliknij **Connect** i wybierz port programatora (np. `USB Serial`, `CH340`, `usbserial`).
4. W sekcji programowania:
   - **Flash Address:** `0x0`
   - **File:** `esp32cam_uart.bin`
5. Kliknij **Program** i poczekaj na 100%.
6. Odłącz programator i zdejmij z niego ESP32-CAM.

## 2. Podłączenie kabli

Wszystko idzie do **żeńskich** złączy Arduino na Nucleo, poza diodą ekranu. Podłączaj przy odłączonym zasilaniu.

### Ekran ILI9341

| Ekran | Nucleo |
|---|---|
| VCC | 3V3 (CN5 pin 4) |
| GND | GND (CN5 pin 6) |
| CS | D10 |
| RESET | D8 |
| DC | D9 |
| SDI (MOSI) | D11 |
| SCK | D13 |
| LED | męski pin 3V3: CN3 pin 16 (prawy rząd, 8. pin od góry) |
| SDO (MISO) | nic |

### Kamera ESP32-CAM (górna płytka, bez programatora)

| ESP32-CAM | Nucleo |
|---|---|
| 5V | 5V (CN5 pin 5) |
| GND | GND (CN5 pin 7) |
| IO14 | D0 |

### Przyciski i buzzer (opcjonalnie)

| Element | Nucleo |
|---|---|
| GÓRA | D2 |
| DÓŁ | D4 |
| LEWO | D5 |
| PRAWO | D6 |
| A | D7 |
| B | D14 |
| START | D1 |
| buzzer: jedna nóżka | D3 |
| buzzer: druga nóżka | GND |

- **Przycisk 12×12 ma 4 nóżki połączone parami:** jedna para idzie do pinu z tabeli, druga do GND (CN14 pin 7, obok D13).
- **GND łańcuchem:** od drugiej nóżki pary GND można iść kablem do następnego przycisku.

## 3. Nucleo, na stałe

1. Zainstaluj **STM32CubeProgrammer** ze strony st.com (darmowe konto ST).
2. Zworka **JP2 (BOOT1) w pozycji 1**, czyli programowanie. JP1 na 0.
3. Podłącz Nucleo kablem USB-C do gniazda ST-LINK.
4. W STM32CubeProgrammer, po prawej stronie:
   - wybierz **ST-LINK**,
   - **Mode:** `Hot plug`,
   - **Access port:** `1`,
   - kliknij **Connect**.
5. Po lewej kliknij ikonę **External loaders** (EL) i zaznacz `MX25UM51245G_STM32N6570-NUCLEO`.
6. Po lewej kliknij **Erasing & Programming** (ikona ze strzałką w dół):
   - **File path:** `gameboy_n6_flash.bin`,
   - **Start address:** `0x70000000`,
   - zaznacz **Verify programming**,
   - kliknij **Start Programming** i poczekaj na komunikat o sukcesie.
7. Kliknij **Disconnect** i odłącz USB.
8. Przełóż zworkę **JP2 na 0**.
9. Podłącz zasilanie, np. ładowarkę USB do gniazda ST-LINK. Po chwili mignie test kolorów i pojawi się menu **GAMEBOY**.

Gdyby **Connect** się nie udawał, odłącz i podłącz USB, a potem kliknij **Connect** od razu.

## Sterowanie

| Gdzie | Co robić |
|---|---|
| Menu | GÓRA/DÓŁ ruch, A wybór, B powrót |
| Menu bez przycisków | niebieski przycisk USER na Nucleo: krótko = następna pozycja, pół sekundy = wybór, 1,5 s = powrót |
| Snake | strzałki albo dłoń w strefie kadru, A albo pięść = start i pauza, B = menu |
| Dino | A albo pięść albo dłoń u góry = skok, DÓŁ albo dłoń na dole = schylenie, START = pauza, B = menu |

Dłoń trzymaj otwartą, palcami do góry, w odległości około 40–70 cm od kamery, tak żeby zajmowała 1/4–1/3 podglądu.
