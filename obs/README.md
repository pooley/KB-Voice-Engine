# Filtre OBS « KlubBot Voice Engine »

Filtre audio natif pour OBS Studio, autour du cœur du moteur ([`../core/`](../core/)). Construit à partir
du modèle officiel [obsproject/obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate)
(dossier `cmake/`, `CMakePresets.json`). Licence : GPL v2 ou ultérieure ([LICENSE](LICENSE)).

## Construire (Windows)

Prérequis : Visual Studio 2022 Build Tools (C++, SDK Windows 10.0.22621), CMake 3.28 ou plus récent.

```
cmake --preset windows-x64
cmake --build --preset windows-x64
```

La première configuration télécharge les sources d'OBS 31.1.1 et ses dépendances précompilées, toutes
vérifiées par empreinte SHA-256 ([buildspec.json](buildspec.json)), puis compile la partie d'OBS dont le
plugin a besoin. Le plugin construit avec OBS 31.1.1 fonctionne avec les versions plus récentes.

## Installer

```
cmake --install build_x64 --config RelWithDebInfo
```

Le plugin s'installe dans `C:\ProgramData\obs-studio\plugins\klubbot-voice-engine\`. Redémarre OBS pour le
charger.

## Utiliser

Dans les filtres d'une source audio : **+** → **KlubBot Voice Engine**.

- **Preset** : KlubBot Original (d'autres viendront).
- **Hauteur et correction**, **Compresseur**, **Coupe-bas**, **Modulateur en anneau**, **Résonateur** : active ou
  coupe chaque module, sans clic.

Latence : environ 24 ms (OBS ne la compense pas, comme pour tout filtre audio).
