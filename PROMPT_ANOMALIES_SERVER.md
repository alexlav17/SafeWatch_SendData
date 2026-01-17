# 🚨 PROMPT SERVEUR - DÉTECTION ET CLASSIFICATION DES ANOMALIES

## 📡 Format JSON reçu de l'ESP32

```json
{
  "bpm": 75.0,
  "signal": 3750,
  "acc_x": 0.05,
  "acc_y": -0.02,
  "acc_z": 0.98,
  "alert": true,
  "anomaly_type": "FALL_CRITICAL",
  "anomaly_severity": "CRITICAL",
  "signal_valid": true,
  "bpm_valid": true,
  "signal_quality": 0.95,
  "sqi_state": "TRACKING"
}
```

## 🔴 ANOMALIES GRAVES (CRITICAL) - Intervention immédiate requise

### 1. FALL_CRITICAL - Chute grave avec immobilité
**Critères de détection :**
- Accélération initiale > 2.5g (chute détectée)
- Surveillance 5 secondes après la chute
- **>80% d'immobilité** pendant ces 5 secondes (variation < 0.15g)
- BPM anormal ou absent

**Signification :** Personne inconsciente au sol après une chute

**Action serveur :**
- 🚨 **ALERTE MAXIMALE**
- Appeler immédiatement les secours
- Notifier contacts d'urgence
- Enregistrer position GPS si disponible

---

### 2. CONVULSION - Convulsion détectée
**Critères de détection :**
- Accélération initiale > 2.5g (chute détectée)
- Surveillance 5 secondes après la chute
- **>60% de micro-mouvements** pendant ces 5 secondes (variation 0.05g-0.3g)
- Tremblements/spasmes caractéristiques

**Signification :** Personne en convulsion au sol

**Action serveur :**
- 🚨 **ALERTE MAXIMALE**
- Appeler immédiatement les secours (urgence médicale)
- Notifier contacts d'urgence
- Signaler "convulsion en cours"

---

### 3. FALL_DETECTED - Chute simple
**Critères de détection :**
- Accélération > 2.5g
- Détection initiale de chute

**Signification :** Chute détectée, surveillance active pendant 5s

**Action serveur :**
- ⚠️ **ALERTE MODÉRÉE IMMÉDIATE**
- Attendre l'analyse post-chute (5 secondes)
- Si pas de mise à jour → escalader en CRITICAL

---

### 4. BPM_CRITICAL_LOW - Bradycardie sévère
**Critères de détection :**
- BPM < 35 battements/minute
- Signal BPM valide (`bpm_valid: true`)

**Signification :** Fréquence cardiaque dangereusement basse

**Action serveur :**
- 🚨 **ALERTE CRITIQUE**
- Notifier contacts d'urgence
- Suggérer assistance médicale

---

### 5. BPM_CRITICAL_HIGH - Tachycardie sévère
**Critères de détection :**
- BPM > 150 battements/minute
- Signal BPM valide (`bpm_valid: true`)

**Signification :** Fréquence cardiaque dangereusement élevée

**Action serveur :**
- 🚨 **ALERTE CRITIQUE**
- Notifier contacts d'urgence
- Vérifier activité physique (acc élevée = normal)

---

## 🟡 ANOMALIES MODÉRÉES (MODERATE) - Surveillance renforcée

### 1. DIFFICULTY_STANDING - Difficulté à se relever
**Critères de détection :**
- Accélération initiale > 2.5g (chute détectée)
- Surveillance 5 secondes après la chute
- **>40% de mouvements brusques** (variation > 0.6g)
- Chutes multiples ou difficultés à se stabiliser

**Signification :** Personne essaie de se relever mais avec difficulté

**Action serveur :**
- ⚠️ **ALERTE MODÉRÉE**
- Notification contacts (non-urgent)
- Proposer assistance
- Surveiller évolution

---

### 2. BPM_LOW - Bradycardie légère
**Critères de détection :**
- BPM < 50 battements/minute
- Signal BPM valide (`bpm_valid: true`)

**Signification :** Fréquence cardiaque un peu basse

**Action serveur :**
- ℹ️ **INFORMATION**
- Log pour suivi médical
- Pas d'alerte immédiate

---

## ✅ PAS D'ANOMALIE (NONE)

**Critères :**
- `anomaly_type: "NONE"`
- `anomaly_severity: "NONE"`
- `alert: false`

**Action serveur :**
- Stockage des données normales
- Monitoring passif

---

## 📊 LOGIQUE DE CLASSIFICATION CÔTÉ SERVEUR

### Algorithme de décision :

```python
def classifier_anomalie(data):
    severity = data['anomaly_severity']
    anomaly_type = data['anomaly_type']
    
    # ANOMALIES GRAVES - Intervention immédiate
    if severity == "CRITICAL":
        if anomaly_type == "FALL_CRITICAL":
            return {
                "niveau": "GRAVE",
                "action": "URGENCE_MAXIMALE",
                "message": "Chute avec immobilité - Personne inconsciente",
                "delai_intervention": 0  # Immédiat
            }
        
        elif anomaly_type == "CONVULSION":
            return {
                "niveau": "GRAVE",
                "action": "URGENCE_MEDICALE",
                "message": "Convulsion détectée après chute",
                "delai_intervention": 0  # Immédiat
            }
        
        elif anomaly_type == "FALL_DETECTED":
            return {
                "niveau": "GRAVE",
                "action": "SURVEILLANCE_ACTIVE",
                "message": "Chute détectée - Analyse en cours (5s)",
                "delai_intervention": 5  # Attendre analyse
            }
        
        elif anomaly_type in ["BPM_CRITICAL_LOW", "BPM_CRITICAL_HIGH"]:
            return {
                "niveau": "GRAVE",
                "action": "ALERTE_MEDICALE",
                "message": f"BPM critique: {data['bpm']} bpm",
                "delai_intervention": 10  # 10 secondes
            }
    
    # ANOMALIES MODÉRÉES - Surveillance
    elif severity == "MODERATE":
        if anomaly_type == "DIFFICULTY_STANDING":
            return {
                "niveau": "MODERE",
                "action": "ASSISTANCE_SUGGEREE",
                "message": "Difficulté à se relever - Chutes multiples",
                "delai_intervention": 30  # 30 secondes
            }
        
        elif anomaly_type == "BPM_LOW":
            return {
                "niveau": "MODERE",
                "action": "INFORMATION",
                "message": "BPM légèrement bas",
                "delai_intervention": None  # Pas d'intervention
            }
    
    # Pas d'anomalie
    else:
        return {
            "niveau": "NORMAL",
            "action": "MONITORING",
            "message": "Données normales",
            "delai_intervention": None
        }
```

---

## 🔔 SYSTÈME DE NOTIFICATION

### Niveaux d'urgence :

1. **GRAVE (CRITICAL)** :
   - SMS immédiat aux contacts d'urgence
   - Appel téléphonique automatique
   - Notification push avec son d'alerte
   - Email aux soignants

2. **MODÉRÉ (MODERATE)** :
   - Notification push silencieuse
   - Email informatif
   - Enregistrement dans l'historique

3. **NORMAL (NONE)** :
   - Stockage base de données
   - Pas de notification

---

## 📈 EXEMPLES DE SCÉNARIOS

### Scénario 1 : Chute grave
```
t=0s   : {"anomaly_type": "FALL_DETECTED", "anomaly_severity": "CRITICAL"}
         → Chute détectée, surveillance active

t=5s   : {"anomaly_type": "FALL_CRITICAL", "anomaly_severity": "CRITICAL"}
         → Personne immobile → APPELER SECOURS
```

### Scénario 2 : Convulsion
```
t=0s   : {"anomaly_type": "FALL_DETECTED", "anomaly_severity": "CRITICAL"}
         → Chute détectée, surveillance active

t=5s   : {"anomaly_type": "CONVULSION", "anomaly_severity": "CRITICAL"}
         → Convulsion → URGENCE MÉDICALE
```

### Scénario 3 : Difficulté à se relever (MODÉRÉ)
```
t=0s   : {"anomaly_type": "FALL_DETECTED", "anomaly_severity": "CRITICAL"}
         → Chute détectée, surveillance active

t=5s   : {"anomaly_type": "DIFFICULTY_STANDING", "anomaly_severity": "MODERATE"}
         → Mouvements brusques répétés → Proposer assistance (non-urgent)
```

### Scénario 4 : Personne se relève normalement
```
t=0s   : {"anomaly_type": "FALL_DETECTED", "anomaly_severity": "CRITICAL"}
         → Chute détectée, surveillance active

t=5s   : {"anomaly_type": "NONE", "anomaly_severity": "NONE"}
         → Personne s'est relevée → Fausse alerte, pas d'action
```

---

## 🎯 PRIORITÉS D'AFFICHAGE SERVEUR

### Dashboard principal :

1. **Zone CRITIQUE** (rouge) :
   - FALL_CRITICAL
   - CONVULSION
   - BPM_CRITICAL_LOW/HIGH

2. **Zone SURVEILLANCE** (orange) :
   - DIFFICULTY_STANDING
   - BPM_LOW

3. **Zone NORMALE** (vert) :
   - Données normales

### Historique :
- Toutes les anomalies avec timestamp
- Graphiques BPM + accélération
- Timeline des événements

---

## 💡 RECOMMANDATIONS SERVEUR

1. **Toujours vérifier `bpm_valid` et `signal_valid`** avant de traiter les anomalies cardiaques
2. **Logger tous les événements** pour analyse post-incident
3. **Implémenter un système de confirmation** pour les alertes CRITICAL (éviter fausses alertes)
4. **Délai de 5 secondes** après FALL_DETECTED avant d'escalader
5. **Afficher la sévérité** visuellement (couleurs, icônes)
