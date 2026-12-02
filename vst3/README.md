# Plugin VST3

Le moteur de KB Voice Engine en plugin VST3, pour les logiciels audio (Audacity 4 par exemple). En construction pour
la version 0.3.0 : pour l'instant, le preset KlubBot Original, sans réglages ni interface.

## Construire (Windows)

```
cmake -S . -B build/vst3 -DKBVE_BUILD_VST3=ON
cmake --build build/vst3 --config Release
ctest --test-dir build/vst3 -C Release
```

- Le SDK VST3 de Steinberg (licence MIT depuis la version 3.8) est récupéré à la configuration, à une version fixée
  (3.8.1, par l'empreinte de son commit) ; il faut Git et une connexion. L'interface graphique (VSTGUI) viendra plus
  tard.
- Le plugin est le dossier `build/vst3/VST3/Release/KB Voice Engine.vst3`. Pour l'essayer, le copier dans
  `C:\Program Files\Common Files\VST3` (la compilation ne l'y installe pas : il faudrait les droits
  d'administrateur).
- Après chaque compilation, le `validator` du SDK vérifie le plugin ; `ctest` le relance.

## Identité

Le plugin se présente comme « KB Voice Engine » (fabricant « KB Voice Engine », catégorie Fx / Vocals). Ses deux
identifiants de classe (`src/Ids.h`) sont fixés pour toujours : un logiciel audio retrouve par eux le plugin d'un
projet enregistré.

Licence MIT, comme le cœur. VST est une marque déposée de Steinberg Media Technologies GmbH.
