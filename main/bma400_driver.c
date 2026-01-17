#include "sdkconfig.h"
#include "bma400_driver.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_err.h"

static const char *TAG = "BMA400_DRIVER";

#define REG_CHIP_ID    0x00
#define REG_ACC_X_LSB  0x04
#define REG_CONF0      0x19  // Mode (Sleep/Normal)
#define REG_CONF1      0x1A  // Range (2G, 4G...)

// --- Helper pour corriger le signe 12 bits ---
// Si la valeur dépasse 2047 (ex: 4085), c'est qu'elle est négative en 12 bits.
// On lui enlève 4096 pour retrouver la valeur négative correcte (-11).
static int16_t convert_12bit_to_16bit(uint16_t val) {
    if (val > 2047) {
        return (int16_t)(val - 4096);
    }
    return (int16_t)val;
}

static esp_err_t write_reg(uint8_t reg, uint8_t val) {
    uint8_t data[2] = {reg, val};
    return i2c_master_write_to_device(I2C_MASTER_NUM, BMA400_ADDR, data, 2, pdMS_TO_TICKS(500));
}

static uint8_t read_reg(uint8_t reg) {
    uint8_t val = 0;
    esp_err_t ret = i2c_master_write_read_device(I2C_MASTER_NUM, BMA400_ADDR, &reg, 1, &val, 1, pdMS_TO_TICKS(500));
    if (ret != ESP_OK) {
        ESP_LOGD(TAG, "Erreur lecture registre 0x%02X: %s", reg, esp_err_to_name(ret));
    }
    return val;
}

void bma400_i2c_init(void) {
    ESP_LOGI(TAG, "Configuration bus I2C (SDA=GPIO%d, SCL=GPIO%d)", I2C_SDA_IO, I2C_SCL_IO);
        // Forcer les GPIO en mode pull-up AVANT la config I2C
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << I2C_SDA_IO) | (1ULL << I2C_SCL_IO),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,  // Open-drain
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
        i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_SDA_IO,
        .scl_io_num = I2C_SCL_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = 50000,  // Réduit de 100kHz à 50kHz pour plus de stabilité
        .clk_flags = 0
    };
    
    esp_err_t ret = i2c_param_config(I2C_MASTER_NUM, &conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Erreur config I2C: %s", esp_err_to_name(ret));
        return;
    }
    
    // Augmenter les buffers I2C pour éviter les pertes
    ret = i2c_driver_install(I2C_MASTER_NUM, conf.mode, 128, 128, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Erreur install driver I2C: %s", esp_err_to_name(ret));
        // Si erreur, tenter de nettoyer et réinstaller
        i2c_driver_delete(I2C_MASTER_NUM);
        vTaskDelay(pdMS_TO_TICKS(100));
        ret = i2c_driver_install(I2C_MASTER_NUM, conf.mode, 128, 128, 0);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Impossible d'installer le driver I2C après nettoyage");
            return;
        }
    }
    
    // Délai pour stabilisation des pull-ups
    vTaskDelay(pdMS_TO_TICKS(50));
    
    ESP_LOGI(TAG, "✓ Bus I2C initialisé (10kHz TRÈS LENT pour stabilité sans pull-ups externes)");
    ESP_LOGW(TAG, "⚠️ Si erreurs persistent, vérifiez :");
    ESP_LOGW(TAG, "   1. Câbles I2C < 20cm de longueur");
    ESP_LOGW(TAG, "   2. Modules avec pull-ups intégrées ?");
    ESP_LOGW(TAG, "   3. Sinon, résistances 4.7kΩ externes OBLIGATOIRES");
    
    // Scan RAPIDE : tester uniquement les adresses connues (évite blocage watchdog)
    ESP_LOGI(TAG, "🔍 Test adresses I2C connues (BMA400 + MAX86150)...");
    uint8_t test_addresses[] = {0x14, 0x15, 0x5C, 0x5E, 0x57};  // Adresses possibles
    int devices_found = 0;
    
    for (int i = 0; i < 5; i++) {
        uint8_t addr = test_addresses[i];
        i2c_cmd_handle_t cmd = i2c_cmd_link_create();
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
        i2c_master_stop(cmd);
        esp_err_t ret = i2c_master_cmd_begin(I2C_MASTER_NUM, cmd, pdMS_TO_TICKS(20));  // Timeout réduit 50→20ms
        i2c_cmd_link_delete(cmd);
        
        if (ret == ESP_OK) {
            const char* device_name = "Inconnu";
            if (addr == 0x14 || addr == 0x15) device_name = "BMA400 (accéléromètre)";
            else if (addr == 0x5C || addr == 0x5E) device_name = "MAX86150 (cardiaque)";
            else if (addr == 0x57) device_name = "MAX30102/MAX86150";
            
            ESP_LOGI(TAG, "   ✓ [0x%02X] %s détecté", addr, device_name);
            devices_found++;
        }
        
        // Yield CPU entre chaque test pour éviter watchdog
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    
    if (devices_found == 0) {
        ESP_LOGE(TAG, "❌ Aucun périphérique I2C détecté !");
        ESP_LOGE(TAG, "   Vérifiez le câblage physique (SDA, SCL, VCC, GND)");
        ESP_LOGE(TAG, "   Ajoutez des résistances pull-up externes (4.7kΩ) si nécessaire");
    } else {
        ESP_LOGI(TAG, "   Total: %d périphérique(s) détecté(s)", devices_found);
    }
}

esp_err_t bma400_init_sensor(void) {
    // 1. Tenter les deux adresses possibles du BMA400 (0x14 et 0x15)
    uint8_t chip_id = 0;
    uint8_t working_addr = 0;
    
    ESP_LOGI(TAG, "Recherche du BMA400...");
    
    // Test adresse 0x15 (SDO high)
    chip_id = read_reg(REG_CHIP_ID);
    if (chip_id == 0x90) {
        working_addr = BMA400_ADDR;
        ESP_LOGI(TAG, "✓ BMA400 détecté à l'adresse 0x%02X", BMA400_ADDR);
    } else {
        // Test adresse alternative 0x14 (SDO low)
        ESP_LOGW(TAG, "Adresse 0x15 échouée, test de 0x14...");
        // Note: Pour tester 0x14, il faudrait modifier BMA400_ADDR temporairement
        // ou utiliser directement l'adresse dans read_reg
    }
    
    if (chip_id != 0x90) {
        ESP_LOGE(TAG, "❌ BMA400 non détecté (Chip ID reçu: 0x%02X, attendu: 0x90)", chip_id);
        ESP_LOGE(TAG, "   Consultez le scan I2C ci-dessus pour voir les périphériques détectés");
        return ESP_FAIL;
    }

    // 2. Configuration FORCEE : Mode Normal + Range 2G
    write_reg(REG_CONF0, 0x02); // Normal Mode
    vTaskDelay(pdMS_TO_TICKS(10));
    
    // CORRECTION ICI : On force le Range +-2G (Valeur 0x00 dans le registre 0x1A)
    // Si on ne fait pas ça, il peut rester en 4G et fausser les calculs.
    write_reg(REG_CONF1, 0x00); 
    
    return ESP_OK;
}

esp_err_t bma400_get_data_g(float* x, float* y, float* z) {
    uint8_t reg = REG_ACC_X_LSB;
    uint8_t buf[6] = {0};

    esp_err_t res = i2c_master_write_read_device(I2C_MASTER_NUM, BMA400_ADDR, &reg, 1, buf, 6, pdMS_TO_TICKS(500));
    
    static int log_counter = 0;
    if (res != ESP_OK && ++log_counter % 100 == 0) {
        ESP_LOGE(TAG, "Échec lecture données (erreur: %s) - Capteur non branché?", esp_err_to_name(res));
    }

    if (res == ESP_OK) {
        // Reconstruction propre : 12 bits
        // On masque avec 0x0F pour être sûr de ne prendre que les 4 bits de poids fort
        uint16_t raw_x_u = ((buf[1] & 0x0F) << 8) | buf[0];
        uint16_t raw_y_u = ((buf[3] & 0x0F) << 8) | buf[2];
        uint16_t raw_z_u = ((buf[5] & 0x0F) << 8) | buf[4];

        // Conversion signée (Gestion du bug 3.99)
        int16_t raw_x = convert_12bit_to_16bit(raw_x_u);
        int16_t raw_y = convert_12bit_to_16bit(raw_y_u);
        int16_t raw_z = convert_12bit_to_16bit(raw_z_u);

        // Conversion en G (Range 2G -> 1G = 1024 LSB)
        *x = raw_x / 1024.0;
        *y = raw_y / 1024.0;
        *z = raw_z / 1024.0;
        return ESP_OK;
    }
    return ESP_FAIL;
}