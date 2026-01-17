/**
 * @file signal_quality.h
 * @brief Signal Quality Index (SQI) pour détection de présence doigt sur capteur cardiaque
 * 
 * Implémente une détection robuste de la qualité du signal avec :
 * - Métriques AC/DC ratio, variance, saturation
 * - Machine à états avec hystérésis
 * - Validation du BPM basée sur qualité du signal
 */

#ifndef SIGNAL_QUALITY_H
#define SIGNAL_QUALITY_H

#include <stdint.h>
#include <stdbool.h>

// ============================================================================
// CONFIGURATION
// ============================================================================

#define SQ_SAMPLE_RATE_HZ       100     // Fréquence d'échantillonnage ADC
#define SQ_WINDOW_SIZE_S        2       // Fenêtre d'analyse en secondes
#define SQ_WINDOW_SAMPLES       (SQ_SAMPLE_RATE_HZ * SQ_WINDOW_SIZE_S)

#define SQ_STABILIZATION_TIME_S 2       // Temps avant validation (secondes) - réduit pour signaux faibles
#define SQ_STABILIZATION_SAMPLES (SQ_SAMPLE_RATE_HZ * SQ_STABILIZATION_TIME_S)

// Limites plausibles BPM
#define SQ_BPM_MIN              40
#define SQ_BPM_MAX              180

// Seuils de saturation ADC (12-bit, 0-4095)
#define SQ_ADC_MIN_THRESHOLD    100     // Trop proche de 0
#define SQ_ADC_MAX_THRESHOLD    3995    // Trop proche de 4095
#define SQ_SATURATION_MAX_PCT   5.0f    // Max 5% d'échantillons saturés

// Constante EMA pour baseline (plus petit = plus lent)
// alpha = 1/N où N est la période en échantillons
// Pour baseline lente : ~2-3 secondes
#define SQ_BASELINE_ALPHA       0.005f  // ~200 échantillons (2s @ 100Hz)

// Seuils SQI avec hystérésis (ULTRA SENSIBLES pour signaux très faibles)
#define SQ_AC_DC_RATIO_HIGH     0.0050f  // Seuil pour détecter "doigt présent" (ultra réduit)
#define SQ_AC_DC_RATIO_LOW      0.0025f  // Seuil pour détecter "doigt absent"

#define SQ_VARIANCE_MIN_HIGH    10.0f   // Variance minimale (doigt présent) - ultra réduit
#define SQ_VARIANCE_MIN_LOW     5.0f    // Variance minimale (doigt absent)

#define SQ_VARIANCE_MAX         50000.0f // Variance maximale (trop de bruit)

// Régularité des battements (Coefficient of Variation des RR)
#define SQ_RR_CV_MAX            0.25f   // Max 25% de variation

// ============================================================================
// STRUCTURES
// ============================================================================

typedef enum {
    SQ_STATE_NO_FINGER,     // Pas de doigt détecté
    SQ_STATE_STABILIZING,   // Doigt détecté, en stabilisation
    SQ_STATE_TRACKING       // Signal stable, BPM valide
} sq_state_t;

typedef struct {
    float ac_dc_ratio;      // Ratio énergie AC / DC
    float variance;         // Variance du signal AC
    float saturation_pct;   // Pourcentage de saturation
    float rr_cv;            // Coefficient de variation RR (si battements dispo)
    bool is_valid;          // Signal de qualité suffisante
} sq_metrics_t;

typedef struct {
    // État interne
    sq_state_t state;
    uint32_t samples_in_state;  // Compteur d'échantillons dans l'état actuel
    
    // Baseline tracking (EMA lent)
    float baseline;
    bool baseline_initialized;
    
    // Buffers circulaires pour fenêtre glissante
    float ac_buffer[SQ_WINDOW_SAMPLES];
    uint16_t buffer_index;
    uint32_t samples_collected;
    
    // Métriques calculées
    sq_metrics_t metrics;
    
    // Tracking des battements (pour régularité)
    uint32_t last_beat_timestamp_ms;
    float rr_intervals[8];      // Derniers 8 intervalles RR (en ms)
    uint8_t rr_index;
    uint8_t rr_count;
    
    // Sortie
    bool signal_valid;
    bool bpm_valid;
    
} signal_quality_t;

// ============================================================================
// API PUBLIQUE
// ============================================================================

/**
 * @brief Initialise le module de qualité de signal
 * @param sq Pointeur vers la structure signal_quality_t
 */
void sq_init(signal_quality_t *sq);

/**
 * @brief Met à jour l'analyse avec un nouvel échantillon ADC
 * @param sq Pointeur vers la structure
 * @param adc_value Valeur ADC brute (0-4095)
 * @param timestamp_ms Timestamp actuel en millisecondes
 * @return true si le signal est valide pour le calcul BPM
 */
bool sq_update(signal_quality_t *sq, uint16_t adc_value, uint32_t timestamp_ms);

/**
 * @brief Notifie la détection d'un battement cardiaque
 * @param sq Pointeur vers la structure
 * @param timestamp_ms Timestamp du battement détecté
 * 
 * Utilisé pour calculer la régularité des intervalles RR
 */
void sq_notify_beat(signal_quality_t *sq, uint32_t timestamp_ms);

/**
 * @brief Valide si un BPM calculé est plausible
 * @param sq Pointeur vers la structure
 * @param bpm Valeur BPM à valider
 * @return true si le BPM est valide et peut être affiché
 */
bool sq_validate_bpm(signal_quality_t *sq, float bpm);

/**
 * @brief Obtient les métriques de qualité actuelles
 * @param sq Pointeur vers la structure
 * @return Structure contenant les métriques SQI
 */
sq_metrics_t sq_get_metrics(signal_quality_t *sq);

/**
 * @brief Obtient l'état actuel de la détection
 * @param sq Pointeur vers la structure
 * @return État actuel (NO_FINGER, STABILIZING, TRACKING)
 */
sq_state_t sq_get_state(signal_quality_t *sq);

/**
 * @brief Obtient le signal AC (centré, baseline retirée)
 * @param sq Pointeur vers la structure
 * @return Dernière valeur AC calculée
 */
float sq_get_ac_signal(signal_quality_t *sq);

#endif // SIGNAL_QUALITY_H
