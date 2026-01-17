#ifndef BMA400_DRIVER_H
#define BMA400_DRIVER_H

#include <stdint.h>
#include "esp_err.h"

// =============================================================
// 🔧 CONFIGURATION (Mets ici ce que le SCANNER a trouvé)
// =============================================================
#define I2C_SDA_IO      4       // Ta pin SDA (ex: 4 ou 6)
#define I2C_SCL_IO      5      // Ta pin SCL (ex: 5 ou 7)
#define BMA400_ADDR     0x15    // Ton adresse (ex: 0x14 ou 0x15)
// =============================================================

#define I2C_MASTER_NUM  I2C_NUM_0
#define I2C_FREQ_HZ     10000  // 10kHz au lieu de 100kHz pour tester stabilité sans pull-ups externes

// Fonctions accessibles depuis le main
void bma400_i2c_init(void);
esp_err_t bma400_init_sensor(void);
esp_err_t bma400_get_data_g(float* x, float* y, float* z);

#endif