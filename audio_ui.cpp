void initWiFi(const char* ssid, const char* password) {
    WiFi.disconnect(true);  // Limpia configuraciones previas guardadas en flash
    delay(100);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    display.clearDisplay();
    display.setCursor(0, 0);
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.println("Conectando WiFi...");
    display.println(ssid);
    display.display();

    unsigned long inicio = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - inicio < 15000) {
        Serial.print(".");
        delay(500);
    }
    Serial.println();

    wifi_conectado = (WiFi.status() == WL_CONNECTED);
    if (wifi_conectado) {
        Serial.print("[WIFI] Conectado! IP: ");
        Serial.println(WiFi.localIP());
    } else {
        Serial.printf("[WIFI] Fallo al conectar. Codigo estado: %d\n", WiFi.status());
    }
}
