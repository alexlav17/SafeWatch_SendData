#ifndef HEART_SENSOR_H
#define HEART_SENSOR_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// Structure pour les données cardiaques DFRobot
typedef struct {
    float bpm;              // Battements par minute (40-180 BPM valide)
    uint32_t signal;        // Valeur ADC brute (0-4095, 12 bits)
    bool finger_detected;   // Doigt détecté (signal > seuil)
    int32_t ir;             // Compatibilité (copie de signal)
    int32_t ppg;            // Signal PPG (photopléthysmographie) - copie de signal
    
    // Signal Quality Index (SQI)
    bool signal_valid;      // Signal de qualité suffisante pour BPM
    bool bpm_valid;         // BPM validé par le SQI
    float signal_quality;   // Index de qualité 0-1 (0=mauvais, 1=excellent)
    uint8_t sqi_state;      // État SQI: 0=NO_FINGER, 1=STABILIZING, 2=TRACKING
} HeartData_t;

/**
 * 🔍 CAPTEUR DFROBOT HEART RATE SENSOR
 * 
 * Type: Capteur optique PPG (photopléthysmographie) analogique
 * Interface: Signal analogique 0-3.3V sur ADC
 * 
 * Branchement:
 *   VDD    → 3.3V
 *   GND    → GND
 *   Signal → GPIO2 (ADC1_CH2)
 * 
 * Valeurs ADC (12 bits):
 *   - 0-200       : Pas de doigt
 *   - 200-500     : Doigt posé, signal faible
 *   - 500-2000    : ✅ Signal optimal (battements visibles)
 *   - 2000-3500   : Signal fort
 *   - > 3500      : ⚠️ Saturation possible
 * 
 * BPM (Battements par minute):
 *   - 0          : Pas de doigt ou signal insuffisant
 *   - 40-60      : Bradycardie (repos, sportif)
 *   - 60-100     : ✅ Normal au repos
 *   - 100-180    : Tachycardie (effort, stress)
 *   - Convergence: 3-5 secondes
 * 
 * 💡 CONSEIL UTILISATION:
 *   - Posez le doigt DÉLICATEMENT sur le capteur
 *   - Ne pas appuyer fort (réduit circulation sanguine)
 *   - Attendez 3-5s pour stabilisation du BPM
 *   - Restez immobile pendant la mesure
 */

/**
 * @brief Obtient le nom de l'état SQI pour affichage
 * @param state État SQI (0-2)
 * @return Chaîne de caractères représentant l'état
 */
const char* heart_sensor_get_state_name(uint8_t state);

/**
 * @brief Initialise le capteur DFRobot Heart Rate (ADC)
 * @return ESP_OK si succès
 */
esp_err_t heart_sensor_init(void);

/**
 * @brief Met à jour les données du capteur (appeler à ~100Hz)
 * @param data Pointeur vers la structure de données
 * @return true si nouvelles données disponibles
 */
bool heart_sensor_update(HeartData_t *data);

#endif // HEART_SENSOR_H
