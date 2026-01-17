#include "network_manager.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "lwip/sockets.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <string.h>
#include <errno.h>

static const char *TAG = "NETWORK";

static EventGroupHandle_t s_wifi_event_group = NULL;
static int sock = -1;
static int retry_count = 0;

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_DISCONNECTED_BIT BIT1
#define MAX_RETRY 10

// Tâche de reconnexion WiFi (évite de bloquer dans le event handler)
static void wifi_reconnect_task(void *pvParameters) {
    while (1) {
        EventBits_t bits = xEventGroupWaitBits(
            s_wifi_event_group,
            WIFI_DISCONNECTED_BIT,
            pdTRUE,  // Clear on exit
            pdFALSE,
            portMAX_DELAY
        );
        
        if (bits & WIFI_DISCONNECTED_BIT) {
            if (retry_count < MAX_RETRY) {
                ESP_LOGW(TAG, "Reconnexion WiFi (%d/%d)...", retry_count + 1, MAX_RETRY);
                vTaskDelay(pdMS_TO_TICKS(2000));  // Délai de 2s avant reconnexion
                esp_wifi_connect();
                retry_count++;
            } else {
                ESP_LOGE(TAG, "Échec connexion WiFi après %d tentatives", MAX_RETRY);
                ESP_LOGI(TAG, "Redémarrage du système dans 5s...");
                vTaskDelay(pdMS_TO_TICKS(5000));
                esp_restart();
            }
        }
    }
}

static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                               int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "WiFi démarré, connexion...");
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t* dis = (wifi_event_sta_disconnected_t*) event_data;
        ESP_LOGW(TAG, "WiFi déconnecté (raison=%d)", dis->reason);
        if (s_wifi_event_group) {
            xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
            xEventGroupSetBits(s_wifi_event_group, WIFI_DISCONNECTED_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        retry_count = 0;  // Réinitialiser le compteur lors de la connexion réussie
        ESP_LOGI(TAG, "✓ Connecté ! IP: " IPSTR, IP2STR(&event->ip_info.ip));
        if (s_wifi_event_group) {
            xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        }
    }
}

void network_init(void) {
    // Init NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Init réseau
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    // Event group pour attendre la connexion
    s_wifi_event_group = xEventGroupCreate();

    // Config WiFi
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    // Handlers d'événements
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, 
                                        &wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, 
                                        &wifi_event_handler, NULL, NULL);

    // Configuration station avec détection auto du mode d'authentification
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
            // Si pas de mot de passe (chaîne vide), mode OPEN, sinon WPA2
            .threshold.authmode = (strlen(WIFI_PASS) == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK,
        },
    };
    
    ESP_LOGI(TAG, "Mode WiFi: %s", (strlen(WIFI_PASS) == 0) ? "OPEN (sans mot de passe)" : "WPA2-PSK");
    
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    
    // Créer la tâche de reconnexion WiFi
    xTaskCreate(wifi_reconnect_task, "wifi_reconnect", 2048, NULL, 4, NULL);

    ESP_LOGI(TAG, "WiFi initialisé");
}

bool network_wait_connected(uint32_t timeout_ms) {
    if (s_wifi_event_group == NULL) return false;
    
    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(timeout_ms)
    );
    
    return (bits & WIFI_CONNECTED_BIT) != 0;
}

bool network_is_connected(void) {
    if (s_wifi_event_group == NULL) return false;
    
    EventBits_t bits = xEventGroupGetBits(s_wifi_event_group);
    return (bits & WIFI_CONNECTED_BIT) != 0;
}

void network_send_data(float bpm, int32_t signal, 
                      float acc_x, float acc_y, float acc_z, bool is_alert,
                      uint8_t anomaly_type,
                      const char* anomaly_severity_str,
                      bool signal_valid, bool bpm_valid, 
                      float signal_quality, uint8_t sqi_state) {
    // Vérifier connexion
    if (!network_is_connected()) {
        ESP_LOGD(TAG, "WiFi non connecté, envoi annulé");
        return;
    }

    // Créer socket si nécessaire
    if (sock < 0) {
        sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock < 0) {
            ESP_LOGE(TAG, "Erreur création socket: errno=%d", errno);
            return;
        }
    }

    // Configuration destination
    struct sockaddr_in dest_addr;
    memset(&dest_addr, 0, sizeof(dest_addr));
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(UDP_PORT);
    dest_addr.sin_addr.s_addr = inet_addr(RASPBERRY_IP);

    // Nom de l'état SQI
    const char* sqi_state_names[] = {"NO_FINGER", "STABILIZING", "TRACKING"};
    const char* state_name = (sqi_state < 3) ? sqi_state_names[sqi_state] : "UNKNOWN";

    // Noms des types d'anomalies pour le serveur
    const char* anomaly_type_names[] = {
        "NONE", "BPM_LOW", "BPM_CRITICAL_LOW", "FALL_DETECTED",
        "FALL_CRITICAL", "CONVULSION", "DIFFICULTY_STANDING", "BPM_CRITICAL_HIGH"
    };
    const char* anomaly_name = (anomaly_type < 8) ? anomaly_type_names[anomaly_type] : "UNKNOWN";

    // Création payload JSON avec données SQI + anomalie
    char payload[450];
    int len = snprintf(payload, sizeof(payload),
        "{\"bpm\":%.1f,\"signal\":%ld,\"acc_x\":%.3f,\"acc_y\":%.3f,\"acc_z\":%.3f,"
        "\"alert\":%s,\"anomaly_type\":\"%s\",\"anomaly_severity\":\"%s\","
        "\"signal_valid\":%s,\"bpm_valid\":%s,\"signal_quality\":%.2f,\"sqi_state\":\"%s\"}",
        bpm, (long)signal, acc_x, acc_y, acc_z, 
        is_alert ? "true" : "false",
        anomaly_name,
        anomaly_severity_str,
        signal_valid ? "true" : "false",
        bpm_valid ? "true" : "false",
        signal_quality,
        state_name
    );

    if (len <= 0 || len >= sizeof(payload)) {
        ESP_LOGE(TAG, "Erreur formatage payload");
        return;
    }

    // Envoi UDP
    int err = sendto(sock, payload, len, 0, 
                    (struct sockaddr *)&dest_addr, sizeof(dest_addr));
    
    static uint32_t send_count = 0;
    send_count++;
    
    if (err < 0) {
        ESP_LOGE(TAG, "❌ Erreur sendto: errno=%d", errno);
        // Fermer et réinitialiser la socket en cas d'erreur
        close(sock);
        sock = -1;
    } else {
        // Log différent pour les alertes
        if (is_alert) {
            ESP_LOGE(TAG, "🚨 [%lu] ALERT UDP→%s:%d | %s", (unsigned long)send_count, RASPBERRY_IP, UDP_PORT, payload);
        } else {
            // Log uniquement toutes les 100 transmissions (10s à 10Hz)
            if (send_count % 100 == 0) {
                ESP_LOGI(TAG, "✅ [%lu] UDP→%s:%d | %s", (unsigned long)send_count, RASPBERRY_IP, UDP_PORT, payload);
            }
        }
    }
}
