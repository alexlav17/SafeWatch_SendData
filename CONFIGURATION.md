# Guide de Configuration Rapide

## 🔧 Configuration WiFi

Modifier dans `main/network_manager.h`:
```c
#define WIFI_SSID      "Redmi Note 11"      // ← Votre SSID WiFi
#define WIFI_PASS      "12345678"           // ← Votre mot de passe
#define RASPBERRY_IP   "192.168.161.212"    // ← IP de votre Raspberry
#define UDP_PORT       3333                  // ← Port UDP (par défaut 3333)
```

## 📍 Trouver l'IP de votre Raspberry

```bash
# Sur la Raspberry Pi
hostname -I
# ou
ip addr show wlan0
```

## 🔌 Branchements

### BMA400 (Accéléromètre) - I2C0
- **SDA**: GPIO 4
- **SCL**: GPIO 5
- **VCC**: 3.3V
- **GND**: GND
- **Adresse I2C**: 0x15

### MAX86150 (Cardiaque) - I2C1
- **SDA**: GPIO 6
- **SCL**: GPIO 7
- **VCC**: 3.3V (1.8V aussi supporté)
- **GND**: GND
- **Adresse I2C**: 0x5E

⚠️ **Important**: Les deux capteurs sont sur des bus I2C séparés pour éviter les conflits !

## 🚀 Démarrage Rapide

### 1. Sur l'ESP32-C6
```bash
# Build et flash
idf.py build flash monitor

# Ou avec le bouton ESP-IDF dans VS Code
# Ctrl+E puis choisir "Build, Flash and Monitor"
```

### 2. Sur la Raspberry Pi
```bash
# Installer Python 3 (si pas déjà fait)
sudo apt update
sudo apt install python3

# Lancer le récepteur
python3 raspberry_receiver.py
```

## 📊 Exemple de sortie

### ESP32 Console
```
[MAIN_APP] === DÉMARRAGE SYSTÈME MULTI-CAPTEURS ===
[MAIN_APP] 1/3 Init réseau...
[NETWORK] WiFi initialisé
[MAIN_APP] 2/3 Init accéléromètre BMA400...
[BMA400_DRIVER] I2C Init OK
[MAIN_APP] ✓ BMA400 OK
[MAIN_APP] 3/3 Init capteur cardiaque MAX86150...
[HEART_SENSOR] Capteur MAX86150 initialisé
[MAIN_APP] ✓ MAX86150 OK
[MAIN_APP] === LANCEMENT DES TÂCHES ===
[NETWORK] WiFi démarré, connexion...
[NETWORK] ✓ Connecté ! IP: 192.168.161.50
[MAIN_APP] Tâche réseau démarrée
[MAIN_APP] ✓ WiFi connecté !
[MAIN_APP] [0] BPM=0.0 IR=45320 ECG=12045 | ACC[0.01,-0.03,1.00]
[MAIN_APP] [1] BPM=72.5 IR=98432 ECG=12345 | ACC[0.02,-0.03,0.99]
```

### Raspberry Console
```
=== Récepteur UDP démarré ===
Écoute sur 0.0.0.0:3333
En attente de données...

[14:32:45] Pkt#1 from 192.168.161.50
  ❤️  BPM: 72.5 | IR: 98432 | ECG: 12345
  📊 ACC: X=0.012g Y=-0.034g Z=1.002g
```

## 🐛 Résolution de problèmes

### WiFi ne se connecte pas
1. Vérifier SSID/password dans `network_manager.h`
2. Vérifier que le réseau est en 2.4GHz (pas 5GHz)
3. Vérifier les logs: `[NETWORK] WiFi déconnecté (raison=...)`

### Pas de données UDP
1. Vérifier que Raspberry et ESP32 sont sur le même réseau
2. Tester connectivité: `ping 192.168.161.212` depuis autre appareil
3. Vérifier le firewall sur Raspberry: `sudo ufw allow 3333/udp`

### Capteur BMA400 non détecté
1. Vérifier branchements (SDA/SCL inversés ?)
2. Vérifier l'adresse I2C (peut être 0x14 ou 0x15)
3. Modifier `BMA400_ADDR` dans `bma400_driver.h`

### Capteur MAX86150 non détecté
1. Vérifier branchements
2. Vérifier alimentation (doit être stable 3.3V ou 1.8V)
3. Placer un doigt sur le capteur (sinon valeurs à 0)

### BPM reste à 0
1. **Placer un doigt sur le capteur** (c'est l'erreur la plus fréquente !)
2. Vérifier que le doigt couvre bien la LED
3. Attendre 5-10 secondes pour stabilisation
4. Vérifier que `ir` > 50000 dans les logs

## 🔬 Mode Debug

Pour activer les logs détaillés:

1. Ouvrir menuconfig: `idf.py menuconfig`
2. Aller dans: `Component config → Log output`
3. Changer `Default log verbosity` à `Debug`
4. Sauvegarder et recompiler

Ou modifier directement dans le code:
```c
esp_log_level_set("*", ESP_LOG_DEBUG);
```

## 📦 Dépendances

### ESP32-C6
- ESP-IDF v5.0+ (testé avec v5.3)
- Composants: driver, esp_wifi, lwip

### Raspberry Pi
- Python 3.6+
- Modules: socket, json (inclus par défaut)

## 💡 Optimisations

### Réduire la consommation
```c
// Dans main.c, réduire fréquence d'envoi
vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(5000)); // 0.2Hz au lieu de 1Hz
```

### Augmenter la précision ACC
```c
// Dans bma400_driver.c, changer la range
write_reg(REG_CONF1, 0x01); // 4G au lieu de 2G
// Et ajuster: *x = raw_x / 512.0; (2048 LSB/g pour 4G)
```

### Filtrage BPM
Le filtrage est déjà optimisé avec:
- Buffer moyenné sur 8 intervalles
- EMA avec alpha=0.12
- Seuil dynamique adaptatif
