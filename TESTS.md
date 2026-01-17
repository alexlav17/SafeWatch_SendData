# Tests et Validation

## 🧪 Tests de Base

### Test 1: Compilation
```bash
idf.py build
```
**Attendu**: Build réussit sans erreur

### Test 2: Connexion WiFi
```bash
idf.py monitor
```
**Attendu**: 
```
[NETWORK] ✓ Connecté ! IP: 192.168.X.XX
```

### Test 3: Détection BMA400
**Attendu dans les logs**:
```
[BMA400_DRIVER] I2C Init OK
[MAIN_APP] ✓ BMA400 OK
```

### Test 4: Détection MAX86150
**Attendu dans les logs**:
```
[HEART_SENSOR] Capteur MAX86150 initialisé
[MAIN_APP] ✓ MAX86150 OK
```

### Test 5: Réception UDP
Sur Raspberry:
```bash
python3 raspberry_receiver.py
```
**Attendu**: Paquets reçus toutes les secondes

---

## 🔍 Tests Avancés

### Test A: Valeurs Accéléromètre
**Procédure**:
1. ESP32 posé à plat → Z devrait être ≈ 1.0g
2. ESP32 sur le côté → X ou Y ≈ 1.0g
3. ESP32 en mouvement → Valeurs variables

**Commande de vérification**:
```bash
idf.py monitor | grep ACC
```

### Test B: Détection Doigt (MAX86150)
**Procédure**:
1. Sans doigt → BPM = 0, IR < 50000
2. Avec doigt → BPM > 40, IR > 50000
3. Attendre 10s → BPM se stabilise (60-100)

**Commande de vérification**:
```bash
idf.py monitor | grep BPM
```

### Test C: Latence Réseau
**Procédure sur Raspberry**:
```bash
# Script de test latence
python3 << EOF
import socket, time, json
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(("0.0.0.0", 3333))
sock.settimeout(5)

for i in range(10):
    data, addr = sock.recvfrom(1024)
    t = time.time()
    print(f"Latence: {(t % 1) * 1000:.0f}ms")
EOF
```
**Attendu**: Latence < 100ms

### Test D: Stabilité Longue Durée
**Procédure**:
```bash
# Laisser tourner 5 minutes
timeout 300 python3 raspberry_receiver_advanced.py
```
**Attendu**: 
- ~300 paquets reçus (1 par seconde)
- 0 erreurs
- Pas de crash

---

## 🐛 Checklist Debug

### Si BPM reste à 0
- [ ] Doigt bien posé sur le capteur
- [ ] LED visible sur le capteur
- [ ] Attendre 10 secondes
- [ ] Vérifier `ir` dans logs (doit être > 50000)
- [ ] Essayer un autre doigt

### Si pas de données UDP
- [ ] Raspberry et ESP32 sur même réseau
- [ ] Ping ESP32 depuis autre appareil
- [ ] Vérifier IP dans `network_manager.h`
- [ ] Vérifier firewall Raspberry: `sudo ufw status`
- [ ] Tester avec `nc -ul 3333` sur Raspberry

### Si WiFi ne connecte pas
- [ ] SSID exact (sensible à la casse)
- [ ] Password exact
- [ ] Réseau en 2.4GHz (pas 5GHz)
- [ ] ESP32 assez proche du routeur
- [ ] Vérifier logs: `WIFI_EVENT_STA_DISCONNECTED`

### Si erreur I2C
- [ ] Vérifier branchements (SDA ↔ SDA, SCL ↔ SCL)
- [ ] Vérifier alimentation (3.3V stable)
- [ ] Vérifier résistances pull-up (si externes)
- [ ] Scanner I2C avec outil diagnostic

---

## 📊 Script de Test Automatique

```bash
#!/bin/bash
# test_system.sh

echo "=== TEST AUTOMATIQUE ==="

echo "1. Test compilation..."
if idf.py build > /dev/null 2>&1; then
    echo "✓ Compilation OK"
else
    echo "✗ Erreur compilation"
    exit 1
fi

echo "2. Test flash..."
if idf.py flash > /dev/null 2>&1; then
    echo "✓ Flash OK"
else
    echo "✗ Erreur flash"
    exit 1
fi

echo "3. Test connexion WiFi (30s)..."
timeout 30 idf.py monitor | grep -q "Connecté" && echo "✓ WiFi OK" || echo "✗ WiFi timeout"

echo "=== FIN DES TESTS ==="
```

---

## 🎯 Critères de Validation

| Critère | Attendu | Status |
|---------|---------|--------|
| Compilation | Sans erreur | ⬜ |
| WiFi connecté | < 10s | ⬜ |
| BMA400 détecté | ID=0x90 | ⬜ |
| MAX86150 détecté | Config OK | ⬜ |
| UDP reçu | 1 pkt/s | ⬜ |
| BPM valide | 40-180 | ⬜ |
| ACC valide | ±2g | ⬜ |
| Latence | < 100ms | ⬜ |
| Stabilité 5min | 0 crash | ⬜ |

---

## 💡 Outils Utiles

### Monitor en temps réel
```bash
# Filtre uniquement les données importantes
idf.py monitor | grep -E "BPM|ACC|Connecté"
```

### Capture des logs
```bash
idf.py monitor > logs_$(date +%Y%m%d_%H%M%S).txt 2>&1
```

### Test réseau depuis ESP32
```bash
# Sur Raspberry, écouter UDP manuellement
nc -ul 3333

# Devrait afficher les JSON bruts
```

### Analyse CSV (si receiver_advanced.py)
```python
import pandas as pd
df = pd.read_csv('sensor_data/sensor_data_XXXXXX.csv')
print(df.describe())
print(f"BPM moyen: {df['bpm'].mean():.1f}")
print(f"Accélération max: {df[['acc_x','acc_y','acc_z']].abs().max().max():.2f}g")
```
