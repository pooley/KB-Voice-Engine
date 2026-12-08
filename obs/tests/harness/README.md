# Banc de test du filtre OBS

Charge le vrai module compilé dans le moteur d'OBS, sans interface, et rejoue les gestes d'un utilisateur dans la
fenêtre des réglages : choix des presets, curseurs, boutons (Annuler, Enregistrer, Créer, Supprimer), mode avancé,
bouton « Défauts » d'OBS, « Réglages précédents », export et import de presets (par les appels du filtre, sans les
fenêtres de choix de fichier), aller-retour des réglages en JSON. Il vérifie l'état après chaque geste et dit
« Tout est bon (N vérifications) » ou liste les échecs.

Hors de la compilation par défaut (il lui faut le moteur d'OBS pour tourner) et hors de `ctest`.

## Compiler (Windows)

Dans `obs/` :

```
cmake --preset windows-x64 -DKBVE_BUILD_OBS_HARNESS=ON
cmake --build --preset windows-x64 --target kbve-obs-harness
```

## Lancer

À lancer dans `obs/`. Le moteur d'OBS (`obs.dll`) doit être dans le `PATH` : celui d'une installation d'OBS 31 suffit
(`C:\Program Files\obs-studio\bin\64bit`). Le dossier `data` à donner est celui de `rundir`, qui réunit les textes du
filtre et ceux du moteur (pas `obs/data`). Le dossier de configuration doit être vide, et neuf à chaque passage : le
banc y écrit ses presets et ses exports, puis compte ce qu'il y trouve (la configuration de l'utilisateur n'est jamais
touchée). Les chemins peuvent être relatifs, écrits avec `\` comme avec `/`.

```
$env:PATH = "C:\Program Files\obs-studio\bin\64bit;$env:PATH"
.\build_x64\RelWithDebInfo\kbve-obs-harness.exe build_x64\RelWithDebInfo\kb-voice-engine.dll build_x64\rundir\RelWithDebInfo\kb-voice-engine <dossier vide>
```

Le banc sert aussi à vérifier un zip de version : on le lance sur la DLL et le dossier `data` décompressés.
