# Projet par Alexandre Lavallée
# SLIMANI Ryan
# MOUJANE Choukry
## SafeWatch — ESP32-C6 (capteurs + détection d'anomalies + UDP)

SafeWatch est un firmware ESP-IDF pour ESP32-C6 qui combine:
- un capteur cardiaque PPG (signal analogique lu via ADC) avec calcul BPM + **SQI** (qualité de signal),
- un accéléromètre **BMA400** (I2C) pour la détection de mouvements/chutes,
- une logique de détection d'anomalies (chute, convulsion, difficulté à se relever, BPM anormal),
- un envoi **UDP JSON** en temps réel vers un serveur (Raspberry Pi).

---
## 1) Organisation du code

- Orchestration FreeRTOS + envoi réseau: [main/main.c](main/main.c)
- Accéléromètre BMA400: [main/bma400_driver.c](main/bma400_driver.c) / [main/bma400_driver.h](main/bma400_driver.h)
- Capteur cardiaque + SQI: [main/heart_sensor.c](main/heart_sensor.c) / [main/heart_sensor.h](main/heart_sensor.h)
- Détection d'anomalies + sévérité: [main/anomaly_detector.c](main/anomaly_detector.c) / [main/anomaly_detector.h](main/anomaly_detector.h)
- WiFi + UDP + JSON: [main/network_manager.c](main/network_manager.c) / [main/network_manager.h](main/network_manager.h)

---
## 2) Exécution (tâches)

Dans [main/main.c](main/main.c), le firmware crée 3 tâches principales:

- `task_accelerometer()` (~100 Hz): lit `acc_x/acc_y/acc_z`
- `task_heart_sensor()` (selon disponibilité capteur): met à jour `bpm`, `signal`, `finger_detected` + SQI
- `task_network_sender()` (10 Hz):
  - met à jour l'état de stabilisation BPM (`anomaly_update_bpm_state()`),
  - détecte les anomalies (`anomaly_detect_combined()`),
## 3) Détection d'anomalies (résumé)

Les types, seuils et la sévérité sont définis dans [main/anomaly_detector.h](main/anomaly_detector.h).

### Types
- Cardiaque:
  - `ANOMALY_BPM_LOW`
  - `ANOMALY_BPM_CRITICAL_LOW`
- Mouvement:
  - `ANOMALY_FALL_DETECTED`
  - post-chute (fenêtre `POST_FALL_MONITOR_MS`):
### Sévérité
- `SEVERITY_NONE`
- `SEVERITY_MODERATE`
- `SEVERITY_CRITICAL`

Le serveur reçoit directement le couple `(anomaly_type, anomaly_severity)`.
---

## 4) Envoi UDP (JSON)

La fonction d'envoi est `network_send_data(...)` dans [main/network_manager.c](main/network_manager.c).
### Exemple de payload
```json
{
  "bpm": 78.5,
  "signal": 3820,
  "acc_x": 0.030,
  "acc_y": -0.010,
  "acc_z": 0.990,
  "alert": false,
  "anomaly_type": "NONE",
  "anomaly_severity": "NONE",
  "signal_valid": true,
  "bpm_valid": true,
  "signal_quality": 0.98,
  "sqi_state": "TRACKING"
}
```

### Champs importants
- `alert`: bool, indique qu'une alerte est active
- `anomaly_type`: nom court côté serveur (ex: `FALL_DETECTED`, `CONVULSION`)
- `anomaly_severity`: `NONE` / `MODERATE` / `CRITICAL`
- `signal_valid`, `bpm_valid`, `signal_quality`, `sqi_state`: qualité de mesure (SQI)

---

## 5) Configuration réseau

La config est dans [main/network_manager.h](main/network_manager.h):

```c
#define WIFI_SSID      "..."
#define WIFI_PASS      "..."
#define RASPBERRY_IP   "10.80.192.212"
#define UDP_PORT       3333
```

---

## 6) Build / Flash / Monitor

### Via VS Code (ESP-IDF)
- Build
- Flash
- Monitor

### Via CLI (ESP-IDF installé/configuré)
```bash
idf.py build
idf.py -p COMx flash monitor
```

---

## 7) Notes

- Le dépôt contient le **firmware ESP32**. Le serveur UDP de réception est côté Raspberry Pi.
- UDP = temps réel: si un paquet est perdu, le suivant arrive 100 ms après.
# Système Multi-Capteurs ESP32-C6

## 📋 Description

Système embarqué combinant deux capteurs:
- **BMA400**: Accéléromètre 3 axes (I2C0)
- **MAX86150**: Capteur cardiaque PPG + ECG (I2C1)

Les données sont envoyées en temps réel via WiFi/UDP vers une Raspberry Pi.

## 🔧 Architecture

### Matériel
- ESP32-C6
- BMA400 (pins SDA=4, SCL=5)
- MAX86150 (pins SDA=6, SCL=7)
- Raspberry Pi (récepteur UDP)

### Logiciel
```
main/
├── main.c                  # Point d'entrée + orchestration des tâches
├── bma400_driver.c/h       # Driver accéléromètre
├── heart_sensor.c/h        # Driver capteur cardiaque
└── network_manager.c/h     # Gestion WiFi/UDP unifiée
```

## 🚀 Fonctionnalités

### Tâches FreeRTOS
1. **task_accelerometer** (100Hz): Lecture continue BMA400
2. **task_heart_sensor** (variable): Lecture FIFO MAX86150 + calcul BPM
3. **task_network_sender** (1Hz): Envoi UDP groupé

### Format de données UDP
```json
{
  "bpm": 72.5,
  "ir": 98432,
  "ecg": 12345,
  "x": 0.012,
  "y": -0.034,
  "z": 1.002
}
```

## ⚙️ Configuration

### ESP32 (network_manager.h)
```c
#define WIFI_SSID      "VotreSSID"
#define WIFI_PASS      "VotreMotDePasse"
#define RASPBERRY_IP   "192.168.1.100"
#define UDP_PORT       3333
```

### Raspberry Pi
```bash
# Lancer le récepteur
python3 raspberry_receiver.py

# Optionnel: autostart au boot
sudo nano /etc/rc.local
# Ajouter: python3 /home/pi/raspberry_receiver.py &
```

## 📊 Monitoring

### Console ESP32
```
[MAIN_APP] [142] BPM=72.5 IR=98432 ECG=12345 | ACC[0.01,-0.03,1.00]
```

### Console Raspberry
```
[14:32:45] Pkt#142 from 192.168.1.50
  ❤️  BPM: 72.5 | IR: 98432 | ECG: 12345
  📊 ACC: X=0.012g Y=-0.034g Z=1.002g
```

## 🔍 Débogage

### Vérifier I2C
```bash
# Scanner les deux bus I2C
idf.py monitor
# Logs montreront les adresses détectées
```

### Tester WiFi
```bash
# Vérifier connectivité
ping 192.168.1.100

# Écouter UDP manuellement
nc -ul 3333
```

### Logs détaillés
Ajuster dans menuconfig:
```
Component config → Log output → Default log verbosity → Debug
```

## 📈 Performance

- **Latence réseau**: ~10-50ms (WiFi)
- **Fréquence d'envoi**: 1Hz (configurable)
- **Consommation RAM**: ~15KB (tâches + buffers)
- **Utilisation CPU**: ~30% (dual-core ESP32-C6)

## 🛠️ Compilation et Flash

```bash
# Configuration (si première fois)
idf.py menuconfig

# Build
idf.py build

# Flash + Monitor
idf.py flash monitor
```

## 📝 Améliorations possibles

- [ ] Ajout timestamp dans payload UDP
- [ ] Compression des données (MessagePack)
- [ ] Mode sleep entre acquisitions
- [ ] Détection de chute (accéléromètre)
- [ ] Calcul SpO2 (oxymétrie)
- [ ] Sauvegarde SD locale (backup)
- [ ] Interface web de configuration

## 📄 Licence

Projet personnel - Libre d'utilisation
