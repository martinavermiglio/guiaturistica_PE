#ifndef TELEMETRIA_H
#define TELEMETRIA_H

#include <Arduino.h>
#include <driver/i2s.h>
#include <driver/uart.h>

// ==================== GPS NEO-6M (UART1 nativo, igual que gps_scan) ====================
#define GPS_UART_NUM      UART_NUM_1
#define GPS_RX_PIN        5  // ESP32 RX (GPIO 5) 
#define GPS_TX_PIN        4  // ESP32 TX (GPIO 4) 
#define GPS_BAUDRATE      9600

// ==================== Micrófono INMP441 (I2S de entrada) ====================
#define PIN_I2S_IN_WS     15  // L/R Clock (word select)
#define PIN_I2S_IN_SCK    16  // Bit clock
#define PIN_I2S_IN_SD     13  // Serial data (micrófono -> ESP32)
#define I2S_IN_PORT       I2S_NUM_1
#define I2S_SAMPLE_RATE   16000
#define DB_CALIBRACION_OFFSET  -22.0f

// ==================== Radar de movimiento (RCWL-0516 / HC-SR501) ====================
#define RADAR_PIN         6

// ==================== WiFi Sniffer (estimación de afluencia) ====================
#define SNIFFER_VENTANA_MS        60000
#define SNIFFER_MAX_DISPOSITIVOS  128

// ==================== Cliente REST Sentilo ====================
#define SENTILO_HOST            "147.83.83.21"
#define SENTILO_PORT            8081
#define SENTILO_API_TOKEN       "2f75088f99cafb51b99668657d0d2aed1862770a398050d928c839f8967c0b1a"
#define SENTILO_PROVIDER_ID     "grup_4-103@audioguia"
#define SENTILO_SENSOR_GPS        "gps"
#define SENTILO_SENSOR_RUIDO      "micro"
#define SENTILO_SENSOR_MOVIMIENTO "movimiento"
#define SENTILO_SENSOR_AFLUENCIA  "afluencia"
#define SENTILO_INTERVALO_ENVIO_MS 30000

// ==================== Zonas turísticas (Geofencing) ====================
struct ZonaTuristica {
    const char* nombre;
    double lat;
    double lon;
    double radioMetros;
    const char* audioURL;
};

void initGPS();
void initMicrofono();
void initRadar();
void initSnifferWiFi();

void TaskSensors(void *pvParameters);

#endif