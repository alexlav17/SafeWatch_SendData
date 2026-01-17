#include "anomaly_detector.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <math.h>
#include <string.h>

static const char *TAG = "ANOMALY";

// États de l'alerte
static volatile bool alert_active = false;
static volatile bool alert_cancelled = false;
static volatile bool sms_sent = false;
static anomaly_data_t current_anomaly;
static QueueHandle_t anomaly_queue = NULL;

// Timer pour le buzzer
static esp_timer_handle_t buzzer_timer = NULL;
static volatile bool buzzer_state = false;

// Stabilisation BPM
static volatile bool bpm_was_zero = true;      // Initialement considéré comme 0
static volatile int64_t bpm_stabilization_start = 0;  // Timestamp début stabilisation
static volatile bool bpm_stabilized = false;   // BPM stabilisé après 30s

// Callback pour le timer du buzzer (bip toutes les 200ms)
static void buzzer_timer_callback(void* arg) {
    if (alert_active && !alert_cancelled) {
        buzzer_state = !buzzer_state;
        gpio_set_level(BUZZER_GPIO, buzzer_state ? 1 : 0);
    }
}

// Interruption bouton
static void IRAM_ATTR button_isr_handler(void* arg) {
    if (alert_active) {
        alert_cancelled = true;
    }
}

void anomaly_detector_init(void) {
    ESP_LOGI(TAG, "=== Init système de détection d'anomalies ===");
    
    // Configuration GPIO buzzer
    gpio_config_t buzzer_conf = {
        .pin_bit_mask = (1ULL << BUZZER_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&buzzer_conf);
    gpio_set_level(BUZZER_GPIO, 0);
    
    // Configuration GPIO bouton (BOOT button = GPIO9)
    gpio_config_t button_conf = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,  // Appui = falling edge
    };
    gpio_config(&button_conf);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_GPIO, button_isr_handler, NULL);
    
    // Création de la queue pour les anomalies
    anomaly_queue = xQueueCreate(5, sizeof(anomaly_data_t));
    
    // Timer pour le buzzer (bip toutes les 400ms = 200ms ON + 200ms OFF)
    const esp_timer_create_args_t buzzer_timer_args = {
        .callback = &buzzer_timer_callback,
        .name = "buzzer_timer"
    };
    esp_timer_create(&buzzer_timer_args, &buzzer_timer);
    
    ESP_LOGI(TAG, "✓ Buzzer sur GPIO%d", BUZZER_GPIO);
    ESP_LOGI(TAG, "✓ Bouton d'annulation sur GPIO%d", BUTTON_GPIO);
    ESP_LOGI(TAG, "✓ Numéro urgence: %s", EMERGENCY_PHONE);
    ESP_LOGI(TAG, "✓ Délai alerte: %d secondes", ALERT_DELAY_MS / 1000);
}

void anomaly_update_bpm_state(float bpm) {
    int64_t now = esp_timer_get_time();  // Microsecondes
    
    if (bpm == 0.0f) {
        // BPM à 0 : reset de l'état de stabilisation
        if (!bpm_was_zero) {
            ESP_LOGI(TAG, "📊 BPM=0 : Reset stabilisation");
            bpm_was_zero = true;
            bpm_stabilized = false;
        }
    } else {
        // BPM non-0
        if (bpm_was_zero) {
            // Transition 0 → non-0 : démarrer période de stabilisation
            ESP_LOGI(TAG, "📊 BPM détecté (%.1f) : Début stabilisation (5s)", bpm);
            bpm_was_zero = false;
            bpm_stabilization_start = now;
            bpm_stabilized = false;
        } else {
            // BPM toujours non-0 : vérifier si 5s écoulées
            if (!bpm_stabilized) {
                int64_t elapsed_ms = (now - bpm_stabilization_start) / 1000;
                if (elapsed_ms >= BPM_STABILIZATION_TIME_MS) {
                    ESP_LOGI(TAG, "✓ BPM stabilisé : Détection d'anomalies activée");
                    bpm_stabilized = true;
                }
            }
        }
    }
}

bool anomaly_can_detect_cardiac(void) {
    return bpm_stabilized;
}

// Variables pour surveillance post-chute
static bool monitoring_post_fall = false;
static int64_t fall_timestamp = 0;
static float post_fall_movements[100];  // Buffer pour stocker variations pendant 5s (20Hz * 5s)
static uint8_t movement_count = 0;

anomaly_type_t anomaly_detect_combined(float bpm, bool finger_detected, float acc_x, float acc_y, float acc_z) {
    // Calcul magnitude
    float acc_magnitude = sqrtf(acc_x * acc_x + acc_y * acc_y + acc_z * acc_z);
    
    // Calcul variation par rapport à 1g (repos)
    float variation = fabsf(acc_magnitude - 1.0f);
    
    int64_t now = esp_timer_get_time();
    
    // === DÉTECTION CHUTE INITIALE (priorité maximale) ===
    if (acc_magnitude > FALL_THRESHOLD && !monitoring_post_fall) {
        ESP_LOGE(TAG, "🚨 CHUTE DÉTECTÉE! Magnitude=%.2fg (seuil: %.1fg)", 
                 acc_magnitude, FALL_THRESHOLD);
        
        // Démarrer surveillance post-chute
        monitoring_post_fall = true;
        fall_timestamp = now;
        movement_count = 0;
        
        ESP_LOGI(TAG, "🔍 Surveillance post-chute active (5s)...");
        return ANOMALY_FALL_DETECTED;
    }
    
    // === SURVEILLANCE POST-CHUTE (pendant 5 secondes) ===
    if (monitoring_post_fall) {
        int64_t elapsed_ms = (now - fall_timestamp) / 1000;
        
        // Enregistrer variations de mouvement
        if (movement_count < 100) {
            post_fall_movements[movement_count++] = variation;
        }
        
        // Après 5 secondes : analyser le comportement
        if (elapsed_ms >= POST_FALL_MONITOR_MS) {
            monitoring_post_fall = false;
            
            // Analyser les mouvements enregistrés
            uint16_t immobile_count = 0;
            uint16_t micro_movement_count = 0;
            uint16_t sudden_movement_count = 0;
            
            for (int i = 0; i < movement_count; i++) {
                if (post_fall_movements[i] < IMMOBILITY_THRESHOLD) {
                    immobile_count++;
                } else if (post_fall_movements[i] >= MICRO_MOVEMENT_MIN && 
                          post_fall_movements[i] <= MICRO_MOVEMENT_MAX) {
                    micro_movement_count++;
                } else if (post_fall_movements[i] >= SUDDEN_MOVEMENT_THRESHOLD) {
                    sudden_movement_count++;
                }
            }
            
            float immobile_ratio = (float)immobile_count / movement_count;
            float micro_ratio = (float)micro_movement_count / movement_count;
            float sudden_ratio = (float)sudden_movement_count / movement_count;
            
            ESP_LOGI(TAG, "📊 Analyse post-chute: Immobile=%.0f%% Micro=%.0f%% Brusque=%.0f%%", 
                     immobile_ratio * 100, micro_ratio * 100, sudden_ratio * 100);
            
            // CHUTE GRAVE : >80% d'immobilité
            if (immobile_ratio > 0.8f) {
                ESP_LOGE(TAG, "🚨🚨🚨 ANOMALIE GRAVE: CHUTE CRITIQUE (immobilité)!");
                return ANOMALY_FALL_CRITICAL;
            }
            
            // CONVULSION : >60% de micro-mouvements
            if (micro_ratio > 0.6f) {
                ESP_LOGE(TAG, "🚨🚨🚨 ANOMALIE GRAVE: CONVULSION détectée!");
                return ANOMALY_CONVULSION;
            }
            
            // DIFFICULTÉ À SE RELEVER : >40% de mouvements brusques (chutes multiples, difficultés)
            if (sudden_ratio > 0.4f) {
                ESP_LOGW(TAG, "⚠️ ANOMALIE MODÉRÉE: Difficulté à se relever (mouvements brusques répétés)");
                return ANOMALY_DIFFICULTY_STANDING;
            }
            
            // Sinon : personne s'est relevée normalement
            ESP_LOGI(TAG, "✅ Personne s'est relevée normalement après chute");;
        }
        
        // Pendant surveillance, pas d'autres anomalies
        return ANOMALY_NONE;
    }
    
    // === ANOMALIES CARDIAQUES (seulement si BPM stabilisé) ===
    if (finger_detected && bpm > 0.0f && bpm_stabilized) {
        // BRADYCARDIE CRITIQUE
        if (bpm < BPM_CRITICAL_LOW) {
            ESP_LOGW(TAG, "🚨 CRITIQUE: Bradycardie sévère (BPM=%.1f < %d)", bpm, BPM_CRITICAL_LOW);
            return ANOMALY_BPM_CRITICAL_LOW;
        }
        
        // BRADYCARDIE
        if (bpm < BPM_MIN_NORMAL) {
            ESP_LOGW(TAG, "⚠️  ANOMALIE: Bradycardie (BPM=%.1f < %d)", bpm, BPM_MIN_NORMAL);
            return ANOMALY_BPM_LOW;
        }
        
        // TACHYCARDIE CRITIQUE
        if (bpm > BPM_CRITICAL_HIGH) {
            ESP_LOGE(TAG, "🚨 CRITIQUE: Tachycardie sévère (BPM=%.1f > %d)", bpm, BPM_CRITICAL_HIGH);
            return ANOMALY_BPM_CRITICAL_HIGH;
        }
    }
    
    return ANOMALY_NONE;
}

void anomaly_trigger_buzzer(anomaly_type_t type) {
    if (type == ANOMALY_NONE) {
        return;
    }
    
    ESP_LOGI(TAG, "🔊 Déclenchement buzzer: %s", anomaly_get_description(type));
    
    // 5 bips de 200ms avec 200ms de pause entre chaque
    for (int i = 0; i < BUZZER_BEEP_COUNT; i++) {
        gpio_set_level(BUZZER_GPIO, 1);  // Buzzer ON
        vTaskDelay(pdMS_TO_TICKS(BUZZER_BEEP_DURATION_MS));
        
        gpio_set_level(BUZZER_GPIO, 0);  // Buzzer OFF
        
        // Pause entre les bips (sauf après le dernier)
        if (i < BUZZER_BEEP_COUNT - 1) {
            vTaskDelay(pdMS_TO_TICKS(800));  // 800ms de pause (total 1s par bip)
        }
    }
}

const char* anomaly_get_name(anomaly_type_t type) {
    switch (type) {
        case ANOMALY_BPM_LOW:
            return "BPM_LOW";
        case ANOMALY_BPM_CRITICAL_LOW:
            return "BPM_CRITICAL_LOW";
        case ANOMALY_BPM_CRITICAL_HIGH:
            return "BPM_CRITICAL_HIGH";
        case ANOMALY_FALL_DETECTED:
            return "FALL_DETECTED";
        case ANOMALY_FALL_CRITICAL:
            return "FALL_CRITICAL";
        case ANOMALY_CONVULSION:
            return "CONVULSION";
        case ANOMALY_DIFFICULTY_STANDING:
            return "DIFFICULTY_STANDING";
        default:
            return "NONE";
    }
}

const char* anomaly_get_severity_name(anomaly_severity_t severity) {
    switch (severity) {
        case SEVERITY_MODERATE:
            return "MODERATE";
        case SEVERITY_CRITICAL:
            return "CRITICAL";
        default:
            return "NONE";
    }
}

anomaly_severity_t anomaly_get_severity(anomaly_type_t type) {
    switch (type) {
        // ANOMALIES GRAVES (CRITICAL)
        case ANOMALY_FALL_CRITICAL:      // Chute + immobilité
        case ANOMALY_CONVULSION:         // Chute + convulsion
        case ANOMALY_BPM_CRITICAL_LOW:   // BPM très bas
        case ANOMALY_BPM_CRITICAL_HIGH:  // BPM très haut
        case ANOMALY_FALL_DETECTED:      // Chute simple (grave car risque)
            return SEVERITY_CRITICAL;
        
        // ANOMALIES MODÉRÉES
        case ANOMALY_DIFFICULTY_STANDING: // Difficulté à se relever
        case ANOMALY_BPM_LOW:             // Bradycardie légère
            return SEVERITY_MODERATE;
        
        default:
            return SEVERITY_NONE;
    }
}

const char* anomaly_get_description(anomaly_type_t type) {
    switch (type) {
        case ANOMALY_BPM_LOW:
            return "Bradycardie";
        case ANOMALY_BPM_CRITICAL_LOW:
            return "Bradycardie CRITIQUE";
        case ANOMALY_BPM_CRITICAL_HIGH:
            return "Tachycardie CRITIQUE";
        case ANOMALY_FALL_DETECTED:
            return "CHUTE DÉTECTÉE";
        case ANOMALY_FALL_CRITICAL:
            return "CHUTE GRAVE (immobilité)";
        case ANOMALY_CONVULSION:
            return "CONVULSION";
        case ANOMALY_DIFFICULTY_STANDING:
            return "DIFFICULTÉ À SE RELEVER (chutes multiples)";
        default:
            return "Aucune";
    }
}

bool anomaly_is_critical(anomaly_type_t type) {
    return (type == ANOMALY_BPM_CRITICAL_LOW ||
            type == ANOMALY_BPM_CRITICAL_HIGH ||
            type == ANOMALY_FALL_CRITICAL ||
            type == ANOMALY_CONVULSION ||
            type == ANOMALY_FALL_DETECTED);
    // Note: ANOMALY_DIFFICULTY_STANDING est modérée, pas critique
}

// Tâche de surveillance des anomalies
static void anomaly_monitor_task(void *pvParameters) {
    ESP_LOGI(TAG, "Tâche de surveillance des anomalies démarrée");
    
    anomaly_data_t anomaly;
    
    while (1) {
        // Attendre une anomalie dans la queue
        if (xQueueReceive(anomaly_queue, &anomaly, portMAX_DELAY)) {
            anomaly_severity_t severity = anomaly_get_severity(anomaly.type);
            const char *severity_str = (severity == SEVERITY_CRITICAL) ? "GRAVE" : "MODÉRÉE";
            
            ESP_LOGW(TAG, "🚨 ANOMALIE %s DÉTECTÉE: %s", severity_str, anomaly_get_description(anomaly.type));
            
            // Copier les données
            memcpy(&current_anomaly, &anomaly, sizeof(anomaly_data_t));
            
            // Démarrer l'alerte
            alert_active = true;
            alert_cancelled = false;
            sms_sent = false;
            
            // Démarrer le buzzer (bip toutes les 400ms)
            esp_timer_start_periodic(buzzer_timer, 400000);  // 400ms en microsecondes
            
            ESP_LOGI(TAG, "🔊 Buzzer activé - Appuyez sur BOOT pour annuler (5s)");
            
            // Attendre 5 secondes
            int elapsed_ms = 0;
            while (elapsed_ms < ALERT_DELAY_MS && !alert_cancelled) {
                vTaskDelay(pdMS_TO_TICKS(100));
                elapsed_ms += 100;
            }
            
            // Arrêter le buzzer
            esp_timer_stop(buzzer_timer);
            gpio_set_level(BUZZER_GPIO, 0);
            buzzer_state = false;
            
            if (alert_cancelled) {
                ESP_LOGI(TAG, "✓ Alerte annulée par l'utilisateur (fausse alerte)");
            } else {
                // Envoyer SMS d'urgence
                ESP_LOGE(TAG, "🚨 ALERTE NON ANNULÉE - Envoi SMS au %s", EMERGENCY_PHONE);
                ESP_LOGE(TAG, "📱 SMS: Anomalie détectée - %s", anomaly_get_description(anomaly.type));
                ESP_LOGE(TAG, "📱 Données: BPM=%.1f, ACC[%.2f,%.2f,%.2f]", 
                         anomaly.bpm, anomaly.acc_x, anomaly.acc_y, anomaly.acc_z);
                
                // TODO: Implémenter l'envoi SMS via API (Twilio, etc.)
                // Pour l'instant, on log uniquement
                sms_sent = true;
            }
            
            alert_active = false;
            
            // Délai avant nouvelle détection (éviter spam)
            vTaskDelay(pdMS_TO_TICKS(10000));  // 10 secondes
        }
    }
}

void anomaly_detector_start_task(void) {
    xTaskCreate(anomaly_monitor_task, "anomaly_mon", 3072, NULL, 6, NULL);
    ESP_LOGI(TAG, "✓ Tâche de surveillance créée");
}

void anomaly_signal(anomaly_type_t type, anomaly_data_t *data) {
    if (type != ANOMALY_NONE && anomaly_queue) {
        xQueueSend(anomaly_queue, data, 0);
    }
}

bool anomaly_is_alert_active(void) {
    return alert_active;
}

bool anomaly_get_current(anomaly_type_t *out_type, anomaly_severity_t *out_severity) {
    if (!alert_active || !out_type || !out_severity) {
        return false;
    }
    
    *out_type = current_anomaly.type;
    *out_severity = current_anomaly.severity;
    return true;
}
