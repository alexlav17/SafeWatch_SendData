# Système de Détection d'Anomalies

## Vue d'ensemble
Le système de détection d'anomalies surveille en temps réel les données cardiaques et l'accéléromètre pour détecter:
- **Anomalies cardiaques**: Rythme cardiaque anormal (bradycardie/tachycardie)
- **Anomalies de mouvement**: Chutes détectées par accéléromètre

## Architecture

### 1. Fichiers
- **`anomaly_detector.h`**: Définitions des seuils et prototypes
- **`anomaly_detector.c`**: Implémentation complète
- **`main.c`**: Intégration dans la boucle principale

### 2. Composants matériels
| Composant | GPIO | Description |
|-----------|------|-------------|
| Buzzer | GPIO15 | Alarme sonore (400ms périodique) |
| Bouton BOOT | GPIO9 | Annulation d'alerte (appui = fausse alarme) |
| Capteur cardiaque | GPIO3 | Mesure BPM |
| BMA400 | GPIO4/5 | Détection de chutes |

## Seuils de détection

### Anomalies cardiaques
| Condition | Seuil | Gravité |
|-----------|-------|---------|
| Bradycardie normale | BPM < 45 | Avertissement |
| Bradycardie critique | BPM < 35 | Critique |
| Tachycardie normale | BPM > 120 | Avertissement |
| Tachycardie critique | BPM > 150 | Critique |

**Note**: Détection uniquement si doigt détecté (`g_finger_detected == true`)

### Anomalies de mouvement
| Condition | Seuil | Gravité |
|-----------|-------|---------|
| Chute détectée | Accélération > 2.5g | Critique |

Calcul: `magnitude = sqrt(x² + y² + z²)`

## Flux de détection

```
┌─────────────────────────────────────────────────────────────┐
│ task_network_sender (10Hz)                                  │
│                                                              │
│ 1. Vérifier anomalie cardiaque                              │
│    anomaly_detect_cardiac(g_bpm, g_finger_detected)         │
│                                                              │
│ 2. Vérifier anomalie de mouvement                           │
│    anomaly_detect_movement(g_acc_x, g_acc_y, g_acc_z)       │
│                                                              │
│ 3. Si anomalie détectée → anomaly_signal(&anomaly_data)     │
│    (envoie données dans queue vers anomaly_monitor_task)    │
│                                                              │
│ 4. Vérifier état alerte: is_alert = anomaly_is_alert_active()│
│                                                              │
│ 5. Envoyer données réseau avec flag alerte                  │
│    network_send_data(bpm, signal, x, y, z, is_alert)        │
└─────────────────────────────────────────────────────────────┘
                            ↓
┌─────────────────────────────────────────────────────────────┐
│ anomaly_monitor_task (priorité 4)                           │
│                                                              │
│ 1. Attendre anomalie dans queue (xQueueReceive)             │
│                                                              │
│ 2. Démarrer buzzer (400ms ON/OFF périodique)                │
│                                                              │
│ 3. Activer flag alerte (alert_active = true)                │
│                                                              │
│ 4. ATTENDRE 5 SECONDES                                      │
│    while (elapsed < 5000ms && !alert_cancelled)             │
│        vTaskDelay(100ms)                                     │
│                                                              │
│ 5. SI bouton BOOT appuyé pendant ces 5s                     │
│    → alert_cancelled = true                                 │
│    → Arrêter buzzer                                          │
│    → Log "Alerte annulée par utilisateur"                   │
│                                                              │
│ 6. SINON après 5 secondes                                   │
│    → ENVOYER SMS au +33659826430                            │
│    → Log message d'alerte critique                          │
│                                                              │
│ 7. Arrêter buzzer                                            │
│                                                              │
│ 8. Désactiver flag alerte (alert_active = false)            │
│                                                              │
│ 9. Retour à l'étape 1 (attente prochaine anomalie)          │
└─────────────────────────────────────────────────────────────┘
```

## Interruption matérielle

### Bouton BOOT (GPIO9)
```c
// ISR déclenchée sur front descendant (appui bouton)
void IRAM_ATTR button_isr_handler(void* arg) {
    alert_cancelled = true;  // Flag atomique
}
```

**Note**: Utilise `IRAM_ATTR` pour exécution en RAM (performances ISR)

## Timer buzzer

```c
// Timer périodique 400ms (200ms ON, 200ms OFF)
esp_timer_create_args_t buzzer_timer_cfg = {
    .callback = buzzer_timer_callback,
    .name = "buzzer_timer"
};
```

### Callback
```c
void buzzer_timer_callback(void* arg) {
    static bool buzzer_state = false;
    buzzer_state = !buzzer_state;
    gpio_set_level(BUZZER_GPIO, buzzer_state);  // Toggle
}
```

## Format réseau

### Paquet normal
```json
{
  "bpm": 75.0,
  "signal": 2048,
  "acc_x": 0.12,
  "acc_y": -0.23,
  "acc_z": 0.98,
  "alert": false
}
```

### Paquet en alerte
```json
{
  "bpm": 160.5,
  "signal": 2048,
  "acc_x": 0.12,
  "acc_y": -0.23,
  "acc_z": 0.98,
  "alert": true   ← Serveur doit stocker séparément
}
```

**Important**: Le flag `"alert": true` persiste tant que `anomaly_is_alert_active()` retourne `true`, c'est-à-dire pendant la fenêtre de 5 secondes d'attente + jusqu'à la résolution de l'anomalie.

## Logs caractéristiques

### Détection d'anomalie
```
🚨 ANOMALIE DÉTECTÉE: Tachycardie (BPM: 165.3)
🔊 Démarrage buzzer...
⏱️ Attente 5 secondes pour annulation...
```

### Annulation par bouton
```
✋ Bouton appuyé - Annulation en cours...
✓ Alerte annulée par utilisateur
🔇 Arrêt buzzer
```

### Confirmation SMS
```
📱 ALERTE NON ANNULÉE - Envoi SMS
📲 SMS envoyé à +33659826430
Message: "ALERTE Tachycardie détectée (BPM: 165.3)"
```

### Paquet réseau avec alerte
```
🌐 🚨 Envoi paquet ALERTE: {"bpm":165.3,"signal":2048,"alert":true}
```

## Initialisation

### Dans app_main()
```c
// 4. Initialisation détecteur d'anomalies
ESP_LOGI(TAG, "4/4 Init détecteur d'anomalies...");
if (anomaly_detector_init() != ESP_OK) {
    ESP_LOGE(TAG, "⚠ Erreur init anomaly detector");
} else {
    ESP_LOGI(TAG, "✓ Anomaly detector OK");
}

// ...après création des autres tâches...

// Démarrer la tâche de monitoring d'anomalies
ESP_LOGI(TAG, ">>> Démarrage task_anomaly_monitor...");
if (anomaly_detector_start_task() == ESP_OK) {
    ESP_LOGI(TAG, "✓ Anomaly monitor task OK");
}
```

## Gestion mémoire

### Taille de stack
- **anomaly_monitor_task**: 4096 bytes (défini dans `anomaly_detector.c`)
- Queue anomalies: 5 éléments × sizeof(anomaly_data_t) = 80 bytes

### Priorités FreeRTOS
| Tâche | Priorité | Raison |
|-------|----------|--------|
| task_accelerometer | 5 | Haute (100Hz, données critiques) |
| task_heart_sensor | 5 | Haute (100Hz, données critiques) |
| anomaly_monitor_task | 4 | Moyenne-haute (alerte urgente) |
| task_network_sender | 3 | Moyenne (peut tolérer délai) |

## Tests recommandés

### Test 1: Chute simulée
1. Laisser l'ESP32 tomber d'une hauteur de 20cm
2. Vérifier: Buzzer activé immédiatement
3. Appuyer sur BOOT dans les 5s
4. Vérifier: Buzzer arrêté, log "Alerte annulée"

### Test 2: Bradycardie simulée
1. Modifier temporairement `g_bpm = 30.0` dans le code
2. Vérifier: Buzzer + log "Bradycardie critique"
3. Laisser passer 5s sans appuyer
4. Vérifier: Log "SMS envoyé"

### Test 3: Réseau avec alerte
1. Déclencher anomalie
2. Capturer paquet UDP sur Raspberry
3. Vérifier: `"alert": true` présent dans JSON

## TODO: Côté serveur Raspberry

### 1. Détection paquet alerte
```python
import json

data = json.loads(udp_packet)
if data.get('alert') == True:
    # Stocker dans base anomalies
    save_anomaly_to_db(data)
    # Notification web
    socketio.emit('anomaly_alert', data)
```

### 2. Base de données séparée
```sql
CREATE TABLE anomalies (
    id INTEGER PRIMARY KEY,
    timestamp DATETIME,
    bpm REAL,
    signal INTEGER,
    acc_x REAL,
    acc_y REAL,
    acc_z REAL,
    anomaly_type TEXT,  -- 'cardiac' ou 'fall'
    severity TEXT       -- 'warning' ou 'critical'
);
```

### 3. Envoi SMS
```python
# Utiliser API Twilio ou OVH
from twilio.rest import Client

def send_sms(phone, message):
    client = Client(account_sid, auth_token)
    client.messages.create(
        to=phone,
        from_=twilio_number,
        body=message
    )
```

## Notes importantes

### Faux positifs
- **Capteur cardiaque**: Vérifier `g_finger_detected` avant alarme
- **Chutes**: Seuil 2.5g peut se déclencher en transport (voiture, train)
- **Solution**: Fenêtre de 5s permet annulation manuelle

### Batterie
- **Buzzer**: Consommation élevée (~100mA)
- **Solution**: Utiliser transistor pour commutation (préserver batterie ESP32)

### Délai réseau
- Les paquets `"alert": true` sont envoyés à 10Hz (100ms)
- Le serveur peut recevoir 50 paquets d'alerte pendant la fenêtre de 5s
- **Optimisation serveur**: Détecter début/fin d'alerte, ne stocker qu'une fois

## Dépannage

### Buzzer ne sonne pas
1. Vérifier GPIO15 configuré en sortie
2. Mesurer tension sur GPIO15 (doit alterner 0V/3.3V)
3. Vérifier transistor si utilisé (NPN sur base)

### Bouton ne répond pas
1. Vérifier GPIO9 configuré en entrée avec pull-up
2. Tester continuité bouton (multimètre)
3. Vérifier ISR enregistrée: `gpio_isr_handler_add()`

### Anomalies non détectées
1. Vérifier logs: "🚨 ANOMALIE DÉTECTÉE"
2. Tester manuellement: `g_bpm = 200` dans code
3. Vérifier queue non pleine: `uxQueueMessagesWaiting()`

### SMS non envoyés
1. **Actuellement**: Fonction `send_sms()` dans `anomaly_detector.c` log seulement
2. **À implémenter**: API Twilio/OVH côté ESP32 ou déléguer au serveur Raspberry
3. **Recommandation**: Déléguer au serveur (ESP32 envoie UDP `"alert":true`, serveur gère SMS)
