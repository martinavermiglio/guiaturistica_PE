#ifndef SHARED_DATA_H
#define SHARED_DATA_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

extern SemaphoreHandle_t dataMutex;

extern volatile float latitud_actual;
extern volatile float longitud_actual;
extern volatile bool gps_fix_valido;
extern volatile float nivel_ruido_db;
extern volatile bool movimiento_detectado;
extern volatile int dispositivos_cercanos;

extern char zona_actual[32];
extern char url_audio_actual[128];
extern volatile bool nueva_pista_disponible;

extern volatile bool wifi_conectado;
extern volatile bool audio_reproduciendo;

#endif