# Script de nettoyage (optionnel)

## Fichiers obsolètes

Les fichiers suivants ne sont plus utilisés dans la nouvelle architecture:
- `main/wifi_manager.c` (remplacé par `network_manager.c`)
- `main/wifi_manager.h` (remplacé par `network_manager.h`)

## Option 1: Les supprimer

```bash
# Depuis la racine du projet
rm main/wifi_manager.c main/wifi_manager.h
```

## Option 2: Les garder en backup

```bash
# Créer un dossier backup
mkdir -p backup
mv main/wifi_manager.c main/wifi_manager.h backup/
```

## ⚠️ Important

Ces fichiers sont encore référencés dans `main/CMakeLists.txt` mais ce n'est pas un problème car CMake compile tous les fichiers listés. Si vous voulez nettoyer complètement:

```cmake
# Avant (dans main/CMakeLists.txt):
idf_component_register(SRCS "network_manager.c" "heart_sensor.c" "wifi_manager.c" "bma400_driver.c" "main.c"
                    INCLUDE_DIRS ".")

# Après (optionnel):
idf_component_register(SRCS "network_manager.c" "heart_sensor.c" "bma400_driver.c" "main.c"
                    INCLUDE_DIRS ".")
```

## Note

**Vous n'êtes pas obligé de supprimer ces fichiers**. Ils ne gênent pas le fonctionnement du nouveau système car ils ne sont plus importés nulle part dans le code.
