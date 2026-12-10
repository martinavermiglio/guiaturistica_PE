# Servidor Sentilo

## Pa entrar

- Enlace: `http://147.83.83.21:8080/sentilo-catalog-web/grup_4-103`
- Iniciar SesiÃn:
    * user: adm4_103
    * contraseÃ±a: Adm4_103

## ParÃmetros

- SENTILO_URL: `http://147.83.83.21:8081` *En el puerto 8081 se encuentra el API de datos de Sentilo. El 8080 es para el catalo web.*
- CLAVE: `2f75088f99cafb51b99668657d0d2aed1862770a398050d928c839f8967c0b1a`
- PROVEEDOR: `grup_4-103@audioguia`
- SENSOR: `Microfon_test`  *Ejemplo de prueba. <SENSOR> requiere 
cambiarse para cada sensor*

## API RESTFul
*De nuevo, se usa el sensor de prueba como ejemplo de prueba. <SENSOR> requiere cambiarse para cada sensor*
- Para enviar datos: **curl -X PUT -H "IDENTITY_KEY: <CLAVE>" http://<SENTILO_URL>/data/<PROVEEDOR>/<SENSOR>/42.0**
    
    `curl -X PUT -H "IDENTITY_KEY:2f75088f99cafb51b99668657d0d2aed1862770a398050d928c839f8967c0b1a" http://147.83.83.21:8081/data/grup_4-103@audioguia/Microfon_test/42.0`
    
- Para recibir datos: **curl -X GET -H "IDENTITY_KEY: <CLAVE>" http://<SENTILO_URL>/data/<PROVEEDOR>/<SENSOR>/**

    `curl -X GET -H "IDENTITY_KEY:2f75088f99cafb51b99668657d0d2aed1862770a398050d928c839f8967c0b1a" http://147.83.83.21:8081/data/grup_4-103@audioguia/Microfon_test/`

---

## Pasos a seguir en el proyecto (ESP32 / PlatformIO)

### 1. Dar de alta el resto de sensores en el catálogo web
Antes de subir el código al ESP32, entra al catálogo web y asegúrate de tener creados bajo el proveedor `grup_4-103@audioguia` los 4 sensores que utiliza el firmware:
- `gps` *(Configurar **Data type: Text**, ya que envía `"lat,lon"` separados por coma)*
- `Microfon_test` *(O el nombre definitivo para el ruido en dB; **Data type: Numerical**)*
- `movimiento` *(**Data type: Boolean** o **Numerical** para recibir `0` o `1`)*
- `afluencia` *(**Data type: Numerical** para el conteo de dispositivos)*

*(Todos los sensores deben estar marcados como **Public** y asignados al mismo **Component**).*

---

### 2. Configurar credenciales en `telemetria.h`
Sustituye los valores de plantilla de la sección `Cliente REST Sentilo` en `telemetria.h` por los parámetros validados del grupo:

Ejemplo:
```cpp
// ==================== Cliente REST Sentilo ====================
#define SENTILO_HOST            "147.83.83.21"
#define SENTILO_PORT            8081
#define SENTILO_API_TOKEN       "2f75088f99cafb51b99668657d0d2aed1862770a398050d928c839f8967c0b1a"
#define SENTILO_PROVIDER_ID     "grup_4-103@audioguia"
#define SENTILO_SENSOR_GPS        "gps"
#define SENTILO_SENSOR_RUIDO      "Microfon_test"
#define SENTILO_SENSOR_MOVIMIENTO "movimiento"
#define SENTILO_SENSOR_AFLUENCIA  "afluencia"
#define SENTILO_INTERVALO_ENVIO_MS 30000 // Envío cada 30 segundos
```

---

### 3. Adaptar el envío HTTP a método `PUT` en `telemetria.cpp`
La API de Sentilo de la UPC recibe las observaciones mediante peticiones **`PUT`** con el valor concatenado en la URL (y cuerpo vacío), no mediante `POST` con JSON. Sustituye la función `enviarObservacionSentilo` en `telemetria.cpp` por:

```cpp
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
```

---

### 4. Conectividad WiFi del ESP32
- **Desde el laboratorio / campus:** El servidor `147.83.83.21` es accesible directamente desde la red interna de la UPC. Si conectas el ESP32 a través de un punto de acceso móvil (tethering con datos) en lugar de *eduroam*, recuerda que el puerto `8081` puede estar filtrado desde redes externas.
- **Verificación en tiempo real:** Abre el **Monitor Serie** en PlatformIO (a `115200` baudios) para comprobar que aparecen los mensajes `[SENTILO] OK ...` cada 30 segundos y recarga la pestaña **Sensors / Actuators** en el catálogo web para ver los gráficos actualizados.



