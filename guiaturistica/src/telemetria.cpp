#include "telemetria.h"
#include "shared_data.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_timer.h>
#include <HTTPClient.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

// ---------------------------------------------------------------------------
// Configuración y estado interno del GPS (adaptado de gps_scan.c)
// ---------------------------------------------------------------------------
#define GPS_RX_BUF_SIZE   1024
#define NMEA_MAX_LEN      128
#define NMEA_MAX_FIELDS   16

static char nmeaLine[NMEA_MAX_LEN];
static size_t nmeaLen = 0;
static bool gpsHadFix = false;

static uint32_t s_rx_bytes   = 0;
static uint32_t s_nmea_lines = 0;
static uint32_t s_rmc_lines  = 0;
static uint32_t s_rmc_valid  = 0;
static int64_t  lastDiagMs   = 0;

static const ZonaTuristica ZONAS[] = {
    {"Plaza Sant Jaume",      41.38295, 2.17743, 40.0, "http://TU_SERVIDOR/audios/sant_jaume.wav"},
    {"Catedral de Barcelona", 41.38397, 2.17587, 50.0, "http://TU_SERVIDOR/audios/catedral.wav"},
    {"Placa Reial",           41.37975, 2.17529, 35.0, "http://TU_SERVIDOR/audios/placa_reial.wav"},
    {"Call Jueu",             41.38271, 2.17618, 30.0, "http://TU_SERVIDOR/audios/call.wav"},
};
static const uint8_t NUM_ZONAS = sizeof(ZONAS) / sizeof(ZONAS[0]);
static int8_t zonaAnteriorIdx = -1;

static int32_t bufferI2S[256];

struct RegistroMAC {
    uint32_t hashMac;
    unsigned long timestampMs;
    bool enUso;
};
static RegistroMAC tablaMACs[SNIFFER_MAX_DISPOSITIVOS];

static unsigned long ultimoEnvioSentilo = 0;

// ---------------------------------------------------------------------------
// GPS + Parser NMEA + Geofencing
// ---------------------------------------------------------------------------
static double distanciaHaversineMetros(double lat1, double lon1, double lat2, double lon2) {
    const double R = 6371000.0;
    double dLat = radians(lat2 - lat1);
    double dLon = radians(lon2 - lon1);
    double a = sin(dLat / 2) * sin(dLat / 2) +
               cos(radians(lat1)) * cos(radians(lat2)) *
               sin(dLon / 2) * sin(dLon / 2);
    double c = 2 * atan2(sqrt(a), sqrt(1 - a));
    return R * c;
}

static double nmeaToDegrees(const char *field, char hemisphere) {
    double raw = strtod(field, NULL);
    int deg = (int)(raw / 100.0);
    double d = deg + (raw - deg * 100.0) / 60.0;
    if (hemisphere == 'S' || hemisphere == 'W') {
        d = -d;
    }
    return d;
}

static bool nmeaChecksumOk(const char *line) {
    const char *star = strchr(line, '*');
    if (star == NULL || strlen(star) < 3) {
        return false;
    }
    uint8_t cs = 0;
    for (const char *p = line + 1; p < star; p++) {
        cs ^= (uint8_t)*p;
    }
    return cs == (uint8_t)strtol(star + 1, NULL, 16);
}

static void evaluarGeofencing(double lat, double lon) {
    for (uint8_t i = 0; i < NUM_ZONAS; i++) {
        double dist = distanciaHaversineMetros(lat, lon, ZONAS[i].lat, ZONAS[i].lon);
        if (dist <= ZONAS[i].radioMetros) {
            if (zonaAnteriorIdx != (int8_t)i) {
                if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
                    strncpy(zona_actual, ZONAS[i].nombre, sizeof(zona_actual) - 1);
                    zona_actual[sizeof(zona_actual) - 1] = '\0';
                    strncpy(url_audio_actual, ZONAS[i].audioURL, sizeof(url_audio_actual) - 1);
                    url_audio_actual[sizeof(url_audio_actual) - 1] = '\0';
                    nueva_pista_disponible = true;
                    xSemaphoreGive(dataMutex);
                }
                zonaAnteriorIdx = i;
                Serial.printf("[GEOFENCING] Entrada en zona: %s (dist: %.1f m)\n", ZONAS[i].nombre, dist);
            }
            return;
        }
    }
}

static void procesarLineaNMEA(char *line) {
    if (line[0] != '$' || strlen(line) < 7) {
        return;
    }

    s_nmea_lines++;
    if (s_nmea_lines <= 5) {
        Serial.printf("[GPS] NMEA[%lu]: %s\n", (unsigned long)s_nmea_lines, line);
    }

    if (!nmeaChecksumOk(line)) {
        if (s_nmea_lines <= 5) {
            Serial.println("[GPS] Checksum INVALIDO en trama anterior");
        }
        return;
    }

    // Acepta tanto $GPRMC como $GNRMC
    if (strncmp(line + 3, "RMC", 3) != 0) {
        return;
    }

    s_rmc_lines++;
    if (s_rmc_lines <= 3) {
        Serial.printf("[GPS] RMC #%lu: %s\n", (unsigned long)s_rmc_lines, line);
    }

    char *star = strchr(line, '*');
    if (star) *star = '\0';

    char *fields[NMEA_MAX_FIELDS];
    int n = 0;
    char *p = line + 1;
    fields[n++] = p;
    while (*p && n < NMEA_MAX_FIELDS) {
        if (*p == ',') {
            *p = '\0';
            fields[n++] = p + 1;
        }
        p++;
    }
    if (n < 8) {
        return;
    }

    if (fields[2][0] == 'A' && fields[3][0] != '\0' && fields[5][0] != '\0') {
        double lat = nmeaToDegrees(fields[3], fields[4][0]);
        double lon = nmeaToDegrees(fields[5], fields[6][0]);

        latitud_actual = (float)lat;
        longitud_actual = (float)lon;
        gps_fix_valido = true;
        s_rmc_valid++;

        if (!gpsHadFix) {
            gpsHadFix = true;
            Serial.printf("[GPS] Primer FIX obtenido: %.5f, %.5f\n", lat, lon);
        }

        evaluarGeofencing(lat, lon);
    } else {
        gps_fix_valido = false;
    }
}

static void procesarGPS() {
    uint8_t buf[128];
    int n = uart_read_bytes(GPS_UART_NUM, buf, sizeof(buf), pdMS_TO_TICKS(20));

    if (n > 0) {
        s_rx_bytes += n;
        for (int i = 0; i < n; i++) {
            char c = (char)buf[i];
            if (c == '$') {
                nmeaLen = 0;
                nmeaLine[nmeaLen++] = c;
            } else if (c == '\n' || c == '\r') {
                if (nmeaLen > 0) {
                    nmeaLine[nmeaLen] = '\0';
                    procesarLineaNMEA(nmeaLine);
                    nmeaLen = 0;
                }
            } else if (nmeaLen > 0 && nmeaLen < NMEA_MAX_LEN - 1) {
                nmeaLine[nmeaLen++] = c;
            } else {
                nmeaLen = 0;
            }
        }
    }

    int64_t now = esp_timer_get_time() / 1000;
    if (now - lastDiagMs >= 5000) {
        lastDiagMs = now;
        Serial.printf("[GPS DIAG] rx_bytes=%lu nmea=%lu rmc=%lu valid=%lu\n",
                      (unsigned long)s_rx_bytes,
                      (unsigned long)s_nmea_lines,
                      (unsigned long)s_rmc_lines,
                      (unsigned long)s_rmc_valid);
    }
}

// ---------------------------------------------------------------------------
// Micrófono INMP441 -> dB (RMS)
// ---------------------------------------------------------------------------
static void procesarMicrofono() {
    size_t bytesLeidos = 0;
    esp_err_t res = i2s_read(I2S_IN_PORT, bufferI2S, sizeof(bufferI2S), &bytesLeidos, pdMS_TO_TICKS(50));
    if (res != ESP_OK || bytesLeidos == 0) return;

    int muestras = bytesLeidos / sizeof(int32_t);
    if (muestras <= 0) return;

    double media = 0;
    static double valores[256];

    for (int i = 0; i < muestras; i++) {
        int32_t muestra24 = bufferI2S[i] >> 8;
        valores[i] = (double)muestra24;
        media += valores[i];
    }
    media /= muestras;

    double suma = 0;
    for (int i = 0; i < muestras; i++) {
        double centrado = valores[i] - media;
        suma += centrado * centrado;
    }

    double rms = sqrt(suma / muestras);
    if (rms < 1.0) rms = 1.0;

    double db = 20.0 * log10(rms) + DB_CALIBRACION_OFFSET;
    if (db < 0) db = 0;

    nivel_ruido_db = (float)db;
}

// ---------------------------------------------------------------------------
// Radar de movimiento
// ---------------------------------------------------------------------------
static void procesarRadar() {
    movimiento_detectado = (digitalRead(RADAR_PIN) == HIGH);
}

// ---------------------------------------------------------------------------
// Sniffer WiFi (estimación de afluencia por dispositivos únicos)
// ---------------------------------------------------------------------------
static uint32_t hashMacAddress(const uint8_t* mac) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 6; i++) {
        h ^= mac[i];
        h *= 16777619u;
    }
    return h;
}

static void registrarDispositivo(uint32_t hash) {
    unsigned long ahora = millis();

    for (int i = 0; i < SNIFFER_MAX_DISPOSITIVOS; i++) {
        if (tablaMACs[i].enUso && tablaMACs[i].hashMac == hash) {
            tablaMACs[i].timestampMs = ahora;
            return;
        }
    }
    for (int i = 0; i < SNIFFER_MAX_DISPOSITIVOS; i++) {
        if (!tablaMACs[i].enUso) {
            tablaMACs[i].hashMac = hash;
            tablaMACs[i].timestampMs = ahora;
            tablaMACs[i].enUso = true;
            return;
        }
    }
}

typedef struct {
    uint16_t frame_ctrl;
    uint16_t duration_id;
    uint8_t addr1[6];
    uint8_t addr2[6];
    uint8_t addr3[6];
    uint16_t seq_ctrl;
} wifi_mgmt_hdr_t;

static void IRAM_ATTR callbackPromiscuo(void* buf, wifi_promiscuous_pkt_type_t tipo) {
    if (tipo != WIFI_PKT_MGMT) return;

    const wifi_promiscuous_pkt_t* paquete = (wifi_promiscuous_pkt_t*)buf;
    const uint8_t* payload = paquete->payload;

    uint16_t frameControl = payload[0] | (payload[1] << 8);
    uint8_t subtipo = (frameControl >> 4) & 0x0F;

    if (subtipo != 0x04) return;

    const wifi_mgmt_hdr_t* cabecera = (const wifi_mgmt_hdr_t*)payload;
    uint32_t hash = hashMacAddress(cabecera->addr2);
    registrarDispositivo(hash);
}

static void expirarYContarDispositivos() {
    unsigned long ahora = millis();
    int contador = 0;
    for (int i = 0; i < SNIFFER_MAX_DISPOSITIVOS; i++) {
        if (tablaMACs[i].enUso) {
            if (ahora - tablaMACs[i].timestampMs > SNIFFER_VENTANA_MS) {
                tablaMACs[i].enUso = false;
            } else {
                contador++;
            }
        }
    }
    dispositivos_cercanos = contador;
}

// ---------------------------------------------------------------------------
// Cliente REST Sentilo
// ---------------------------------------------------------------------------
static bool enviarObservacionSentilo(const char* sensorId, const String& valor) {
    if (WiFi.status() != WL_CONNECTED) return false;

    HTTPClient http;
    String url = String("http://") + SENTILO_HOST + ":" + SENTILO_PORT +
                  "/data/" + SENTILO_PROVIDER_ID + "/" + sensorId + "/" + valor;

    http.begin(url);
    http.addHeader("IDENTITY_KEY", SENTILO_API_TOKEN);

    int codigoRespuesta = http.PUT("");
    bool ok = (codigoRespuesta == 200 || codigoRespuesta == 201);

    if (ok) {
        Serial.printf("[SENTILO] OK %s -> %s\n", sensorId, valor.c_str());
    } else {
        Serial.printf("[SENTILO] Error al enviar %s: HTTP %d\n", sensorId, codigoRespuesta);
    }

    http.end();
    return ok;
}

static void enviarTelemetriaCompleta() {
    float lat, lon, ruido;
    bool movimiento;
    int dispositivos;

    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        lat = latitud_actual;
        lon = longitud_actual;
        ruido = nivel_ruido_db;
        movimiento = movimiento_detectado;
        dispositivos = dispositivos_cercanos;
        xSemaphoreGive(dataMutex);
    } else {
        return;
    }

    char bufferGPS[32];
    char bufferDB[16];
    snprintf(bufferGPS, sizeof(bufferGPS), "%.5f,%.5f", lat, lon);
    snprintf(bufferDB, sizeof(bufferDB), "%.1f", ruido);

    enviarObservacionSentilo(SENTILO_SENSOR_GPS, String(bufferGPS));
    enviarObservacionSentilo(SENTILO_SENSOR_RUIDO, String(bufferDB));
    enviarObservacionSentilo(SENTILO_SENSOR_MOVIMIENTO, movimiento ? "1" : "0");
    enviarObservacionSentilo(SENTILO_SENSOR_AFLUENCIA, String(dispositivos));
}

// ---------------------------------------------------------------------------
// Inicialización de periféricos
// ---------------------------------------------------------------------------
void initGPS() {
    uart_config_t cfg = {
        .baud_rate = GPS_BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };
    ESP_ERROR_CHECK(uart_driver_install(GPS_UART_NUM, GPS_RX_BUF_SIZE, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(GPS_UART_NUM, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(GPS_UART_NUM, GPS_TX_PIN, GPS_RX_PIN,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    Serial.printf("[GPS] Iniciado en UART1 (TX=%d RX=%d, %d baud)\n",
                  GPS_TX_PIN, GPS_RX_PIN, GPS_BAUDRATE);
}

void initMicrofono() {
    i2s_config_t config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = I2S_SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 4,
        .dma_buf_len = 256,
        .use_apll = false
    };

    i2s_pin_config_t pines = {
        .bck_io_num = PIN_I2S_IN_SCK,
        .ws_io_num = PIN_I2S_IN_WS,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = PIN_I2S_IN_SD
    };

    i2s_driver_install(I2S_IN_PORT, &config, 0, NULL);
    i2s_set_pin(I2S_IN_PORT, &pines);
}

void initRadar() {
    pinMode(RADAR_PIN, INPUT);
}

void initSnifferWiFi() {
    for (int i = 0; i < SNIFFER_MAX_DISPOSITIVOS; i++) {
        tablaMACs[i].enUso = false;
    }

    esp_wifi_set_promiscuous(true);
    esp_wifi_set_promiscuous_rx_cb(&callbackPromiscuo);

    uint8_t canalActual;
    wifi_second_chan_t canalSecundario;
    esp_wifi_get_channel(&canalActual, &canalSecundario);
    esp_wifi_set_channel(canalActual, WIFI_SECOND_CHAN_NONE);
}

// ---------------------------------------------------------------------------
// Tarea principal (Núcleo 0)
// ---------------------------------------------------------------------------
void TaskSensors(void *pvParameters) {
    initGPS();
    initMicrofono();
    initRadar();
    initSnifferWiFi();

    for (;;) {
        procesarGPS();
        procesarMicrofono();
        procesarRadar();
        expirarYContarDispositivos();

        if (millis() - ultimoEnvioSentilo >= SENTILO_INTERVALO_ENVIO_MS) {
            enviarTelemetriaCompleta();
            ultimoEnvioSentilo = millis();
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}