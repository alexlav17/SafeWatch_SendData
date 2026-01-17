/**
 * @file signal_quality.c
 * @brief Implémentation du Signal Quality Index (SQI)
 */

#include "signal_quality.h"
#include <string.h>
#include <math.h>
#include <esp_log.h>

static const char *TAG = "SQI";

// ============================================================================
// FONCTIONS PRIVÉES
// ============================================================================

/**
 * @brief Calcule la moyenne d'un buffer
 */
static float calculate_mean(const float *buffer, uint16_t size) {
    float sum = 0.0f;
    for (uint16_t i = 0; i < size; i++) {
        sum += buffer[i];
    }
    return sum / size;
}

/**
 * @brief Calcule la variance d'un buffer
 */
static float calculate_variance(const float *buffer, uint16_t size) {
    float mean = calculate_mean(buffer, size);
    float sum_sq = 0.0f;
    for (uint16_t i = 0; i < size; i++) {
        float diff = buffer[i] - mean;
        sum_sq += diff * diff;
    }
    return sum_sq / size;
}

/**
 * @brief Calcule le ratio AC/DC (énergie pulsatile / baseline)
 */
static float calculate_ac_dc_ratio(signal_quality_t *sq) {
    uint16_t window = (sq->samples_collected < SQ_WINDOW_SAMPLES) 
                      ? sq->samples_collected : SQ_WINDOW_SAMPLES;
    
    if (window < 10) return 0.0f; // Pas assez de données
    
    // Énergie AC = variance du signal centré
    float variance = calculate_variance(sq->ac_buffer, window);
    float ac_energy = sqrtf(variance); // RMS
    
    // DC = baseline
    float dc = sq->baseline;
    
    if (dc < 10.0f) dc = 10.0f; // Éviter division par zéro
    
    return ac_energy / dc;
}

/**
 * @brief Calcule le taux de saturation ADC
 */
static float calculate_saturation(signal_quality_t *sq, uint16_t adc_value) {
    // Compte les échantillons saturés dans la fenêtre
    static uint16_t sat_count = 0;
    static uint16_t total_count = 0;
    
    // Reset périodique
    if (total_count >= SQ_WINDOW_SAMPLES) {
        sat_count = 0;
        total_count = 0;
    }
    
    if (adc_value < SQ_ADC_MIN_THRESHOLD || adc_value > SQ_ADC_MAX_THRESHOLD) {
        sat_count++;
    }
    total_count++;
    
    return (100.0f * sat_count) / total_count;
}

/**
 * @brief Calcule le coefficient de variation des intervalles RR
 * CV = std_dev / mean
 */
static float calculate_rr_cv(signal_quality_t *sq) {
    if (sq->rr_count < 3) return 1.0f; // Pas assez de données
    
    float mean = calculate_mean(sq->rr_intervals, sq->rr_count);
    float variance = calculate_variance(sq->rr_intervals, sq->rr_count);
    float std_dev = sqrtf(variance);
    
    if (mean < 1.0f) return 1.0f;
    
    return std_dev / mean;
}

/**
 * @brief Met à jour les métriques SQI
 */
static void update_metrics(signal_quality_t *sq, uint16_t adc_value) {
    uint16_t window = (sq->samples_collected < SQ_WINDOW_SAMPLES) 
                      ? sq->samples_collected : SQ_WINDOW_SAMPLES;
    
    if (window < 10) {
        sq->metrics.is_valid = false;
        return;
    }
    
    // Calcul des métriques
    sq->metrics.ac_dc_ratio = calculate_ac_dc_ratio(sq);
    sq->metrics.variance = calculate_variance(sq->ac_buffer, window);
    sq->metrics.saturation_pct = calculate_saturation(sq, adc_value);
    sq->metrics.rr_cv = calculate_rr_cv(sq);
    
    // Validation globale
    bool ac_ok = (sq->metrics.ac_dc_ratio >= SQ_AC_DC_RATIO_LOW);
    bool var_ok = (sq->metrics.variance >= SQ_VARIANCE_MIN_LOW && 
                   sq->metrics.variance <= SQ_VARIANCE_MAX);
    bool sat_ok = (sq->metrics.saturation_pct < SQ_SATURATION_MAX_PCT);
    bool rr_ok = (sq->rr_count < 3 || sq->metrics.rr_cv < SQ_RR_CV_MAX);
    
    sq->metrics.is_valid = ac_ok && var_ok && sat_ok && rr_ok;
}

/**
 * @brief Machine à états avec hystérésis
 */
static void update_state(signal_quality_t *sq) {
    sq->samples_in_state++;
    
    switch (sq->state) {
        case SQ_STATE_NO_FINGER:
            // Transition vers STABILIZING si métriques dépassent seuil HIGH
            if (sq->metrics.ac_dc_ratio >= SQ_AC_DC_RATIO_HIGH &&
                sq->metrics.variance >= SQ_VARIANCE_MIN_HIGH &&
                sq->metrics.saturation_pct < SQ_SATURATION_MAX_PCT) {
                
                ESP_LOGI(TAG, "Doigt détecté, stabilisation...");
                sq->state = SQ_STATE_STABILIZING;
                sq->samples_in_state = 0;
                sq->signal_valid = false;
                sq->bpm_valid = false;
            }
            break;
            
        case SQ_STATE_STABILIZING:
            // Retour à NO_FINGER si qualité chute en dessous de LOW
            if (sq->metrics.ac_dc_ratio < SQ_AC_DC_RATIO_LOW ||
                sq->metrics.variance < SQ_VARIANCE_MIN_LOW ||
                sq->metrics.saturation_pct >= SQ_SATURATION_MAX_PCT) {
                
                ESP_LOGI(TAG, "Signal perdu pendant stabilisation");
                sq->state = SQ_STATE_NO_FINGER;
                sq->samples_in_state = 0;
                sq->signal_valid = false;
                sq->bpm_valid = false;
                // Reset RR tracking
                sq->rr_count = 0;
                sq->rr_index = 0;
                break;
            }
            
            // Transition vers TRACKING après temps de stabilisation
            if (sq->samples_in_state >= SQ_STABILIZATION_SAMPLES) {
                ESP_LOGI(TAG, "Signal stable, tracking actif");
                sq->state = SQ_STATE_TRACKING;
                sq->samples_in_state = 0;
                sq->signal_valid = true;
                sq->bpm_valid = false; // Attend premier BPM valide
            }
            break;
            
        case SQ_STATE_TRACKING:
            // Retour à NO_FINGER si qualité devient invalide
            if (!sq->metrics.is_valid) {
                ESP_LOGI(TAG, "Signal perdu");
                sq->state = SQ_STATE_NO_FINGER;
                sq->samples_in_state = 0;
                sq->signal_valid = false;
                sq->bpm_valid = false;
                // Reset RR tracking
                sq->rr_count = 0;
                sq->rr_index = 0;
            }
            break;
    }
}

// ============================================================================
// API PUBLIQUE
// ============================================================================

void sq_init(signal_quality_t *sq) {
    memset(sq, 0, sizeof(signal_quality_t));
    sq->state = SQ_STATE_NO_FINGER;
    sq->baseline_initialized = false;
    sq->buffer_index = 0;
    sq->samples_collected = 0;
    sq->rr_index = 0;
    sq->rr_count = 0;
    sq->signal_valid = false;
    sq->bpm_valid = false;
    
    ESP_LOGI(TAG, "Signal Quality Index initialisé");
    ESP_LOGI(TAG, "Fenêtre: %d échantillons (%.1fs @ %dHz)", 
             SQ_WINDOW_SAMPLES, (float)SQ_WINDOW_SIZE_S, SQ_SAMPLE_RATE_HZ);
    ESP_LOGI(TAG, "Stabilisation: %.1fs", (float)SQ_STABILIZATION_TIME_S);
}

bool sq_update(signal_quality_t *sq, uint16_t adc_value, uint32_t timestamp_ms) {
    // 1) Initialisation baseline
    if (!sq->baseline_initialized) {
        sq->baseline = (float)adc_value;
        sq->baseline_initialized = true;
        return false;
    }
    
    // 2) Mise à jour baseline (EMA lente)
    sq->baseline = SQ_BASELINE_ALPHA * adc_value + 
                   (1.0f - SQ_BASELINE_ALPHA) * sq->baseline;
    
    // 3) Calcul signal AC (centré)
    float ac_signal = (float)adc_value - sq->baseline;
    
    // 4) Ajout au buffer circulaire
    sq->ac_buffer[sq->buffer_index] = ac_signal;
    sq->buffer_index = (sq->buffer_index + 1) % SQ_WINDOW_SAMPLES;
    sq->samples_collected++;
    
    // 5) Mise à jour des métriques (toutes les N échantillons pour optimiser)
    if (sq->samples_collected % 10 == 0) {
        update_metrics(sq, adc_value);
        update_state(sq);
    }
    
    return sq->signal_valid;
}

void sq_notify_beat(signal_quality_t *sq, uint32_t timestamp_ms) {
    // Calcul intervalle RR
    if (sq->last_beat_timestamp_ms > 0) {
        uint32_t rr_interval = timestamp_ms - sq->last_beat_timestamp_ms;
        
        // Validation plausibilité (40-180 BPM => 333-1500 ms)
        if (rr_interval >= 333 && rr_interval <= 1500) {
            sq->rr_intervals[sq->rr_index] = (float)rr_interval;
            sq->rr_index = (sq->rr_index + 1) % 8;
            
            if (sq->rr_count < 8) {
                sq->rr_count++;
            }
        }
    }
    
    sq->last_beat_timestamp_ms = timestamp_ms;
}

bool sq_validate_bpm(signal_quality_t *sq, float bpm) {
    // Validation #1: État
    if (sq->state != SQ_STATE_TRACKING) {
        return false;
    }
    
    // Validation #2: Plage plausible
    if (bpm < SQ_BPM_MIN || bpm > SQ_BPM_MAX) {
        ESP_LOGW(TAG, "BPM hors plage: %.1f", bpm);
        return false;
    }
    
    // Validation #3: Régularité RR
    if (sq->rr_count >= 3 && sq->metrics.rr_cv > SQ_RR_CV_MAX) {
        ESP_LOGW(TAG, "Intervalles RR trop irréguliers (CV=%.2f)", sq->metrics.rr_cv);
        return false;
    }
    
    // Validation #4: Métriques globales
    if (!sq->metrics.is_valid) {
        ESP_LOGW(TAG, "Métriques SQI invalides");
        return false;
    }
    
    sq->bpm_valid = true;
    return true;
}

sq_metrics_t sq_get_metrics(signal_quality_t *sq) {
    return sq->metrics;
}

sq_state_t sq_get_state(signal_quality_t *sq) {
    return sq->state;
}

float sq_get_ac_signal(signal_quality_t *sq) {
    // Retourne le dernier échantillon AC
    uint16_t idx = (sq->buffer_index == 0) ? (SQ_WINDOW_SAMPLES - 1) : (sq->buffer_index - 1);
    return sq->ac_buffer[idx];
}
