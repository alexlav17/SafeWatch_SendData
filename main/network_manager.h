#ifndef NETWORK_MANAGER_H
#define NETWORK_MANAGER_H

#include <stdint.h>
#include <stdbool.h>

// =============================================================
// 🔧 CONFIGURATION RESEAU
// =============================================================
#define WIFI_SSID      "Galaxy S20 5G8987"
#define WIFI_PASS      ""
#define RASPBERRY_IP   "10.80.192.212"
#define UDP_PORT       3333
// =============================================================

/**
 * @brief Initialise le WiFi en mode station
 */
void network_init(void);

/**
 * @brief Attend la connexion WiFi
 * @param timeout_ms Timeout en millisecondes
 * @return true si connecté
 */
bool network_wait_connected(uint32_t timeout_ms);

/**
 * @brief Vérifie si le WiFi est connecté
 * @return true si connecté
 */
bool network_is_connected(void);

/**
 * @brief Envoie les données combinées en UDP avec Signal Quality Index
 * @param bpm Battements par minute
 * @param signal Signal ADC brut du capteur cardiaque (0-4095)
 * @param acc_x Accélération X (en g)
 * @param acc_y Accélération Y (en g)
 * @param acc_z Accélération Z (en g)
 * @param is_alert True si c'est un paquet d'alerte/anomalie
 * @param anomaly_type Type d'anomalie (0 si aucune)
 * @param anomaly_severity_str Sévérité ("NONE", "MODERATE", "CRITICAL")
 * @param signal_valid Signal de qualité suffisante (SQI)
 * @param bpm_valid BPM validé par le SQI
 * @param signal_quality Index de qualité 0-1
 * @param sqi_state État SQI (0=NO_FINGER, 1=STABILIZING, 2=TRACKING)
 */
void network_send_data(float bpm, int32_t signal, 
                      float acc_x, float acc_y, float acc_z, 
                      bool is_alert,
                      uint8_t anomaly_type,
                      const char* anomaly_severity_str,
                      bool signal_valid, bool bpm_valid, 
                      float signal_quality, uint8_t sqi_state);

#endif // NETWORK_MANAGER_H
