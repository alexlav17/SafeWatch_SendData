#include "heart_sensor.h"
#include "signal_quality.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>

static const char *TAG = "DFROBOT_HEART";

// Configuration ADC pour DFRobot Heart Rate Sensor (MODE ANALOGIQUE)
#define HEART_ADC_UNIT          ADC_UNIT_1
#define HEART_ADC_CHANNEL       ADC_CHANNEL_3  // GPIO3 (équivalent A1 Arduino)
#define HEART_ADC_ATTEN         ADC_ATTEN_DB_12  // 0-3.3V (retour config max)
#define HEART_ADC_BITWIDTH      ADC_BITWIDTH_12  // 12 bits = 0-4095

// Seuils de détection (ajustés pour 3.3V)
#define FINGER_DETECT_THRESHOLD 800    // Signal > 800 = doigt présent (compromis bruit/signal)
#define MIN_AMPLITUDE           2      // Amplitude minimale entre creux et pic (plus sensible)
#define REFRACTORY_PERIOD_MS    500    // Période réfractaire : temps min entre 2 battements (500ms = 120 BPM max)
#define MIN_BPM                 50     // BPM minimum valide
#define MAX_BPM                 120    // BPM maximum valide (repos normal élargi)

// Variables globales ADC
static adc_oneshot_unit_handle_t adc_handle = NULL;
static adc_cali_handle_t adc_cali_handle = NULL;
static bool adc_calibrated = false;

// Variables pour détection BPM (algorithme DFRobot)
static float bpm_current = 0;
static float bpm_last_valid = 0;  // Dernière valeur BPM valide (pour éviter BPM=0)

// Filtre passe-bas pour lisser le signal ADC
#define FILTER_ALPHA 0.4f  // Coefficient de lissage (plus réactif pour meilleure détection)
static float filtered_signal = 0;

// Buffer circulaire pour l'algorithme DFRobot (100 échantillons)
#define SAMPLE_NUMBER 100
static uint16_t sample_buffer[SAMPLE_NUMBER] = {0};
static uint8_t sample_index = 0;

// Buffer pour les 10 derniers intervalles RR (calcul BPM instantané)
static uint32_t interval_buffer[10] = {0};
static uint8_t interval_index = 0;
static uint8_t interval_count = 0;

// Variables pour détection DFRobot
static uint8_t value_flag = 0;  // 0=descente, 1=montée
static uint32_t last_beat_millis = 0;

// Plage valide pour détection (très large pour démarrage rapide)
#define ADC_MIN_VALID 2000
#define ADC_MAX_VALID 4000

// Stabilisation : 2 secondes pour démarrage rapide
#define STABILIZATION_TIME_MS 2000
static uint32_t time_in_valid_range = 0;
static bool in_valid_range_previous = false;

// Instance Signal Quality Index
static signal_quality_t g_sqi;

// Initialisation calibration ADC
static bool adc_calibration_init(void) {
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_config = {
        .unit_id = HEART_ADC_UNIT,
        .atten = HEART_ADC_ATTEN,
        .bitwidth = HEART_ADC_BITWIDTH,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_config, &adc_cali_handle) == ESP_OK) {
        adc_calibrated = true;
        ESP_LOGI(TAG, "✓ Calibration ADC activée (curve fitting)");
        return true;
    }
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    adc_cali_line_fitting_config_t cali_config = {
        .unit_id = HEART_ADC_UNIT,
        .atten = HEART_ADC_ATTEN,
        .bitwidth = HEART_ADC_BITWIDTH,
    };
    if (adc_cali_create_scheme_line_fitting(&cali_config, &adc_cali_handle) == ESP_OK) {
        adc_calibrated = true;
        ESP_LOGI(TAG, "✓ Calibration ADC activée (line fitting)");
        return true;
    }
#endif
    ESP_LOGW(TAG, "⚠️ Calibration ADC non disponible, valeurs brutes utilisées");
    return false;
}

esp_err_t heart_sensor_init(void) {
    ESP_LOGI(TAG, "=== Initialisation DFRobot Heart Rate Sensor (SEN0203) ===");
    ESP_LOGI(TAG, "📌 Branchement MODE ANALOGIQUE:");
    ESP_LOGI(TAG, "   VDD    → 3.3V");
    ESP_LOGI(TAG, "   GND    → GND");
    ESP_LOGI(TAG, "   Signal → GPIO2 (ADC1_CH2)");
    ESP_LOGW(TAG, "⚠️ IMPORTANT: Mettre le switch du capteur sur 'A' (ANALOG MODE)");
    
    // Configuration ADC oneshot
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = HEART_ADC_UNIT,
    };
    
    esp_err_t ret = adc_oneshot_new_unit(&init_config, &adc_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "❌ Erreur init ADC unit: %s", esp_err_to_name(ret));
        return ret;
    }
    
    // Configuration du canal ADC
    adc_oneshot_chan_cfg_t chan_config = {
        .atten = HEART_ADC_ATTEN,
        .bitwidth = HEART_ADC_BITWIDTH,
    };
    
    ret = adc_oneshot_config_channel(adc_handle, HEART_ADC_CHANNEL, &chan_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "❌ Erreur config canal ADC: %s", esp_err_to_name(ret));
        adc_oneshot_del_unit(adc_handle);
        return ret;
    }
    
    // Calibration ADC (optionnelle)
    adc_calibration_init();
    
    // Test lecture ADC
    int raw_value = 0;
    ret = adc_oneshot_read(adc_handle, HEART_ADC_CHANNEL, &raw_value);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "❌ Erreur test lecture ADC: %s", esp_err_to_name(ret));
        return ret;
    }
    
    ESP_LOGI(TAG, "✓ ADC initialisé - Valeur test: %d (0-4095)", raw_value);
    
    if (raw_value < 10) {
        ESP_LOGE(TAG, "❌ Signal quasi-nul (%d) - Problème détecté:", raw_value);
        ESP_LOGE(TAG, "   1. VDD connecté à 3.3V ?");
        ESP_LOGE(TAG, "   2. Signal connecté à GPIO2 ?");
        ESP_LOGE(TAG, "   3. Switch du capteur sur 'A' (ANALOG) ?");
        ESP_LOGE(TAG, "   4. GND connecté ?");
    } else if (raw_value > 50) {
        ESP_LOGI(TAG, "✓ Signal détecté (%d) - Capteur opérationnel", raw_value);
    }
    
    // Initialisation SQI
    sq_init(&g_sqi);
    ESP_LOGI(TAG, "✅ Signal Quality Index initialisé");
    
    ESP_LOGI(TAG, "✅ DFRobot Heart Rate Sensor prêt (Mode Analogique)");
    return ESP_OK;
}

bool heart_sensor_update(HeartData_t *data) {
    if (!adc_handle || !data) {
        return false;
    }
    
    // Lecture ADC
    int raw_value = 0;
    esp_err_t ret = adc_oneshot_read(adc_handle, HEART_ADC_CHANNEL, &raw_value);
    if (ret != ESP_OK) {
        return false;
    }
    
    uint32_t timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000);
    
    // Filtre passe-bas pour lisser le signal (réduit les pics parasites)
    if (filtered_signal == 0) {
        filtered_signal = raw_value;  // Initialisation
    } else {
        filtered_signal = FILTER_ALPHA * raw_value + (1.0f - FILTER_ALPHA) * filtered_signal;
    }
    uint16_t smoothed_value = (uint16_t)filtered_signal;
    
    // Mise à jour SQI avec signal lissé
    sq_update(&g_sqi, smoothed_value, timestamp_ms);
    
    // === ALGORITHME DFROBOT ===
    
    // 1. Ajout au buffer circulaire (utiliser signal lissé)
    sample_buffer[sample_index] = smoothed_value;
    sample_index++;
    if (sample_index >= SAMPLE_NUMBER) {
        sample_index = 0;
    }
    
    // 2. Détection plage valide (3700-3800) - utiliser signal lissé
    bool in_valid_range = (smoothed_value >= ADC_MIN_VALID && smoothed_value <= ADC_MAX_VALID);
    
    // Mise à jour temps dans plage valide
    if (in_valid_range) {
        if (!in_valid_range_previous) {
            // Entrée dans la plage
            time_in_valid_range = timestamp_ms;
            ESP_LOGI(TAG, "🟢 Signal dans plage valide (3700-3800) - Stabilisation...");
        }
    } else {
        // Sortie de la plage - reset
        if (in_valid_range_previous) {
            ESP_LOGI(TAG, "🔴 Signal hors plage - Reset");
        }
        time_in_valid_range = 0;
        bpm_current = 0;
        bpm_last_valid = 0;  // Reset aussi la dernière valeur
        interval_count = 0;
        last_beat_millis = 0;
    }
    in_valid_range_previous = in_valid_range;
    
    // Calculer temps écoulé dans la plage
    uint32_t time_stable_ms = in_valid_range ? (timestamp_ms - time_in_valid_range) : 0;
    bool is_stabilized = (time_stable_ms >= STABILIZATION_TIME_MS);
    
    if (in_valid_range && time_stable_ms > 0 && time_stable_ms % 2000 == 0) {
        ESP_LOGI(TAG, "⏱️  Stabilisation: %.1f/10.0 s", time_stable_ms / 1000.0f);
    }
    
    if (!is_stabilized && time_stable_ms >= STABILIZATION_TIME_MS) {
        ESP_LOGI(TAG, "✅ Signal stabilisé (2s) ! Calcul BPM actif");
    }
    
    // 3. Détection doigt simple
    bool finger_detected = (raw_value > FINGER_DETECT_THRESHOLD);
    
    if (!finger_detected) {
        // Reset si pas de doigt
        bpm_current = 0;
        interval_count = 0;
        last_beat_millis = 0;
        
        data->signal = raw_value;
        data->ir = raw_value;
        data->ppg = smoothed_value;
        data->finger_detected = false;
        data->bpm = 0;
        data->signal_valid = false;
        data->bpm_valid = false;
        data->signal_quality = 0.0f;
        data->sqi_state = 0;
        return true;
    }
    
    // 3. Détection de creux (minNumber) - 3 valeurs consécutives qui diminuent (plus sensible)
    bool is_decreasing = true;
    uint16_t min_value = 65535;
    for (int i = 0; i < 3; i++) {
        uint8_t idx1 = (sample_index >= i + 1) ? (sample_index - i - 1) : (SAMPLE_NUMBER + sample_index - i - 1);
        uint8_t idx2 = (sample_index >= i + 2) ? (sample_index - i - 2) : (SAMPLE_NUMBER + sample_index - i - 2);
        if (sample_buffer[idx1] < min_value) min_value = sample_buffer[idx1];
        if (sample_buffer[idx1] < sample_buffer[idx2]) {
            is_decreasing = false;
            break;
        }
    }
    if (is_decreasing && value_flag == 1) {
        value_flag = 0;  // Descente détectée après un pic
    }
    
    // 4. Détection de pic (maxNumber) - 3 valeurs consécutives qui augmentent (plus sensible)
    bool is_increasing = true;
    uint16_t max_value = 0;
    for (int i = 0; i < 3; i++) {
        uint8_t idx1 = (sample_index >= i + 1) ? (sample_index - i - 1) : (SAMPLE_NUMBER + sample_index - i - 1);
        uint8_t idx2 = (sample_index >= i + 2) ? (sample_index - i - 2) : (SAMPLE_NUMBER + sample_index - i - 2);
        if (sample_buffer[idx1] > max_value) max_value = sample_buffer[idx1];
        if (sample_buffer[idx1] <= sample_buffer[idx2]) {
            is_increasing = false;
            break;
        }
    }
    
    // 5. Si pic détecté + amplitude suffisante + période réfractaire (pas besoin d'attendre stabilisation)
    if (is_increasing && value_flag == 0) {
        // Vérifier amplitude minimale entre creux et pic
        uint16_t amplitude = (max_value > min_value) ? (max_value - min_value) : 0;
        
        uint32_t now_ms = timestamp_ms;
        uint32_t time_since_last_beat = (last_beat_millis > 0) ? (now_ms - last_beat_millis) : 999999;
        
        // Valider: amplitude suffisante ET période réfractaire respectée
        if (amplitude >= MIN_AMPLITUDE && time_since_last_beat >= REFRACTORY_PERIOD_MS) {
            value_flag = 1;  // Montée détectée
        
            if (last_beat_millis > 0) {
                uint32_t interval_ms = now_ms - last_beat_millis;
                
                // Validation intervalle (500-1200ms = 50-120 BPM)
                if (interval_ms >= 500 && interval_ms <= 1200) {
                    // Stocker dans buffer circulaire
                    interval_buffer[interval_index] = interval_ms;
                    interval_index = (interval_index + 1) % 10;
                    if (interval_count < 10) interval_count++;
                    
                    // Calcul BPM instantané (moyenne des derniers intervalles)
                if (interval_count >= 3) {  // Min 3 intervalles pour stabilité
                        uint32_t sum = 0;
                        for (int i = 0; i < interval_count; i++) {
                            sum += interval_buffer[i];
                        }
                        uint32_t avg_interval = sum / interval_count;
                        bpm_current = 60000.0f / avg_interval;
                        
                        // Sauvegarder dernière valeur valide
                        if (bpm_current >= MIN_BPM && bpm_current <= MAX_BPM) {
                            bpm_last_valid = bpm_current;
                        }
                        
                        ESP_LOGI(TAG, "💓 BPM=%.1f (intervalle: %lu ms, nb: %d, amp: %u)", 
                                 bpm_current, (unsigned long)avg_interval, interval_count, amplitude);
                    }
                }
            }
            
            last_beat_millis = now_ms;
        }
    }
    
    // Remplir les données de sortie
    data->signal = smoothed_value;  // Utiliser signal lissé
    data->ir = smoothed_value;
    data->ppg = smoothed_value;  // Signal PPG lissé
    data->finger_detected = finger_detected;
    // Utiliser dernière valeur valide si BPM=0 et qu'on est dans la plage valide
    data->bpm = (bpm_current > 0) ? bpm_current : (is_stabilized && in_valid_range ? bpm_last_valid : 0);
    
    // Validation BPM (actif dès 2s de stabilisation)
    float stabilization_time = time_stable_ms / 1000.0f;
    bool bpm_valid = (bpm_current > 0 && in_valid_range && stabilization_time >= 2.0f);
    
    data->signal_valid = in_valid_range && (stabilization_time >= 2.0f);
    data->bpm_valid = bpm_valid;
    data->signal_quality = in_valid_range ? 1.0f : 0.0f;
    data->sqi_state = in_valid_range ? (stabilization_time >= 2.0f ? 2 : 1) : 0;  // 0=NO_FINGER, 1=STABILIZING, 2=TRACKING
    
    return true;
}

const char* heart_sensor_get_state_name(uint8_t state) {
    switch (state) {
        case 0: return "NO_FINGER";
        case 1: return "STABILIZING";
        case 2: return "TRACKING";
        default: return "UNKNOWN";
    }
}

