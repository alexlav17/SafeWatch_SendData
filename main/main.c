#include <stdio.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"

// Modules capteurs
#include "bma400_driver.h"
#include "heart_sensor.h"
#include "network_manager.h"
#include "anomaly_detector.h"

static const char *TAG = "MAIN_APP";

// Données partagées entre tâches (protégées par mutex implicite car lecture rapide)
static volatile float g_acc_x = 0, g_acc_y = 0, g_acc_z = 1.0f;
static volatile float g_bpm = 0;
static volatile int32_t g_signal = 0;  // Signal ADC brut du capteur cardiaque
static volatile bool g_finger_detected = false;

// Données Signal Quality Index (SQI)
static volatile bool g_signal_valid = false;
static volatile bool g_bpm_valid = false;
static volatile float g_signal_quality = 0.0f;
static volatile uint8_t g_sqi_state = 0;  // 0=NO_FINGER, 1=STABILIZING, 2=TRACKING

// Tâche de lecture accéléromètre (100Hz)
void task_accelerometer(void *pvParameters) {
    ESP_LOGI(TAG, "Tâche accéléromètre démarrée");
    
    float x, y, z;
    TickType_t last_wake = xTaskGetTickCount();
    static uint32_t log_counter = 0;  // STATIC pour conserver la valeur
    
    while (1) {
        if (bma400_get_data_g(&x, &y, &z) == ESP_OK) {
            g_acc_x = x;
            g_acc_y = y;
            g_acc_z = z;
            
            // Log tous les 100 échantillons (1s à 100Hz)
            if (++log_counter >= 100) {
                ESP_LOGI(TAG, "📍 ACC: X=%.2f Y=%.2f Z=%.2f g", x, y, z);
                log_counter = 0;
            }
        }
        
        // Lecture à 100Hz (10ms)
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(10));
    }
}

// Tâche de lecture capteur cardiaque (échantillonnage FIFO)
void task_heart_sensor(void *pvParameters) {
    ESP_LOGI(TAG, "Tâche capteur cardiaque démarrée");
    
    // Délai initial pour laisser app_main() finir de créer toutes les tâches
    vTaskDelay(pdMS_TO_TICKS(100));
    
    HeartData_t heart_data;
    
    while (1) {
        // Lecture FIFO (non-bloquante)
        if (heart_sensor_update(&heart_data)) {
            g_bpm = heart_data.bpm;
            g_signal = heart_data.signal;  // Signal ADC brut
            g_finger_detected = heart_data.finger_detected;
            
            // Données SQI
            g_signal_valid = heart_data.signal_valid;
            g_bpm_valid = heart_data.bpm_valid;
            g_signal_quality = heart_data.signal_quality;
            g_sqi_state = heart_data.sqi_state;
            
            // Délai court si le capteur fonctionne (lecture rapide)
            vTaskDelay(pdMS_TO_TICKS(10));
        } else {
            // Délai plus long si pas de capteur pour éviter de monopoliser le CPU
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

// Tâche d'envoi réseau (10Hz pour temps réel)
void task_network_sender(void *pvParameters) {
    ESP_LOGI(TAG, "🌐 Tâche réseau démarrée (10Hz)");
    
    // Attendre connexion WiFi (30s max)
    ESP_LOGI(TAG, "🌐 Attente connexion WiFi (max 30s)...");
    if (network_wait_connected(30000)) {
        ESP_LOGI(TAG, "🌐 ✓ WiFi connecté !");
    } else {
        ESP_LOGW(TAG, "🌐 ⚠ Timeout WiFi après 30s, envoi peut échouer");
    }
    
    uint32_t data_index = 0;
    TickType_t last_wake = xTaskGetTickCount();
    
    while (1) {
        // *** MISE À JOUR ÉTAT BPM ***
        // Appeler à chaque cycle pour tracker stabilisation (30s après BPM>0)
        anomaly_update_bpm_state(g_bpm);
        
        // *** DÉTECTION D'ANOMALIES ***
        // Calculer magnitude accélération
        float acc_magnitude = sqrtf(g_acc_x * g_acc_x + g_acc_y * g_acc_y + g_acc_z * g_acc_z);
        
        // Vérifier anomalies (chute + cardiaques)
        anomaly_type_t anomaly_type = anomaly_detect_combined(g_bpm, g_finger_detected, g_acc_x, g_acc_y, g_acc_z);
        if (anomaly_type != ANOMALY_NONE) {
            anomaly_data_t anomaly = {
                .type = anomaly_type,
                .severity = anomaly_get_severity(anomaly_type),
                .bpm = g_bpm,
                .acc_magnitude = acc_magnitude,
                .acc_x = g_acc_x,
                .acc_y = g_acc_y,
                .acc_z = g_acc_z
            };
            anomaly_signal(anomaly_type, &anomaly);
        }
        
        // Envoi 10 fois par seconde (100ms)
        if (network_is_connected()) {
            // Vérifier si une alerte est active
            bool is_alert = anomaly_is_alert_active();
            
            // Récupérer type et sévérité de l'anomalie actuelle
            uint8_t anomaly_type = 0;  // ANOMALY_NONE par défaut
            const char* severity_str = "NONE";
            
            if (is_alert) {
                anomaly_type_t current_type = ANOMALY_NONE;
                anomaly_severity_t current_severity = SEVERITY_NONE;
                
                if (anomaly_get_current(&current_type, &current_severity)) {
                    anomaly_type = (uint8_t)current_type;
                    severity_str = anomaly_get_severity_name(current_severity);
                }
            }
            
            // Envoi des données combinées (BPM + signal + accéléromètre + alerte + SQI + anomalie)
            network_send_data(g_bpm, g_signal, g_acc_x, g_acc_y, g_acc_z, is_alert,
                            anomaly_type, severity_str,
                            g_signal_valid, g_bpm_valid, g_signal_quality, g_sqi_state);
            
            // Log console uniquement toutes les 10 transmissions (1s)
            if (data_index % 10 == 0) {
                const char *status = "";
                const char *sqi_names[] = {"NO_FINGER", "STABILIZING", "TRACKING"};
                const char *sqi_str = (g_sqi_state < 3) ? sqi_names[g_sqi_state] : "UNKNOWN";
                
                if (is_alert) {
                    status = "🚨 ALERT";
                } else if (g_sqi_state == 0) {
                    status = "⏸️ Pas de doigt";
                } else if (g_sqi_state == 1) {
                    status = "⏳ Stabilisation...";
                } else if (g_sqi_state == 2) {
                    status = "✅ Tracking";
                }
                
                ESP_LOGI(TAG, "🌐 [%lu] BPM=%.1f%s Signal=%ld | ACC[%.2f,%.2f,%.2f] | SQI=%s Q=%.2f %s",
                         (unsigned long)data_index, 
                         g_bpm, 
                         g_bpm_valid ? "✓" : "✗",
                         (long)g_signal,
                         g_acc_x, g_acc_y, g_acc_z, 
                         sqi_str,
                         g_signal_quality,
                         status);
            }
            
            data_index++;
        } else {
            // WiFi déconnecté
            if (data_index % 10 == 0) {
                ESP_LOGW(TAG, "🌐 WiFi déconnecté, pas d'envoi");
            }
            data_index++;
        }
        
        // Envoi à 10Hz (100ms)
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(100));
    }
}

void app_main(void) {
    ESP_LOGI(TAG, "=== DÉMARRAGE SYSTÈME MULTI-CAPTEURS ===");
    
    // 1. Initialisation réseau
    ESP_LOGI(TAG, "1/4 Init réseau...");
    network_init();
    
    // 2. Initialisation accéléromètre (I2C0)
    ESP_LOGI(TAG, "2/4 Init accéléromètre BMA400...");
    bma400_i2c_init();
    if (bma400_init_sensor() != ESP_OK) {
        ESP_LOGE(TAG, "⚠ Erreur init BMA400, données acc seront à 0");
    } else {
        ESP_LOGI(TAG, "✓ BMA400 OK");
    }
    
    // 3. Initialisation capteur cardiaque (MAX86150)
    ESP_LOGI(TAG, "3/4 Init capteur cardiaque MAX86150...");
    if (heart_sensor_init() != ESP_OK) {
        ESP_LOGE(TAG, "⚠ Erreur init MAX86150, données cardiaques seront à 0");
    } else {
        ESP_LOGI(TAG, "✓ MAX86150 OK");
    }
    
    // 4. Initialisation détecteur d'anomalies
    ESP_LOGI(TAG, "4/4 Init détecteur d'anomalies...");
    anomaly_detector_init();
    ESP_LOGI(TAG, "✓ Anomaly detector OK");
    
    // Petite pause pour stabilisation
    vTaskDelay(pdMS_TO_TICKS(500));
    
    ESP_LOGI(TAG, "=== LANCEMENT DES TÂCHES ===");
    ESP_LOGI(TAG, "RAM libre avant création tâches: %lu bytes", (unsigned long)esp_get_free_heap_size());
    
    // Création des tâches FreeRTOS avec stack sizes optimisés
    BaseType_t ret1 = xTaskCreate(task_accelerometer, "accel_task", 2048, NULL, 5, NULL);
    ESP_LOGI(TAG, "Création task_accelerometer: %s", ret1 == pdPASS ? "OK" : "FAIL");
    ESP_LOGI(TAG, "RAM après task1: %lu bytes", (unsigned long)esp_get_free_heap_size());
    
    ESP_LOGI(TAG, ">>> Création task_heart_sensor...");
    BaseType_t ret2 = xTaskCreate(task_heart_sensor,  "heart_task", 3072, NULL, 5, NULL);
    ESP_LOGI(TAG, "Création task_heart_sensor: %s", ret2 == pdPASS ? "OK" : "FAIL");
    ESP_LOGI(TAG, "RAM après task2: %lu bytes", (unsigned long)esp_get_free_heap_size());
    
    ESP_LOGI(TAG, ">>> Création task_network_sender...");
    BaseType_t ret3 = xTaskCreate(task_network_sender, "net_task",  3072, NULL, 3, NULL);
    ESP_LOGI(TAG, "Création task_network_sender: %s", ret3 == pdPASS ? "OK" : "FAIL");
    ESP_LOGI(TAG, "RAM après task3: %lu bytes", (unsigned long)esp_get_free_heap_size());
    
    // Démarrer la tâche de monitoring d'anomalies
    ESP_LOGI(TAG, ">>> Démarrage task_anomaly_monitor...");
    anomaly_detector_start_task();
    ESP_LOGI(TAG, "✓ Anomaly monitor task OK");
    ESP_LOGI(TAG, "RAM après task4: %lu bytes", (unsigned long)esp_get_free_heap_size());
    
    // Log RAM disponible
    ESP_LOGI(TAG, "RAM libre: %lu bytes", (unsigned long)esp_get_free_heap_size());
    
    ESP_LOGI(TAG, "✓ Système opérationnel !");
    
    // Tâche principale libérée (les tâches tournent en arrière-plan)
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}