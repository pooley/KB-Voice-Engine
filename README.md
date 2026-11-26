# KlubBot Voice Engine

Moteur de voix de robot pour le stream : un seul filtre qui transforme une source audio (micro, TTS…)
en voix de robot, avec des presets choisis avant le stream. Premier preset : **KlubBot Original**.

Le son se trouve entièrement dans un cœur C++ portable, sans dépendance. Chaque logiciel hôte n'a
qu'une couche mince autour de ce cœur.

## Organisation

| Dossier | Contenu | Licence |
|---|---|---|
| [`core/`](core/) | cœur DSP : modules, chaîne, presets | MIT |
| [`cli/`](cli/) | `klubbot-render` : traite un fichier WAV avec le moteur | MIT |
| [`tests/`](tests/) | tests du cœur | MIT |
| [`obs/`](obs/) | filtre audio OBS natif | GPL v2 ou ultérieure |

Tout le dépôt est sous licence MIT ([LICENSE](LICENSE)), sauf `obs/`, sous GPL v2 ou ultérieure
([obs/LICENSE](obs/LICENSE)) parce qu'il s'appuie sur libobs.

## Règles du cœur

- Aucune allocation, aucun verrou, aucune entrée-sortie dans le traitement : utilisable en temps réel
  dans n'importe quel hôte.
- La sortie ne dépend pas de la façon dont l'hôte découpe l'audio en blocs, et un même départ donne
  toujours le même rendu. Les tests le vérifient au bit près.
- Les réglages changent sans clic (lissage échantillon par échantillon).

## Modules

| Module | État |
|---|---|
| Hauteur et correction : transposition à formants réglables, correction vers des notes ou monotone | fait |
| Compresseur à courbe libre | fait |
| Filtre (passe-haut, passe-bas, passe-bande, cloche) | fait |
| Modulateur en anneau | fait |
| Résonateur en peigne | fait |

## Construire

Windows, avec Visual Studio 2022 Build Tools et CMake :

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

Le filtre OBS se construit à part : voir [obs/README.md](obs/README.md).

## Fichiers audio de test

Les fichiers audio de test restent hors du dépôt (voir [.gitignore](.gitignore)).
