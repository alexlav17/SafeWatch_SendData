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
