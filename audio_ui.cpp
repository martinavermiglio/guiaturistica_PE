#include "audio_ui.h"
#include "shared_data.h"
#include <WiFi.h>
#include <Wire.h>
#include <LittleFS.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "AudioFileSourceLittleFS.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

static unsigned long ultimoRefrescoOLED = 0;
const unsigned long INTERVALO_OLED_MS = 250;
static uint8_t pantallaActual = 0;
static unsigned long ultimoCambioMenu = 0;

static AudioGeneratorMP3 *mp3 = nullptr;
static AudioFileSourceLittleFS *file = nullptr;
static AudioOutputI2S *out = nullptr;
static bool reproduciendoStream = false;

static int ultimoEstadoWiFi = 0;
static volatile uint8_t razonDesconexionWiFi = 0;

static void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        razonDesconexionWiFi = info.wifi_sta_disconnected.reason;
    }
}

static const char* traducirRazonWiFi(uint8_t razon) {
    switch (razon) {
        case 201: return "No ve la red (5GHz?)";
        case 15:  return "Clave mal o WPA3";
        case 202: return "Fallo autenticacion";
        case 204: return "Timeout handshake";
        case 205: return "Fallo asociacion";
        case 2:
        case 3:
        case 8:   return "Cortado por el movil";
        default:  return "Error de enlace";
    }
}

static bool intentarEnlaceWiFi(const char* ssid, const char* password, wifi_power_t potencia, const char* etiquetaPotencia) {
    razonDesconexionWiFi = 0;
    WiFi.disconnect(true);
    delay(150);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setTxPower(potencia);

    display.clearDisplay();
    display.setCursor(0, 0);
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.println("Escaneando 2.4 GHz...");
    display.display();

    int totalRedes = WiFi.scanNetworks();
    bool vista = false;
    int rssi = 0;
    for (int i = 0; i < totalRedes; i++) {
        if (WiFi.SSID(i) == String(ssid)) {
            vista = true;
            rssi = WiFi.RSSI(i);
            break;
        }
    }
    WiFi.scanDelete();

    display.clearDisplay();
    display.setCursor(0, 0);
    if (vista) {
        display.printf("Red OK (%d dBm)\n", rssi);
    } else {
        display.printf("Red NO vista (%d)\n", totalRedes);
    }
    display.printf("Conectando (%s)...\n", etiquetaPotencia);
    display.println(ssid);
    display.display();

    WiFi.begin(ssid, password);

    unsigned long inicio = millis();
    int puntos = 0;
    while (WiFi.status() != WL_CONNECTED && millis() - inicio < 12000) {
        Serial.print(".");
        display.print(".");
        puntos++;
        if (puntos % 20 == 0) display.println();
        display.display();
        delay(500);
    }
    Serial.println();

    return (WiFi.status() == WL_CONNECTED);
}

void initWiFi(const char* ssid, const char* password) {
    WiFi.onEvent(onWiFiEvent);

    bool conectado = intentarEnlaceWiFi(ssid, password, WIFI_POWER_8_5dBm, "8.5dBm");
    if (!conectado) {
        conectado = intentarEnlaceWiFi(ssid, password, WIFI_POWER_11dBm, "11dBm");
    }

    ultimoEstadoWiFi = WiFi.status();
    wifi_conectado = conectado;

    display.clearDisplay();
    display.setCursor(0, 0);
    display.setTextSize(1);

    if (wifi_conectado) {
        Serial.print("[WIFI] Conectado! IP: ");
        Serial.println(WiFi.localIP());

        display.println("WiFi CONECTADO!");
        display.println("---------------------");
        display.print("IP: ");
        display.println(WiFi.localIP());
        display.printf("Senal: %d dBm\n", WiFi.RSSI());
        display.display();
        delay(2000);
    } else {
        Serial.printf("[WIFI] Fallo. Status=%d Razon=%d\n", ultimoEstadoWiFi, razonDesconexionWiFi);

        display.printf("ERROR WIFI (R:%d)\n", razonDesconexionWiFi);
        display.println("---------------------");
        display.println(traducirRazonWiFi(razonDesconexionWiFi));
        display.display();
        delay(4000);
    }
}

void initDisplay() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
        Serial.println(F("[ERROR] Fallo al iniciar OLED GM009606V4.2"));
    }
    display.clearDisplay();
    display.display();
}

void initAudio() {
    if (!LittleFS.begin(true)) {
        Serial.println(F("[AUDIO] Error montando LittleFS"));
    }
    out = new AudioOutputI2S(0, AudioOutputI2S::EXTERNAL_I2S);
    out->SetPinout(PIN_I2S_OUT_BCLK, PIN_I2S_OUT_LRC, PIN_I2S_OUT_DIN);
    out->SetGain(0.8); // Ajusta entre 0.1 y 1.0 segun el volumen deseado
}

static void iniciarAudioMP3(const char* rutaArchivo) {
    if (mp3 && mp3->isRunning()) {
        mp3->stop();
    }
    if (file) {
        delete file;
        file = nullptr;
    }
    if (mp3) {
        delete mp3;
        mp3 = nullptr;
    }

    if (!LittleFS.exists(rutaArchivo)) {
        Serial.printf("[AUDIO] Archivo no encontrado en LittleFS: %s\n", rutaArchivo);
        reproduciendoStream = false;
        return;
    }

    file = new AudioFileSourceLittleFS(rutaArchivo);
    mp3 = new AudioGeneratorMP3();
    mp3->begin(file, out);
    reproduciendoStream = true;
    Serial.printf("[AUDIO] Reproduciendo MP3: %s\n", rutaArchivo);
}

static void procesarAudioMP3() {
    if (mp3 && mp3->isRunning()) {
        if (!mp3->loop()) {
            mp3->stop();
            reproduciendoStream = false;
            Serial.println(F("[AUDIO] Pista finalizada."));
        }
    } else {
        reproduciendoStream = false;
    }
}

void actualizarPantalla() {
    wifi_conectado = (WiFi.status() == WL_CONNECTED);

    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);

    if (wifi_conectado) {
        display.println("BARRI GOTIC [WiFi]");
    } else {
        display.printf("BARRI GOTIC [OFF:%d]\n", razonDesconexionWiFi);
    }
    display.println("---------------------");

    char zonaLocal[32];
    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        strncpy(zonaLocal, zona_actual, sizeof(zonaLocal));
        xSemaphoreGive(dataMutex);
    } else {
        strcpy(zonaLocal, "Cargando...");
    }

    if (millis() - ultimoCambioMenu > 4000) {
        pantallaActual = (pantallaActual + 1) % 2;
        ultimoCambioMenu = millis();
    }

    if (pantallaActual == 0) {
        display.printf("Zona: %s\n", zonaLocal);
        display.printf("Audio: %s\n", reproduciendoStream ? "REPRODUCIENDO" : "EN ESPERA");
        if (gps_fix_valido) {
            display.printf("GPS: %.4f,%.4f\n", latitud_actual, longitud_actual);
        } else {
            display.println("GPS: Buscando sat...");
        }
    } else {
        display.printf("Ruido: %.1f dB\n", nivel_ruido_db);
        display.printf("Radar: %s\n", movimiento_detectado ? "MOVIMIENTO" : "DESPEJADO");
        display.printf("Afluencia: %d disp.\n", dispositivos_cercanos);
    }

    display.display();
}

void TaskAudioDisplay(void *pvParameters) {
    for (;;) {
        if (nueva_pista_disponible) {
            char rutaLocal[128];
            if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
                strncpy(rutaLocal, url_audio_actual, sizeof(rutaLocal));
                nueva_pista_disponible = false;
                xSemaphoreGive(dataMutex);

                iniciarAudioMP3(rutaLocal);
            }
        }

        procesarAudioMP3();
        audio_reproduciendo = reproduciendoStream;

        if (millis() - ultimoRefrescoOLED >= INTERVALO_OLED_MS) {
            actualizarPantalla();
            ultimoRefrescoOLED = millis();
        }

        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
