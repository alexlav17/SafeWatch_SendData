# 🔌 BRANCHEMENT I2C FINAL

## Configuration Bus I2C Partagé

Les **deux capteurs** partagent le **même bus I2C** avec des **adresses différentes**.

```
ESP32-C6              BMA400              MAX86150
GPIO 4 (SDA) ────┬──── SDA ─────────┬──── SDA
                 │                  │
GPIO 5 (SCL) ────┼──── SCL ─────────┼──── SCL
                 │                  │
3.3V ────────────┼──── VCC ─────────┼──── VCC
                 │                  │
GND ─────────────┴──── GND ─────────┴──── GND
```

## 📋 Tableau de Branchement

| ESP32-C6 | BMA400 | MAX86150 | Description |
|----------|--------|----------|-------------|
| **GPIO 4** | SDA | SDA | Bus I2C Data (partagé) |
| **GPIO 5** | SCL | SCL | Bus I2C Clock (partagé) |
| **3.3V** | VCC | VCC | Alimentation |
| **GND** | GND | GND | Masse commune |

## ⚙️ Configuration Logicielle

| Capteur | Adresse I2C | SDA | SCL | Bus |
|---------|-------------|-----|-----|-----|
| **BMA400** (Accéléromètre) | 0x15 | GPIO 4 | GPIO 5 | I2C_NUM_0 |
| **MAX86150** (Cardiaque) | 0x5E | GPIO 4 | GPIO 5 | I2C_NUM_0 |

## ✅ Avantages

- ✅ Branchement simple (4 fils seulement)
- ✅ Pas de reconfiguration I2C (stable)
- ✅ Performance optimale
- ✅ Standard I2C (multi-périphériques)

## 📝 Notes

1. Les deux capteurs **doivent** être branchés sur les **mêmes fils** SDA et SCL
2. I2C permet jusqu'à 127 périphériques sur un même bus (différenciés par adresse)
3. Pas besoin de résistances pull-up externes (activées en interne par ESP32)

## 🚀 Pour tester

Après branchement:
```bash
idf.py build flash monitor
```

Vous devriez voir:
```
[BMA400_DRIVER] I2C Init OK
[HEART_SENSOR] Utilisation du bus I2C partagé (SDA=4, SCL=5)
[MAIN_APP] ✓ BMA400 OK
[MAIN_APP] ✓ MAX86150 OK
```
