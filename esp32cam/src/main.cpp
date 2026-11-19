// Pobiera z OV2640 obraz 96x96 w skali szarości i wysyła go ramkami z core/frame_protocol.
// Wi-Fi i Bluetooth pozostają wyłączone, żeby nie zakłócały kamery i nie zwiększały poboru prądu.
//
// Tryby (LINK_MODE w platformio.ini):
//   0 USB:  ramki do Maca przez programator (zbieranie danych, live.py)
//   1 UART: ramki do STM32N6 przez UART2 (stara wersja: GPIO14 TX)
//   2 SPI:  ESP32 jest urządzeniem slave na magistrali SPI ekranu; STM32N6 sam
//           pobiera najnowszą klatkę, gdy jej potrzebuje (obecna wersja obudowy)

#include <Arduino.h>

#include "driver/spi_slave.h"
#include "esp_heap_caps.h"

#include "esp_camera.h"
#include "frame_protocol.h"

// Piny kamery płytki AI-Thinker.
static const int PIN_PWDN = 32, PIN_XCLK = 0, PIN_SIOD = 26, PIN_SIOC = 27;
static const int PIN_D7 = 35, PIN_D6 = 34, PIN_D5 = 39, PIN_D4 = 36;
static const int PIN_D3 = 21, PIN_D2 = 19, PIN_D1 = 18, PIN_D0 = 5;
static const int PIN_VSYNC = 25, PIN_HREF = 23, PIN_PCLK = 22;

static const int PIN_LED_STATUS = 33;  // czerwona dioda z tyłu, aktywna stanem niskim
static const int PIN_LED_FLASH = 4;    // jasna dioda doświetlająca

#define LINK_USB 0
#define LINK_UART 1
#define LINK_SPI 2

// Bez karty SD piny 12-15 są wolne i to są sprzętowe piny HSPI tego układu.
// GPIO12 przy starcie wybiera napięcie pamięci flash, więc w trybie SPI jest tylko
// wyjściem danych (MISO), a STM32 nie może go podciągać do 3,3 V.
static const int PIN_LINK_TX = 14, PIN_LINK_RX = 13;
static const int PIN_SPI_SCK = 14, PIN_SPI_MISO = 12, PIN_SPI_MOSI = 13, PIN_SPI_CS = 15;

#if LINK_MODE == LINK_USB
static HardwareSerial &link_port = Serial;
#elif LINK_MODE == LINK_UART
static HardwareSerial &link_port = Serial2;
#endif

#if LINK_MODE == LINK_SPI
// Ramka 96x96 z nagłówkiem i CRC, dopełniona do wielokrotności 4 bajtów (wymóg DMA slave).
static constexpr size_t PIXELS = 96 * 96;
static constexpr size_t WIRE_SIZE = (FRAME_HEADER_SIZE + PIXELS + FRAME_CRC_SIZE + 3) & ~size_t(3);

// Trzy bufory: jeden czeka na odczyt przez STM32, w drugim jest najnowsza klatka,
// do trzeciego kamera wpisuje następną. Żaden nie zmienia się w trakcie wysyłania.
static uint8_t *wire[3];
static int latest = -1;
static int sending = -1;
static portMUX_TYPE wire_lock = portMUX_INITIALIZER_UNLOCKED;

static void spi_task(void *)
{
    for (;;) {
        portENTER_CRITICAL(&wire_lock);
        int index = latest;
        sending = index;
        portEXIT_CRITICAL(&wire_lock);
        if (index < 0) {
            vTaskDelay(1);
            continue;
        }
        spi_slave_transaction_t t = {};
        t.length = WIRE_SIZE * 8;
        t.tx_buffer = wire[index];
        t.rx_buffer = nullptr;
        // Czeka, aż STM32 opuści CS i odczyta ramkę; od razu potem kolejka dostaje nowszą.
        spi_slave_transmit(SPI2_HOST, &t, portMAX_DELAY);
        portENTER_CRITICAL(&wire_lock);
        sending = -1;
        portEXIT_CRITICAL(&wire_lock);
    }
}

static bool start_spi()
{
    for (int i = 0; i < 3; i++) {
        wire[i] = static_cast<uint8_t *>(heap_caps_calloc(1, WIRE_SIZE, MALLOC_CAP_DMA));
        if (wire[i] == nullptr) {
            return false;
        }
    }
    spi_bus_config_t bus = {};
    bus.mosi_io_num = PIN_SPI_MOSI;
    bus.miso_io_num = PIN_SPI_MISO;
    bus.sclk_io_num = PIN_SPI_SCK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = WIRE_SIZE;

    spi_slave_interface_config_t slave = {};
    slave.mode = 3;  // z DMA na ESP32 tryby 0 i 2 przesuwają dane, 1 i 3 działają
    slave.spics_io_num = PIN_SPI_CS;
    slave.queue_size = 1;

    // Odłączony przewód nie może udawać transmisji: CS i zegar w spoczynku wysoko.
    gpio_set_pull_mode((gpio_num_t)PIN_SPI_CS, GPIO_PULLUP_ONLY);
    gpio_set_pull_mode((gpio_num_t)PIN_SPI_SCK, GPIO_PULLUP_ONLY);
    gpio_set_pull_mode((gpio_num_t)PIN_SPI_MOSI, GPIO_PULLDOWN_ONLY);
    if (spi_slave_initialize(SPI2_HOST, &bus, &slave, SPI_DMA_CH_AUTO) != ESP_OK) {  // SPI2 = HSPI
        return false;
    }
    return xTaskCreatePinnedToCore(spi_task, "spi", 4096, nullptr, 5, nullptr, 0) == pdPASS;
}

// Wolny bufor: ani najnowszy, ani właśnie wysyłany.
static int free_buffer()
{
    portENTER_CRITICAL(&wire_lock);
    int index = 0;
    while (index == latest || index == sending) {
        index++;
    }
    portEXIT_CRITICAL(&wire_lock);
    return index;
}
#endif

static bool start_camera()
{
    camera_config_t config = {};
    config.pin_pwdn = PIN_PWDN;
    config.pin_reset = -1;
    config.pin_xclk = PIN_XCLK;
    config.pin_sccb_sda = PIN_SIOD;
    config.pin_sccb_scl = PIN_SIOC;
    config.pin_d7 = PIN_D7;
    config.pin_d6 = PIN_D6;
    config.pin_d5 = PIN_D5;
    config.pin_d4 = PIN_D4;
    config.pin_d3 = PIN_D3;
    config.pin_d2 = PIN_D2;
    config.pin_d1 = PIN_D1;
    config.pin_d0 = PIN_D0;
    config.pin_vsync = PIN_VSYNC;
    config.pin_href = PIN_HREF;
    config.pin_pclk = PIN_PCLK;
    config.xclk_freq_hz = 20000000;
    config.ledc_timer = LEDC_TIMER_0;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.pixel_format = PIXFORMAT_GRAYSCALE;
    config.frame_size = FRAMESIZE_96X96;
    config.fb_count = 2;
    config.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
    // Zawsze najnowsza klatka: przy sterowaniu grą stara klatka to tylko opóźnienie.
    config.grab_mode = CAMERA_GRAB_LATEST;
    return esp_camera_init(&config) == ESP_OK;
}

// Bez kamery nie ma czego wysyłać, więc szybkie miganie sygnalizuje błąd.
[[noreturn]] static void fail_forever()
{
    for (;;) {
        digitalWrite(PIN_LED_STATUS, !digitalRead(PIN_LED_STATUS));
        delay(100);
    }
}

void setup()
{
    pinMode(PIN_LED_STATUS, OUTPUT);
    digitalWrite(PIN_LED_STATUS, HIGH);
    pinMode(PIN_LED_FLASH, OUTPUT);
    digitalWrite(PIN_LED_FLASH, LOW);

#if LINK_MODE == LINK_USB
    link_port.setTxBufferSize(4096);
    link_port.begin(LINK_BAUD);
#elif LINK_MODE == LINK_UART
    Serial.begin(115200);
    link_port.setTxBufferSize(4096);
    link_port.begin(LINK_BAUD, SERIAL_8N1, PIN_LINK_RX, PIN_LINK_TX);
#else
    Serial.begin(115200);
#endif

    if (!start_camera()) {
        fail_forever();
    }
#if LINK_MODE == LINK_SPI
    if (!start_spi()) {
        fail_forever();
    }
#endif
}

void loop()
{
    static uint16_t seq = 0;

    camera_fb_t *fb = esp_camera_fb_get();
    if (fb == nullptr) {
        delay(5);
        return;
    }

#if LINK_MODE == LINK_SPI
    if (fb->len != PIXELS) {
        esp_camera_fb_return(fb);
        return;
    }
    int index = free_buffer();
    uint8_t *out = wire[index];
    uint16_t crc = frame_encode_header(out, seq, (uint16_t)fb->width, (uint16_t)fb->height, fb->buf);
    memcpy(out + FRAME_HEADER_SIZE, fb->buf, PIXELS);
    out[FRAME_HEADER_SIZE + PIXELS] = (uint8_t)(crc & 0xFF);
    out[FRAME_HEADER_SIZE + PIXELS + 1] = (uint8_t)(crc >> 8);
    esp_camera_fb_return(fb);
    portENTER_CRITICAL(&wire_lock);
    latest = index;
    portEXIT_CRITICAL(&wire_lock);
#else
    uint8_t header[FRAME_HEADER_SIZE];
    uint16_t crc = frame_encode_header(header, seq, (uint16_t)fb->width, (uint16_t)fb->height, fb->buf);
    const uint8_t crc_bytes[FRAME_CRC_SIZE] = {(uint8_t)(crc & 0xFF), (uint8_t)(crc >> 8)};

    link_port.write(header, sizeof(header));
    link_port.write(fb->buf, fb->len);
    link_port.write(crc_bytes, sizeof(crc_bytes));
    esp_camera_fb_return(fb);
#endif

    // Mignięcie co około sekundę oznacza, że strumień działa.
    if ((seq++ & 0x0F) == 0) {
        digitalWrite(PIN_LED_STATUS, !digitalRead(PIN_LED_STATUS));
#if LINK_MODE != LINK_USB
        Serial.printf("klatki z kamery: %u\r\n", (unsigned)seq);  // podgląd przez programator
#endif
    }
}
