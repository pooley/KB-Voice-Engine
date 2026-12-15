<p align="center">
  <img src="docs/images/logo.svg" width="112" height="112" alt="Logo de KB Voice Engine">
</p>

<h1 align="center">KB Voice Engine</h1>

<p align="center">
  <strong>Moteur de voix pour le stream</strong>
</p>

<p align="center">
  Un seul filtre OBS ou plugin VST3 qui transforme une source audio (micro, TTS…) en voix de robot, en vieille radio,
  en créature ou en annonceur de stade, ou qui nettoie simplement une voix pour la diffusion. Chaque effet se voit en
  direct, pour comprendre ce que change un réglage.
</p>

<p align="center">
  <a href="https://github.com/pooley/KB-Voice-Engine/releases/latest"><img src="https://img.shields.io/github/v/release/pooley/KB-Voice-Engine?label=version&labelColor=252B29&color=A6F000" alt="Dernière version"></a>
  <a href="https://github.com/pooley/KB-Voice-Engine/releases"><img src="https://img.shields.io/github/downloads/pooley/KB-Voice-Engine/total?label=t%C3%A9l%C3%A9chargements&labelColor=252B29&color=A6F000" alt="Téléchargements"></a>
  <a href="#installer-dans-obs"><img src="https://img.shields.io/badge/Windows-OBS%20%C2%B7%20VST3-A6F000?labelColor=252B29" alt="Windows : filtre OBS et plugin VST3"></a>
  <a href="#linux-et-macos"><img src="https://img.shields.io/badge/Linux-%C3%A0%20faire-red?labelColor=252B29" alt="Linux : à faire"></a>
  <a href="#linux-et-macos"><img src="https://img.shields.io/badge/macOS-%C3%A0%20faire-red?labelColor=252B29" alt="macOS : à faire"></a>
  <a href="https://github.com/pooley/KB-Voice-Engine/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/pooley/KB-Voice-Engine/ci.yml?branch=main&label=tests&labelColor=252B29" alt="Tests de l'intégration continue"></a>
  <a href="#développement"><img src="https://img.shields.io/badge/licence-MIT%20%C2%B7%20GPL%20v2%2B%20(OBS)-A6F000?labelColor=252B29" alt="Licence MIT, et GPL v2 ou ultérieure pour le filtre OBS"></a>
  <a href="https://streamelements.com/pooley45/tip"><img src="https://img.shields.io/badge/%E2%99%A5-soutenir%20le%20projet-A6F000?labelColor=252B29" alt="Soutenir le projet"></a>
</p>

<p align="center">
  <a href="https://github.com/pooley/KB-Voice-Engine/releases/latest"><strong>Télécharger</strong></a> •
  <a href="https://youtu.be/sW5h7MLkLNE">Voir la démo</a> •
  <a href="#installer-dans-obs">Installer dans OBS</a> •
  <a href="#installer-dans-un-logiciel-audio-vst3">Le plugin VST3</a> •
  <a href="#les-voix">Les voix</a> •
  <a href="docs/effets.md">Les effets</a> •
  <a href="https://github.com/pooley/KB-Voice-Engine/issues/new">Signaler un bug</a> •
  <a href="#soutenir-le-projet">Soutenir le projet</a>
</p>

<p align="center">
  <a href="https://youtu.be/sW5h7MLkLNE"><img src="docs/images/plugin/demo.jpg" width="720" alt="Vidéo de démonstration sur YouTube, 1 min, en anglais : 13 presets sur une voix de synthèse, dans la fenêtre du plugin VST3"></a>
</p>

- **30 presets d'usine** en six familles, à retoucher, enregistrer, exporter et importer.
- **11 effets** enchaînés, de la hauteur à la réverbération ; un preset n'allume que ceux dont il a besoin.
- **Un panneau qui montre chaque effet** sur votre voix, calculé par le moteur lui-même.
- **Un cœur C++ portable**, sans dépendance, conçu pour le temps réel.

Disponible sous Windows : le filtre pour OBS Studio, et depuis la version 0.3.0 le plugin VST3 pour les logiciels
audio.

## Installer dans OBS

Pour Windows 64 bits, avec OBS Studio 31 ou plus récent.

1. Téléchargez `kb-voice-engine-…-windows-x64.zip` sur la page
   [Releases](https://github.com/pooley/KB-Voice-Engine/releases).
2. OBS fermé, décompressez-le dans `C:\ProgramData\obs-studio\plugins\` : vous obtenez le dossier
   `C:\ProgramData\obs-studio\plugins\kb-voice-engine\`.
3. Relancez OBS. Dans les filtres d'une source audio (micro, TTS…) : **+** → **KB Voice Engine**.

Pour désinstaller, supprimez ce dossier `kb-voice-engine`. Le mode simple, le mode avancé et le panneau sont décrits
dans [obs/README.md](obs/README.md).

## Installer dans un logiciel audio (VST3)

Pour Windows 64 bits, dans un logiciel audio qui accepte les plugins VST3 (Audacity 4, par exemple).

1. Téléchargez `kb-voice-engine-vst3-…-windows-x64.zip` sur la page
   [Releases](https://github.com/pooley/KB-Voice-Engine/releases).
2. Logiciel audio fermé, copiez le dossier `KB Voice Engine.vst3` du zip dans `C:\Program Files\Common Files\VST3\`
   (Windows demande l'autorisation d'administrateur).
3. Relancez le logiciel audio (au besoin, faites-lui rechercher les nouveaux plugins), puis ajoutez l'effet
   **KB Voice Engine** sur une piste.

![La fenêtre du plugin VST3 : le modulateur en anneau](docs/images/plugin/fenetre.jpg)

Le même moteur, les mêmes presets et, à réglages égaux, le même son que le filtre OBS ; le logiciel audio compense la
latence (24 ms). La fenêtre montre chaque effet sur votre voix, garde un historique (annuler, rétablir) et compare
deux réglages (A/B). Les presets personnels sont des fichiers `.kbvoice`, comme les exports du filtre OBS, dans
`Documents\KB Voice Engine\Presets` : ils restent si vous supprimez le dossier du plugin pour le désinstaller. Le
détail est dans [vst3/README.md](vst3/README.md).

VST est une marque déposée de Steinberg Media Technologies GmbH.

## Pourquoi ce plugin

KlubBot est mon "assistant" robot de stream. Sa voix sortait d'une chaîne de plusieurs plugins VST propriétaires,
réglés et empilés les uns derrière les autres. Je voulais m'en passer, et n'avoir qu'un seul plugin, libre,
qui fabrique à lui seul la voix de mon robot. C'est devenu ce moteur : d'abord la voix de KlubBot, puis
d'autres voix de robots, à essayer et à détourner.

## Les voix

| Famille | Presets |
|---|---|
| Voix et parole | Clean Speech, Warm Voice, Broadcast, Soft Spoken, Clear & Present |
| Robots | KlubBot Original, KlubBot Clear, Assistante douce, Roger Roger, Centurion de chrome, Exterminator, GLaGLa, AL, MUR-e |
| Radio et téléphone | Vieille radio, Téléphone, Talkie-walkie, Mégaphone |
| Créatures | Alien, Géant, Lutin, Démon, Fantôme |
| Lieux | Écho de montagne, Stade, Cathédrale |
| Fun | Console 8 bits, Hélium, Fête foraine, DJ old school |

Ce qu'on entend avec chacun : **[docs/presets.md](docs/presets.md)**.

Chaque preset est un point de départ : tous les réglages du moteur sont accessibles, et vos propres réglages
s'enregistrent comme presets personnels. Un preset s'exporte dans un fichier `.kbvoice`, à garder, à partager ou à
importer sur une autre machine. Les voix créatives sortent toutes au même niveau : changer de preset ne fait pas
sauter le volume.

Les cinq voix de la famille Voix et parole gardent le niveau de la voix d'origine. Je ne prétends pas détenir la
recette universelle d'une bonne voix : elles sont une **base collaborative d'amélioration sonore**. Réglées sur une
voix de synthèse, elles deviendront justes avec vos micros, vos voix et vos oreilles (voir [Vos retours](#vos-retours)).

## Les effets

Dans l'ordre de la chaîne ; chacun peut être coupé, et un preset n'allume que ceux dont il a besoin. Le détail de
chaque effet, ses réglages, sa vue et les presets qui l'utilisent : **[docs/effets.md](docs/effets.md)**.

| Effet | Ce qu'il fait |
|---|---|
| [Hauteur et correction](docs/effets.md#hauteur-et-correction) (Pitch & Correction) | transpose la voix, formants réglables ; la ramène sur des notes, la rend monocorde, amplifie ou aplatit son intonation |
| [Compresseur](docs/effets.md#compresseur) (Compressor) | rapproche passages forts et faibles : nivellement de KlubBot, ou compression classique (seuil, taux) qui tient les pointes |
| [Coupe-bas](docs/effets.md#coupe-bas) (Low Cut) | retire le grave : une voix plus légère |
| [Modulateur en anneau](docs/effets.md#modulateur-en-anneau) (Ring Modulator) | multiplie la voix par une porteuse, fixe ou qui suit la voix : son métallique, synthétique |
| [Résonateur](docs/effets.md#résonateur) (Resonator) | fait sonner une fréquence et ses harmoniques : timbre métallique, voix « en boîte » |
| [Saturation](docs/effets.md#saturation) (Saturator) | arrondit les crêtes : chaleur, ou son rauque |
| [Bitcrusher](docs/effets.md#bitcrusher) | paliers et niveaux réduits : grain numérique des années 80 |
| [Filtre de bande](docs/effets.md#filtre-de-bande) (Band Filter) | réduit la voix à une bande : petit haut-parleur, radio, téléphone |
| [De-esser](docs/effets.md#de-esser) | adoucit les sifflantes (« s », « ch ») quand elles dépassent un seuil, sans toucher au reste |
| [Écho](docs/effets.md#écho) (Delay) | répétitions de plus en plus faibles et sombres, ping-pong stéréo |
| [Réverbération](docs/effets.md#réverbération) (Reverb) | la voix dans une pièce, de la petite salle à la cathédrale |

Par-dessus le preset, trois **réglages rapides** : intensité de l'effet, décalage de hauteur, volume.

## Voir le son

Le panneau du filtre (menu **Docks** → **KB Voice Engine** dans OBS) montre en direct ce que fait chaque effet, pour
régler en voyant plutôt qu'à l'aveugle. Rien n'y est décoratif : chaque mouvement explique quelque chose, calculé par
le code même du moteur sur les dernières secondes de votre voix. La courbe du preset enregistré reste en trace large
sous celle du réglage en cours ; quand un réglage bouge, une phrase donne son effet mesuré (« Fréquence 900 Hz :
graves −28 dB, médiums −13 dB »).

![Le panneau d'OBS : la vue Preset](docs/images/panneau/preset.png)

<table>
<tr>
<td><img src="docs/images/panneau/geste-coupe-bas.png" alt="Un geste : la fréquence du coupe-bas remontée, son effet chiffré"></td>
<td><img src="docs/images/panneau/modulateur-en-anneau.png" alt="Vue du modulateur en anneau"></td>
</tr>
<tr>
<td><img src="docs/images/panneau/compresseur.png" alt="Vue du compresseur"></td>
<td><img src="docs/images/panneau/timbre.png" alt="Vue du timbre"></td>
</tr>
</table>

Il y a une vue par effet, plus le timbre de toute la chaîne, la latence et le coût CPU du filtre, et la vue Preset,
qui résume le preset en un coup d'œil. Toutes les vues, et comment les lire : **[docs/effets.md](docs/effets.md)**.

## Roadmap

- **Disponible** : le filtre OBS et le plugin **VST3**, pour Windows
  ([dernière version](https://github.com/pooley/KB-Voice-Engine/releases/latest)).
- **Prévu** : faire évoluer les voix « Voix et parole » avec la communauté ; Linux et macOS (ci-dessous).

Le contenu de chaque version est sur la page [Releases](https://github.com/pooley/KB-Voice-Engine/releases). Les
raisons, les dépendances et les risques de chaque étape sont dans **[docs/roadmap.md](docs/roadmap.md)**.

### Linux et macOS

Pas encore faits : le filtre OBS et le plugin VST3 ne sont compilés, testés et publiés que pour Windows. Le cœur, les
vues et l'outil en ligne de commande, eux, compilent et passent leurs tests sous Linux et macOS à chaque push : le
code est écrit pour être portable. Il reste à compiler le filtre OBS et le plugin VST3 sur ces systèmes, à les essayer
dans OBS et dans un logiciel audio, puis à en faire des paquets.

Vous utilisez l'un de ces systèmes et voulez vous en charger ? Ouvrez une issue ou proposez une pull request : l'aide
est bienvenue.

## Vos retours

Le projet est jeune et vos retours m'intéressent : améliorations possibles, fonctionnalités souhaitées,
idées de voix de robot, presets à partager, bugs. Ouvrez une issue sur le dépôt ; toutes les idées sont
bienvenues.

Vous avez réglé une voix qui vous plaît, ou amélioré l'un des presets ? Proposez-la : je peux l'inclure
dans le plugin, comme nouveau preset ou comme évolution d'un preset existant. Dans la fenêtre du filtre, en mode
avancé, **Exporter ce preset…** l'enregistre dans un fichier `.kbvoice` (dans le plugin VST3 : **Exporter**, dans la
bibliothèque de presets) : joignez-le à une issue, avec le nom du
preset, la voix qu'il doit évoquer et, pour une voix naturelle, le micro utilisé.

## Soutenir le projet

Ce plugin est gratuit, au téléchargement comme à l'utilisation.

S'il vous est utile et que vous souhaitez soutenir son développement, vous pouvez faire un don libre.

**[♥ Soutenir le développement](https://streamelements.com/pooley45/tip)**

Toute contribution est appréciée, mais jamais obligatoire. Aucune fonctionnalité n'est réservée aux donateurs.

## Développement

Le son, les presets et les mesures sont dans un cœur C++ portable, sans dépendance et utilisable en temps réel dans
n'importe quel hôte. Chaque logiciel hôte n'a qu'une couche mince autour. L'architecture, les règles du temps réel,
les tests et la compilation sont décrits dans **[docs/architecture.md](docs/architecture.md)**.

| Dossier | Contenu | Licence |
|---|---|---|
| [`core/`](core/) | cœur DSP : modules, chaîne, presets | MIT |
| [`viz/`](viz/) | vues des modules : ce que fait chaque traitement, dessiné en direct, sans bibliothèque graphique | MIT |
| [`cli/`](cli/) | `kbve-render` : traite un fichier WAV avec le moteur | MIT |
| [`tests/`](tests/) | tests du cœur et des vues | MIT |
| [`locale/`](locale/) | textes affichés, communs à tous les hôtes (français, anglais) | MIT |
| [`docs/`](docs/) | les presets, les effets, l'architecture, la roadmap, images du panneau | MIT |
| [`obs/`](obs/) | filtre audio OBS natif et son panneau d'affichage | GPL v2 ou ultérieure |
| [`vst3/`](vst3/) | plugin VST3 et sa fenêtre | MIT |

Tout le dépôt est sous licence MIT ([LICENSE](LICENSE)), sauf `obs/`, sous GPL v2 ou ultérieure
([obs/LICENSE](obs/LICENSE)) parce qu'il s'appuie sur libobs.
