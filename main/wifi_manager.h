#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

// =============================================================
// 🔧 CONFIGURATION RESEAU (A modifier !)
// =============================================================
#define WIFI_SSID      "Redmi Note 11"
#define WIFI_PASS      "12345678"

// L'IP du Raspberry Pi (Garde le port :5000)
#define SERVER_URL     "http://192.168.161.212:5000/sensor-data" 
// =============================================================

void wifi_init_sta(void);
void send_data_to_server(float x, float y, float z);

#endif