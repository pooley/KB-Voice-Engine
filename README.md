# KB Voice Engine

Moteur de voix pour le stream : un seul filtre qui transforme une source audio (micro, TTS…) en voix de
robot, mais aussi en vieille radio, en créature ou en annonceur de stade, ou qui nettoie simplement une voix pour la
diffusion, à partir de presets que l'on peut retoucher, enregistrer, exporter et importer. Chaque effet se voit en direct dans un panneau, pour comprendre ce que change un
réglage.

![Le panneau d'OBS : la vue Preset](docs/images/panneau/preset.png)

Le son se trouve entièrement dans un cœur C++ portable, sans dépendance. Chaque logiciel hôte n'a
qu'une couche mince autour de ce cœur.

## Installer dans OBS

Pour Windows 64 bits, avec OBS Studio 31 ou plus récent.

1. Téléchargez `kb-voice-engine-…-windows-x64.zip` sur la page
   [Releases](https://github.com/pooley/KB-Voice-Engine/releases).
2. OBS fermé, décompressez-le dans `C:\ProgramData\obs-studio\plugins\` : vous obtenez le dossier
   `C:\ProgramData\obs-studio\plugins\kb-voice-engine\`.
3. Relancez OBS. Dans les filtres d'une source audio (micro, TTS…) : **+** → **KB Voice Engine**.

Pour désinstaller, supprimez ce dossier `kb-voice-engine`.

## Pourquoi ce plugin

KlubBot est mon "assistant" robot de stream. Sa voix sortait d'une chaîne de plusieurs plugins VST propriétaires,
réglés et empilés les uns derrière les autres. Je voulais m'en passer, et n'avoir qu'un seul plugin, libre,
qui fabrique à lui seul la voix de mon robot. C'est devenu ce moteur : d'abord la voix de KlubBot, puis
d'autres voix de robots, à essayer et à détourner.

## Les voix

30 presets d'usine, rangés par famille comme dans OBS. Les voix créatives sortent toutes au même niveau :
changer de preset ne fait pas sauter le volume. Les voix de la famille Voix et parole, elles, gardent le niveau de
la voix d'origine.

### Voix et parole

| Preset | Ce qu'on entend |
|---|---|
| **Clean Speech** | Votre voix telle quelle, nettoyée pour la diffusion : grondements coupés, pointes tenues, sifflantes adoucies. |
| **Warm Voice** | Une voix plus chaleureuse et ronde, avec une légère saturation harmonique et une présence maîtrisée. |
| **Broadcast** | Une voix plus dense, stable et présente, comme à l'antenne. |
| **Soft Spoken** | Une voix douce et discrète, qui garde ses nuances ; aigus jamais agressifs. |
| **Clear & Present** | Une voix claire et présente, qui ressort du jeu et des autres sons. |

Je ne prétends pas détenir la recette universelle d'une bonne voix : ces cinq voix sont une **base collaborative
d'amélioration sonore**. Chacune a sa signature (la netteté, la chaleur, la densité, la douceur, la présence), mais
elles ont été réglées sur une voix de synthèse, et c'est avec vos micros, vos voix et vos oreilles qu'elles
deviendront justes. Vous en avez amélioré une, ou réglé la vôtre ? Envoyez-la (voir [Vos retours](#vos-retours)) :
je peux l'intégrer, ou faire évoluer les presets actuels.

### Robots

| Preset | Ce qu'on entend |
|---|---|
| **KlubBot Original** | La voix de KlubBot : synthétique, métallique et chantante. |
| **KlubBot Clear** | La voix de KlubBot, plus claire, plus présente et plus chantante. |
| **Assistante douce** | Une assistante numérique, douce, lisse et un peu chantante. |
| **Roger Roger** | Un fantassin robot à la voix fine, droite et hachée. |
| **Centurion de chrome** | Un guerrier mécanique, grave, monocorde et bourdonnant. |
| **Exterminator** | Un robot menaçant qui déclame, rauque et grésillant. |
| **GLaGLa** | Une intelligence artificielle froide, à la diction chantée. |
| **AL** | Un ordinateur de bord calme, qui parle par l'interphone. |
| **MUR-e** | Une petite créature électronique qui gazouille. |

### Radio et téléphone

| Preset | Ce qu'on entend |
|---|---|
| **Vieille radio** | Une voix nasillarde, comme sortie d'un vieux poste radio. |
| **Téléphone** | Une voix étroite et directe, comme au bout du fil. |
| **Talkie-walkie** | Une transmission radio serrée, saturée et granuleuse. |
| **Mégaphone** | Une annonce au mégaphone, criarde, en plein air. |

### Créatures

| Preset | Ce qu'on entend |
|---|---|
| **Alien** | Une voix étrange, dont la hauteur et le corps ne vont pas ensemble. |
| **Géant** | Une voix massive et profonde, qui remplit une caverne. |
| **Lutin** | Une petite voix vive, aiguë et sautillante. |
| **Démon** | Une voix abyssale, grave et rugueuse. |
| **Fantôme** | Une voix lointaine et sans émotion, qui flotte et résonne. |

### Lieux

| Preset | Ce qu'on entend |
|---|---|
| **Écho de montagne** | La voix renvoyée par la vallée, de plus en plus lointaine. |
| **Stade** | L'annonceur sur la sono d'un stade, avec l'écho des tribunes. |
| **Cathédrale** | Une voix sous les voûtes, longue et claire. |

### Fun

| Preset | Ce qu'on entend |
|---|---|
| **Console 8 bits** | Une voix de jeu vidéo rétro, en notes électroniques. |
| **Hélium** | Une voix très aiguë, comme après un ballon d'hélium. |
| **Fête foraine** | L'aboyeur de la fête foraine, sur les haut-parleurs du manège. |
| **DJ old school** | Une voix de radio FM, ronde, brillante, avec un peu d'écho. |

Chaque preset est un point de départ : dans OBS, tous les réglages du moteur sont accessibles, et vos
propres réglages s'enregistrent comme presets personnels. Un preset s'exporte dans un fichier `.kbvoice`, à
garder, à partager ou à importer sur une autre machine.

## Les effets

Dans l'ordre de la chaîne ; chacun peut être coupé, et un preset n'allume que ceux dont il a besoin. Le détail de
chaque effet, ses réglages, sa vue et les presets qui l'utilisent : **[docs/effets.md](docs/effets.md)**.

| Effet | Ce qu'il fait |
|---|---|
| [Hauteur et correction](docs/effets.md#hauteur-et-correction) | transpose la voix, formants réglables ; la ramène sur des notes, la rend monocorde, amplifie ou aplatit son intonation |
| [Compresseur](docs/effets.md#compresseur) | rapproche passages forts et faibles : nivellement de KlubBot, ou compression classique (seuil, taux) qui tient les pointes |
| [Coupe-bas](docs/effets.md#coupe-bas) | retire le grave : une voix plus légère |
| [Modulateur en anneau](docs/effets.md#modulateur-en-anneau) | multiplie la voix par une porteuse, fixe ou qui suit la voix : son métallique, synthétique |
| [Résonateur](docs/effets.md#résonateur) | fait sonner une fréquence et ses harmoniques : timbre métallique, voix « en boîte » |
| [Saturation](docs/effets.md#saturation) | arrondit les crêtes : chaleur, ou son rauque |
| [Bitcrusher](docs/effets.md#bitcrusher) | paliers et niveaux réduits : grain numérique des années 80 |
| [Filtre de bande](docs/effets.md#filtre-de-bande) | réduit la voix à une bande : petit haut-parleur, radio, téléphone |
| [De-esser](docs/effets.md#de-esser) | adoucit les sifflantes (« s », « ch ») quand elles dépassent un seuil, sans toucher au reste |
| [Écho](docs/effets.md#écho) | répétitions de plus en plus faibles et sombres, ping-pong stéréo |
| [Réverbération](docs/effets.md#réverbération) | la voix dans une pièce, de la petite salle à la cathédrale |

Par-dessus le preset, trois **réglages rapides** : intensité de l'effet, décalage de hauteur, volume.

## Voir le son

La **vue Preset**, par défaut en mode simple, résume le preset en un coup d'œil : son nom, ce qu'on entend en une
phrase, les modules actifs dans l'ordre du traitement (avec leur valeur clé, et un point sur ceux qu'on a
retouchés ; un clic ouvre la vue du module), et les niveaux d'entrée et de sortie (moyenne et crête, alerte près
de 0 dB). « Rétablir » ramène le preset d'origine.

Puis un panneau par effet montre en direct ce qu'il fait, pour comprendre ce que change un réglage plutôt que
de régler à l'aveugle. Les vues s'animent avec le son, mais chaque mouvement explique quelque chose : l'effet
d'un réglage sur la voix, son enveloppe, sa hauteur. Rien n'y est décoratif. La courbe du preset enregistré
reste en trace large et peu soutenue sous la courbe du réglage en cours ; dès qu'un réglage bouge, la
nouvelle courbe s'en écarte, recalculée sur les dernières secondes de voix.

Une vue par module : la **hauteur** (voix d'origine, voix produite, notes permises), le **compresseur**
(enveloppe avant et après, gain appliqué), le **coupe-bas** et le **filtre de bande** (courbe du filtre sur la
silhouette de la voix), le **résonateur** (pics de résonance sur les harmoniques de la voix), le **modulateur
en anneau** (la voix, la porteuse et leur produit, au ralenti), la **saturation** (courbe qui arrondit les
crêtes), le **bitcrusher** (les marches, au ralenti), le **de-esser** (la bande des sifflantes et ce qu'il en
retire), l'**écho** (ses répétitions et leur extinction) et la **réverbération** (sa courbe d'extinction) ; plus le
**timbre** de toute la chaîne (spectre avant et après, brillance chiffrée), et la vue **Latence et CPU** : la latence
exacte du traitement, séparée de celle d'OBS, et le coût mesuré de chaque filtre. Toutes partagent le même cadre : nom et état (en direct, en pause, pas de
signal, inactif), la même légende, quelques mesures clés, une phrase qui dit ce que fait le module ; le réglage
qu'on vient de bouger est expliqué avec son effet mesuré. Pensées pour un panneau étroit d'OBS (dès 320 px).

![Un geste : la fréquence du coupe-bas remontée, son effet chiffré](docs/images/panneau/geste-coupe-bas.png)

## Roadmap

Le détail (raisons, dépendances, complexité, critères d'acceptation, risques, décisions en attente) :
**[docs/roadmap.md](docs/roadmap.md)**.

**Terminé**

- **0.1.0** (publiée) : filtre OBS natif pour Windows, 25 voix, dix effets, mode simple et mode avancé, presets
  personnels, panneau d'affichage. À [installer](#installer-dans-obs) depuis la page Releases ; détails dans
  [obs/README.md](obs/README.md).
- **0.2.0** (publiée) :
  - **Clean Speech**, famille « Voix et parole » : coupe-bas, compression légère, de-esser ;
  - **de-esser** : un module dynamique dédié, avec sa vue ;
  - **compression classique** dans le compresseur : seuil, taux, attaque, retour, compensation ;
  - vue **Latence et CPU** : latence exacte du traitement, réglages d'OBS séparés, coût mesuré de chaque filtre ;
  - **export et import des presets** : fichiers `.kbvoice`, format versionné et vérifié à l'import, presets d'usine
    jamais touchés.

- **0.2.1** (publiée) : quatre nouvelles voix « Voix et parole » : **Warm Voice**, **Broadcast**, **Soft Spoken** et
  **Clear & Present**. Ce sont des bases de travail, à faire évoluer avec vos micros et vos presets.
- **0.2.2** (publiée) : fiabilité, après un audit complet du code. Un échantillon invalide ne rend plus le filtre
  muet ; plus de vieil audio à la réactivation ; « Réglages précédents » ne perd plus rien ; courbes des filtres
  exactes ; import de presets instantané ; conseil de latence relatif. Le son des presets ne change pas.
- **0.2.3** (publiée) : performance et tests, suite de l'audit. Un effet coupé ne coûte presque plus rien : un
  filtre prend en moyenne 1,5 % d'un cœur au lieu de 2,4 % (Clean Speech : 0,6 % au lieu de 2,3 %). Tirer un
  curseur avec le panneau ouvert ne fige plus OBS ; changer de preset est instantané, même avec des centaines de
  presets personnels. Tests à 48 kHz et en multicanal, intégration continue sous Windows, Linux et macOS. Le son des
  presets ne change pas en mono et en stéréo ; en 5.1 et 7.1, la hauteur et le de-esser entendent mieux la voix.

**En cours**

- Plugin **VST3** autonome (version 0.3.0), sur le même cœur, avec les mêmes fichiers de presets.

- Retours sur les versions 0.2 : les voix « Voix et parole » sur de vrais micros (niveau, seuil de la compression),
  fenêtres d'export et d'import, nouvelles vues du panneau.

**Prévu**

- Faire évoluer les voix « Voix et parole » avec la communauté : presets envoyés, retours sur de vrais micros ;
  chaque voix garde une signature reconnaissable à l'écoute.
- Compilation automatique des versions ; filtre OBS pour macOS et Linux.

## Vos retours

Le projet est jeune et vos retours m'intéressent : améliorations possibles, fonctionnalités souhaitées,
idées de voix de robot, presets à partager, bugs. Ouvrez une issue sur le dépôt ; toutes les idées sont
bienvenues.

Vous avez réglé une voix qui vous plaît, ou amélioré l'un des presets ? Proposez-la : je peux l'inclure
dans le plugin, comme nouveau preset ou comme évolution d'un preset existant. Dans la fenêtre du filtre, en mode
avancé, **Exporter ce preset…** l'enregistre dans un fichier `.kbvoice` : joignez-le à une issue, avec le nom du
preset, la voix qu'il doit évoquer et, pour une voix naturelle, le micro utilisé.

## Organisation

| Dossier | Contenu | Licence |
|---|---|---|
| [`core/`](core/) | cœur DSP : modules, chaîne, presets | MIT |
| [`viz/`](viz/) | vues des modules : ce que fait chaque traitement, dessiné en direct, sans bibliothèque graphique | MIT |
| [`cli/`](cli/) | `kbve-render` : traite un fichier WAV avec le moteur | MIT |
| [`tests/`](tests/) | tests du cœur et des vues | MIT |
| [`docs/`](docs/) | les effets en détail, la roadmap, images du panneau | MIT |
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
- Le coût d'un bloc (vue Latence et CPU) se mesure par deux lectures d'une horloge monotone, au début et à la fin du
  traitement, seulement si l'hôte le demande.

## Construire

Windows, avec Visual Studio 2022 Build Tools et CMake :

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

Linux et macOS, avec GCC ou Clang et CMake :

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

L'option `-DKBVE_WARNINGS_AS_ERRORS=ON` traite les avertissements en erreurs. L'intégration continue
([.github/workflows/ci.yml](.github/workflows/ci.yml)) compile et teste ainsi le cœur, les vues et la CLI sous
Windows, Linux et macOS à chaque push. Les empreintes du son des presets ne sont vérifiées qu'avec MSVC x64.

Le filtre OBS se construit à part : voir [obs/README.md](obs/README.md). Son banc de test, qui charge le filtre dans
le moteur d'OBS et rejoue les gestes de la fenêtre des réglages, est dans [obs/tests/harness](obs/tests/harness).

## Fichiers audio de test

Les fichiers audio de test restent hors du dépôt (voir [.gitignore](.gitignore)).

## Captures

**Panneau d'OBS** — une vue par effet ; toutes sont dans [docs/effets.md](docs/effets.md).

<table>
<tr>
<td><img src="docs/images/panneau/modulateur-en-anneau.png" alt="Vue du modulateur en anneau"></td>
<td><img src="docs/images/panneau/resonateur.png" alt="Vue du résonateur"></td>
</tr>
<tr>
<td><img src="docs/images/panneau/echo.png" alt="Vue de l'écho"></td>
<td><img src="docs/images/panneau/reverberation.png" alt="Vue de la réverbération"></td>
</tr>
<tr>
<td><img src="docs/images/panneau/compresseur.png" alt="Vue du compresseur"></td>
<td><img src="docs/images/panneau/timbre.png" alt="Vue du timbre"></td>
</tr>
</table>

**Fenêtre du filtre dans OBS** — captures à venir (mode simple, mode avancé).

**Plugin autonome (VST3)** — captures quand il sera disponible.
