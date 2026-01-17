# Checklist Pré-Flash

## ✅ Avant de flasher l'ESP32

### Configuration Réseau
- [ ] `WIFI_SSID` configuré dans `main/network_manager.h`
- [ ] `WIFI_PASS` configuré dans `main/network_manager.h`
- [ ] `RASPBERRY_IP` configuré avec l'IP correcte
- [ ] Raspberry Pi allumée et sur le même réseau

### Branchements Matériels
- [ ] BMA400 branché sur GPIO 4 (SDA) et GPIO 5 (SCL)
- [ ] MAX86150 branché sur GPIO 6 (SDA) et GPIO 7 (SCL)
- [ ] Alimentations 3.3V branchées
- [ ] Masses (GND) communes

### Environnement
- [ ] ESP-IDF installé et configuré
- [ ] Port USB ESP32 détecté
- [ ] Python 3 installé sur Raspberry Pi

---

## 🔨 Commandes de Build

### Build complet
```bash
idf.py build
```

### Flash uniquement
```bash
idf.py flash
```

### Monitor uniquement
```bash
idf.py monitor
```

### Build + Flash + Monitor (recommandé)
```bash
idf.py build flash monitor
```

### Effacer la flash (si problèmes)
```bash
idf.py erase-flash
idf.py build flash monitor
```

---

## 🔍 Vérifications Post-Flash

### 1. Logs de Démarrage
Vous devriez voir dans le monitor:
```
[MAIN_APP] === DÉMARRAGE SYSTÈME MULTI-CAPTEURS ===
[MAIN_APP] 1/3 Init réseau...
[MAIN_APP] 2/3 Init accéléromètre BMA400...
[MAIN_APP] 3/3 Init capteur cardiaque MAX86150...
```

### 2. WiFi Connecté
```
[NETWORK] ✓ Connecté ! IP: 192.168.X.XX
```
⚠️ **Si ne se connecte pas**: Vérifier SSID/password

### 3. Capteurs OK
```
[MAIN_APP] ✓ BMA400 OK
[MAIN_APP] ✓ MAX86150 OK
```
⚠️ **Si erreur**: Vérifier branchements I2C

### 4. Tâches Lancées
```
[MAIN_APP] === LANCEMENT DES TÂCHES ===
[MAIN_APP] ✓ Système opérationnel !
```

### 5. Données Envoyées
```
[MAIN_APP] [1] BPM=72.5 IR=98432 ECG=12345 | ACC[0.01,-0.03,1.00]
```

---

## 📡 Vérification Raspberry

### Lancer le récepteur
```bash
python3 raspberry_receiver.py
```

### Vérifier réception
Vous devriez voir:
```
[14:32:45] Pkt#1 from 192.168.X.XX
  ❤️  BPM: 72.5 | IR: 98432 | ECG: 12345
  📊 ACC: X=0.012g Y=-0.034g Z=1.002g
```

### Si pas de données
```bash
# Vérifier que le port UDP est ouvert
sudo netstat -ulnp | grep 3333

# Écouter manuellement
nc -ul 3333
# Devrait afficher les JSON bruts
```

---

## 🎯 Test Fonctionnel

### Test Accéléromètre
1. ESP32 à plat → Z ≈ 1.0g
2. ESP32 vertical → X ou Y ≈ 1.0g
3. Secouer l'ESP32 → Valeurs variables

### Test Capteur Cardiaque
1. Sans doigt → BPM = 0, IR < 50000
2. **Placer doigt sur capteur** → IR > 50000
3. Attendre 10 secondes → BPM entre 40-180

---

## 🐛 Si Problèmes

### Erreur de compilation
```bash
# Nettoyer le build
idf.py fullclean
idf.py build
```

### Erreur de flash
```bash
# Vérifier le port
idf.py --port /dev/ttyUSB0 flash
# ou sur Windows:
idf.py --port COM3 flash
```

### Watchdog / Crash
```bash
# Activer logs debug
idf.py menuconfig
# → Component config → Log output → Debug
```

### Problème WiFi persistant
```bash
# Effacer NVS (config WiFi stockée)
idf.py erase-flash
idf.py flash monitor
```

---

## 📊 Logs Utiles

### Capturer les logs
```bash
idf.py monitor > logs.txt 2>&1
```

### Filtrer les erreurs
```bash
idf.py monitor | grep -E "ERROR|WARN"
```

### Voir seulement les données
```bash
idf.py monitor | grep -E "BPM|ACC"
```

---

## ✅ Validation Finale

| Test | Résultat |
|------|----------|
| Build sans erreur | ⬜ |
| Flash réussi | ⬜ |
| WiFi connecté | ⬜ |
| BMA400 détecté | ⬜ |
| MAX86150 détecté | ⬜ |
| Données ACC valides | ⬜ |
| BPM détecté (doigt) | ⬜ |
| UDP reçu Raspberry | ⬜ |

**Tous les tests passent ?** 🎉 **Système opérationnel !**

---

## 🚀 Prochaines Étapes

1. Laisser tourner 5 minutes pour vérifier stabilité
2. Tester script avancé: `python3 raspberry_receiver_advanced.py`
3. Analyser les données CSV générées
4. Personnaliser selon vos besoins

---

**Bon flash ! ⚡**
