#ifndef ANOMALY_DETECTOR_H
#define ANOMALY_DETECTOR_H

#include <stdint.h>
#include <stdbool.h>

// =============================================================
// 🚨 SEUILS DE DÉTECTION D'ANOMALIES
// =============================================================

// Fréquence cardiaque (BPM)
#define BPM_MIN_NORMAL      45      // En dessous = bradycardie
#define BPM_MAX_NORMAL      120     // Au dessus = tachycardie au repos
#define BPM_CRITICAL_LOW    35      // Critique bas
#define BPM_CRITICAL_HIGH   150     // Critique haut

// Accéléromètre (en g)
#define FALL_THRESHOLD           2.5f    // Chute détectée si > 2.5g (réduit fausses alertes)
#define IMMOBILITY_THRESHOLD     0.15f   // Seuil d'immobilité (magnitude proche de 1g)
#define MICRO_MOVEMENT_MIN       0.05f   // Seuil min pour micro-mouvement (convulsion)
#define MICRO_MOVEMENT_MAX       0.3f    // Seuil max pour micro-mouvement (convulsion)
#define SUDDEN_MOVEMENT_THRESHOLD 0.6f   // Mouvement brusque (se relever, chute multiple)
#define POST_FALL_MONITOR_MS     5000    // Durée de surveillance après chute (5s)

// Buzzer et bouton
#define BUZZER_GPIO         GPIO_NUM_15     // GPIO pour le buzzer
#define BUTTON_GPIO         GPIO_NUM_9      // Bouton BOOT de l'ESP32-C6
#define ALERT_DELAY_MS      5000            // Délai avant envoi alerte (5 secondes)
#define BUZZER_BEEP_DURATION_MS  200        // Durée d'un bip
#define BUZZER_BEEP_INTERVAL_MS  200        // Intervalle entre bips
#define BUZZER_BEEP_COUNT        5          // Nombre de bips

// Stabilisation BPM
#define BPM_STABILIZATION_TIME_MS  5000   // Attendre 5s après BPM>0 avant détection

// Numéro de téléphone d'urgence
#define EMERGENCY_PHONE     "+33659826430"  // Format international

// Niveaux de sévérité
typedef enum {
    SEVERITY_NONE = 0,
    SEVERITY_MODERATE,      // Anomalie modérée (difficulté à se relever)
    SEVERITY_CRITICAL       // Anomalie grave (chute critique, convulsion, BPM critique)
} anomaly_severity_t;

// Types d'anomalies
typedef enum {
    ANOMALY_NONE = 0,
    ANOMALY_BPM_LOW,                // BPM trop bas (bradycardie)
    ANOMALY_BPM_CRITICAL_LOW,       // BPM critique bas
    ANOMALY_FALL_DETECTED,          // Chute détectée (>1.8g)
    ANOMALY_FALL_CRITICAL,          // Chute grave : chute + immobilité 5s
    ANOMALY_CONVULSION,             // Convulsion : chute + micro-mouvements 5s
    ANOMALY_DIFFICULTY_STANDING,    // Difficulté à se relever : mouvements brusques répétés
    ANOMALY_BPM_CRITICAL_HIGH       // BPM critique haut (>150 BPM seul)
} anomaly_type_t;

// Structure d'anomalie
typedef struct {
    anomaly_type_t type;
    anomaly_severity_t severity;  // Niveau de sévérité
    float bpm;
    float acc_magnitude;  // Magnitude de l'accélération
    float acc_x;
    float acc_y;
    float acc_z;
    int64_t timestamp;    // Timestamp en microsecondes
    bool critical;        // Anomalie critique (deprecated, utiliser severity)
} anomaly_data_t;

/**
 * @brief Initialise le système de détection d'anomalies
 */
void anomaly_detector_init(void);

/**
 * @brief Démarre la tâche de surveillance des anomalies
 * Doit être appelée après anomaly_detector_init()
 */
void anomaly_detector_start_task(void);

/**
 * @brief Signale une anomalie détectée (démarre timer + buzzer)
 * @param type Type d'anomalie
 * @param data Données de l'anomalie
 */
void anomaly_signal(anomaly_type_t type, anomaly_data_t *data);

/**
 * @brief Vérifie si une alerte est en cours
 * @return true si une alerte est active
 */
bool anomaly_is_alert_active(void);

/**
 * @brief Récupère l'anomalie en cours (si alerte active)
 * @param out_type Pointeur pour stocker le type d'anomalie
 * @param out_severity Pointeur pour stocker la sévérité
 * @return true si une anomalie est en cours
 */
bool anomaly_get_current(anomaly_type_t *out_type, anomaly_severity_t *out_severity);

/**
 * @brief Met à jour l'état de stabilisation du BPM
 * @param bpm Battements par minute actuels
 * Doit être appelée à chaque lecture BPM (10Hz)
 */
void anomaly_update_bpm_state(float bpm);

/**
 * @brief Vérifie si la détection d'anomalies cardiaques est autorisée
 * @return true si BPM stabilisé (30s après BPM>0)
 */
bool anomaly_can_detect_cardiac(void);

/**
 * @brief Détecte les anomalies combinées (BPM + accélération)
 * @param bpm Battements par minute
 * @param finger_detected Doigt détecté sur le capteur
 * @param acc_x Accélération X (en g)
 * @param acc_y Accélération Y (en g)
 * @param acc_z Accélération Z (en g)
 * @return Type d'anomalie détectée (ANOMALY_NONE si aucune)
 */
anomaly_type_t anomaly_detect_combined(float bpm, bool finger_detected, float acc_x, float acc_y, float acc_z);

/**
 * @brief Détecte les anomalies d'accélération (chute, mouvement brusque)
 * @param acc_x Accélération X (en g)
 * @param acc_y Accélération Y (en g)
 * @param acc_z Accélération Z (en g)
 * @return Type d'anomalie détectée (ANOMALY_NONE si aucune)
 */
anomaly_type_t anomaly_detect_movement(float acc_x, float acc_y, float acc_z);

/**
 * @brief Déclenche l'alerte sonore (buzzer)
 * @param type Type d'anomalie
 */
void anomaly_trigger_buzzer(anomaly_type_t type);

/**
 * @brief Obtient le nom de l'anomalie pour le serveur
 * @param type Type d'anomalie
 * @return Nom court de l'anomalie (ex: "FALL_CRITICAL", "CONVULSION")
 */
const char* anomaly_get_name(anomaly_type_t type);

/**
 * @brief Obtient le niveau de sévérité d'une anomalie
 * @param type Type d'anomalie
 * @return SEVERITY_CRITICAL pour anomalies graves, SEVERITY_MODERATE pour modérées
 */
anomaly_severity_t anomaly_get_severity(anomaly_type_t type);

/**
 * @brief Obtient le nom de la sévérité pour le serveur
 * @param severity Sévérité
 * @return "NONE", "MODERATE" ou "CRITICAL"
 */
const char* anomaly_get_severity_name(anomaly_severity_t severity);

/**
 * @brief Obtient la description textuelle d'une anomalie
 * @param type Type d'anomalie
 * @return Chaîne de caractères décrivant l'anomalie
 */
const char* anomaly_get_description(anomaly_type_t type);

/**
 * @brief Vérifie si une anomalie est critique
 * @param type Type d'anomalie
 * @return true si critique
 */
bool anomaly_is_critical(anomaly_type_t type);

#endif // ANOMALY_DETECTOR_H
