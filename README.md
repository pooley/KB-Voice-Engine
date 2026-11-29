# KB Voice Engine

Moteur de voix de robot pour le stream : un seul filtre qui transforme une source audio (micro, TTS…)
en voix de robot, à partir de presets que l'on peut retoucher et enregistrer.

Le son se trouve entièrement dans un cœur C++ portable, sans dépendance. Chaque logiciel hôte n'a
qu'une couche mince autour de ce cœur.

## Pourquoi ce plugin

KlubBot est mon "assistant" robot de stream. Sa voix sortait d'une chaîne de plusieurs plugins VST propriétaires,
réglés et empilés les uns derrière les autres. Je voulais m'en passer, et n'avoir qu'un seul plugin, libre,
qui fabrique à lui seul la voix de mon robot. C'est devenu ce moteur : d'abord la voix de KlubBot, puis
d'autres voix de robots, à essayer et à détourner.

## Les voix

| Preset | Voix | État |
|---|---|---|
| **KlubBot Original** | la voix de KlubBot | prête |
| **Roger Roger** | fantassin robot à la voix fine, droite, métallique et hachée | prête |
| Assistante douce | assistante numérique, voix douce et transformée | en cours |
| Centurion de chrome | guerrier mécanique à la voix grave, monocorde et bourdonnante | en cours |
| Exterminator | robot menaçant et théâtral, rauque et grésillant | en cours |
| GLaGLa | intelligence artificielle froide, à la diction chantée | en cours |
| AL | ordinateur de bord qui parle par l'interphone | en cours |
| MUR-e | petite créature électronique qui gazouille | en cours |

Et pour d'autres usages que les robots :

| Famille | Presets | État |
|---|---|---|
| Radio et téléphone | Vieille radio, Téléphone, Talkie-walkie, Mégaphone | nouveaux |
| Créatures | Alien, Géant, Lutin, Démon, Fantôme | nouveaux |
| Lieux | Écho de montagne, Stade, Cathédrale | nouveaux |
| Fun | Console 8 bits, Hélium, Fête foraine, DJ old school | nouveaux |

À part KlubBot Original et Roger Roger, les voix sont en cours de réglage (*work in progress*) : elles
fonctionnent, mais elles vont encore évoluer. Toutes sortent au même niveau : changer de preset ne fait pas
sauter le volume. Je mets le dépôt à jour rapidement avec les nouveautés.

Chaque preset est un point de départ : dans OBS, tous les réglages du moteur sont accessibles, et vos
propres réglages s'enregistrent comme presets personnels.

## Voir le son

Un panneau montre en direct ce que fait chaque module, pour comprendre ce que change un réglage plutôt que
de régler à l'aveugle. Les vues s'animent avec le son, mais chaque mouvement explique quelque chose : l'effet
d'un réglage sur la voix, son enveloppe, sa hauteur. Rien n'y est décoratif. La courbe du preset enregistré
reste en trace large et peu soutenue sous la courbe du réglage en cours ; dès qu'un réglage bouge, la
nouvelle courbe s'en écarte, recalculée sur les dernières secondes de voix.

Une vue par module : la **hauteur** (voix d'origine, voix produite, notes permises), le **compresseur**
(enveloppe avant et après, gain appliqué), le **coupe-bas** et le **filtre de bande** (courbe du filtre sur la
silhouette de la voix), le **résonateur** (pics de résonance sur les harmoniques de la voix), le **modulateur
en anneau** (la voix, la porteuse et leur produit, au ralenti), la **saturation** (courbe qui arrondit les
crêtes), le **bitcrusher** (les marches, au ralenti), l'**écho** (ses répétitions et leur extinction) et la
**réverbération** (sa courbe d'extinction) ; plus le **timbre** de toute la chaîne (spectre avant
et après, brillance chiffrée). Toutes partagent le même cadre : nom et état (en direct, en pause, pas de
signal, inactif), la même légende, quelques mesures clés, une phrase qui dit ce que fait le module ; le réglage
qu'on vient de bouger est expliqué avec son effet mesuré. Pensées pour un panneau étroit d'OBS (dès 320 px).

## Où en est le projet

- **Filtre OBS natif** (Windows) : disponible, voir [obs/README.md](obs/README.md). Mode simple par défaut (un
  preset, puis intensité, décalage de hauteur et volume) ; mode avancé pour régler chaque module.
- **Plugins autonomes** (VST3, puis d'autres formats) : en développement, pour utiliser le moteur dans n'importe quel logiciel audio.

## Vos retours

Le projet est jeune et vos retours m'intéressent : améliorations possibles, fonctionnalités souhaitées,
idées de voix de robot, presets à partager, bugs. Ouvrez une issue sur le dépôt ; toutes les idées sont
bienvenues.

Vous avez réglé une voix qui vous plaît, ou amélioré l'un des presets ? Proposez-la : je peux l'inclure
dans le plugin, comme nouveau preset ou comme correction d'un preset existant. Vos presets personnels sont
enregistrés dans le fichier `presets.json` du dossier de configuration d'OBS
(`%APPDATA%\obs-studio\plugin_config\kb-voice-engine\` sous Windows) : joignez-le à une issue, avec le
nom du preset et la voix qu'il doit évoquer.

## Organisation

| Dossier | Contenu | Licence |
|---|---|---|
| [`core/`](core/) | cœur DSP : modules, chaîne, presets | MIT |
| [`viz/`](viz/) | vues des modules : ce que fait chaque traitement, dessiné en direct, sans bibliothèque graphique | MIT |
| [`cli/`](cli/) | `kbve-render` : traite un fichier WAV avec le moteur | MIT |
| [`tests/`](tests/) | tests du cœur et des vues | MIT |
| [`obs/`](obs/) | filtre audio OBS natif et son panneau d'affichage | GPL v2 ou ultérieure |

Tout le dépôt est sous licence MIT ([LICENSE](LICENSE)), sauf `obs/`, sous GPL v2 ou ultérieure
([obs/LICENSE](obs/LICENSE)) parce qu'il s'appuie sur libobs.

## Règles du cœur

- Aucune allocation, aucun verrou, aucune entrée-sortie dans le traitement : utilisable en temps réel
  dans n'importe quel hôte.
- La sortie ne dépend pas de la façon dont l'hôte découpe l'audio en blocs, et un même départ donne
  toujours le même rendu. Les tests le vérifient au bit près.
- Les réglages changent sans clic (lissage échantillon par échantillon).
- Les mesures destinées aux vues passent par une file sans verrou : le traitement n'attend jamais
  l'affichage, et le son est le même avec ou sans panneau (vérifié au bit près).

## Modules

Dans l'ordre de la chaîne :

| Module | Rôle |
|---|---|
| Hauteur et correction | transposition à formants réglables ; correction vers des notes, voix monocorde, intonation amplifiée ou aplatie, une note par syllabe |
| Compresseur | compresseur à courbe libre |
| Coupe-bas | filtre passe-haut |
| Modulateur en anneau | porteuse fixe, ou qui suit la hauteur de la voix |
| Résonateur | résonance en peigne, sur toutes les harmoniques ou les impaires seulement |
| Saturation | saturation douce, asymétrique au besoin |
| Bitcrusher | fréquence d'échantillonnage et résolution réduites |
| Filtre de bande | bande passante, résonance et brillance |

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
