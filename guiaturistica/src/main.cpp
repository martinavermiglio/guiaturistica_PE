#include <Arduino.h>
#include "shared_data.h"
#include "audio_ui.h"
#include "telemetria.h" 

const char* WIFI_SSID = "martinavm";
const char* WIFI_PASS = "mvmmvmmvm";

SemaphoreHandle_t dataMutex = NULL;

volatile float latitud_actual = 41.3825;
volatile float longitud_actual = 2.1769;
volatile bool gps_fix_valido = false;
volatile float nivel_ruido_db = 0.0;
volatile bool movimiento_detectado = false;
volatile int dispositivos_cercanos = 0;

char zona_actual[32] = "Plaza Sant Jaume";
char url_audio_actual[128] = "";
volatile bool nueva_pista_disponible = false;

volatile bool wifi_conectado = false;
volatile bool audio_reproduciendo = false;

TaskHandle_t TaskAudioDisplayHandle = NULL;
TaskHandle_t TaskSensorsHandle = NULL;

void setup() {
    Serial.begin(115200);
    delay(500);

    dataMutex = xSemaphoreCreateMutex();

    initDisplay();
    initWiFi(WIFI_SSID, WIFI_PASS);
    initAudio();

    xTaskCreatePinnedToCore(
        TaskAudioDisplay,
        "TaskAudioDisplay",
        8192,
        NULL,
        2,
        &TaskAudioDisplayHandle,
        1
    );

    xTaskCreatePinnedToCore(
        TaskSensors,
        "TaskSensors",
        8192,
        NULL,
        1,
        &TaskSensorsHandle,
        0
    );
}

void loop() {
    vTaskDelete(NULL);
}