# 🚀 Démarrage Rapide - 5 minutes

## ✅ Prérequis
- [ ] ESP32-C6 branché
- [ ] BMA400 connecté (SDA=4, SCL=5)
- [ ] MAX86150 connecté (SDA=6, SCL=7)
- [ ] Raspberry Pi sur le même réseau WiFi

## 📝 Étape 1: Configuration WiFi (30 sec)

Ouvrir [main/network_manager.h](main/network_manager.h) et modifier:

```c
#define WIFI_SSID      "VotreSSID"           // ← Votre réseau WiFi
#define WIFI_PASS      "VotreMotDePasse"     // ← Votre mot de passe
#define RASPBERRY_IP   "192.168.X.XXX"       // ← IP de votre Raspberry Pi
```

💡 **Comment trouver l'IP de votre Raspberry ?**
```bash
# Sur la Raspberry Pi, taper:
hostname -I
```

## 🔨 Étape 2: Compilation et Flash (2 min)

### Option A: Ligne de commande
```bash
idf.py build flash monitor
```

### Option B: VS Code avec ESP-IDF
1. Appuyer sur `Ctrl+E` (ou Cmd+E sur Mac)
2. Choisir **"ESP-IDF: Build, Flash and Monitor"**

## 🖥️ Étape 3: Lancer le récepteur Raspberry (30 sec)

```bash
# Sur la Raspberry Pi
python3 raspberry_receiver.py
```

Vous devriez voir:
```
=== Récepteur UDP démarré ===
Écoute sur 0.0.0.0:3333
En attente de données...
```

## 🎉 Étape 4: Vérification

Attendez 10-20 secondes. Vous devriez voir sur la **Raspberry**:

```
[14:32:45] Pkt#1 from 192.168.X.XX
  ❤️  BPM: 72.5 | IR: 98432 | ECG: 12345
  📊 ACC: X=0.012g Y=-0.034g Z=1.002g
```

Et sur l'**ESP32** (monitor):
```
[NETWORK] ✓ Connecté ! IP: 192.168.X.XX
[MAIN_APP] ✓ Système opérationnel !
[MAIN_APP] [1] BPM=72.5 IR=98432 ECG=12345 | ACC[0.01,-0.03,1.00]
```

## ⚠️ Problèmes courants

### BPM reste à 0
➜ **Placez votre doigt sur le capteur MAX86150** (la LED doit être visible)

### Pas de données UDP
➜ Vérifier que ESP32 et Raspberry sont sur le **même réseau WiFi**

### WiFi ne connecte pas
➜ Vérifier le SSID/password dans `network_manager.h`

### Erreur I2C
➜ Vérifier les **branchements SDA/SCL** (peut-être inversés)

---

## 📚 Pour aller plus loin

- **Configuration détaillée**: [CONFIGURATION.md](CONFIGURATION.md)
- **Architecture système**: [ARCHITECTURE.txt](ARCHITECTURE.txt)
- **Documentation complète**: [README.md](README.md)

---

**Bon projet ! 🎯**
