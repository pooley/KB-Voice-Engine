# Architecture

Pour qui veut lire le code, le compiler ou y contribuer. Pour utiliser le filtre, voir le [README](../README.md) et
[obs/README.md](../obs/README.md).

## Vue d'ensemble

Le son se trouve entièrement dans un cœur C++ portable, sans dépendance. Chaque logiciel hôte n'a qu'une couche mince
autour de ce cœur : le filtre OBS aujourd'hui, le plugin VST3 demain.

| Dossier | Contenu | Licence |
|---|---|---|
| [`core/`](../core/) | le moteur : les onze modules, la chaîne, la table des réglages, les presets d'usine, le format `.kbvoice`, les files de mesures | MIT |
| [`viz/`](../viz/) | les vues des modules et les commandes de l'interface, dessinées sur une surface abstraite (chaque hôte fournit la sienne), et la chaîne d'ombre qui alimente les vues | MIT |
| [`obs/`](../obs/) | le filtre OBS : fenêtre des réglages, presets personnels, panneau d'affichage (Qt) | GPL v2 ou ultérieure |
| [`vst3/`](../vst3/) | le plugin VST3 et sa fenêtre (depuis la version 0.3.0) | MIT |
| [`cli/`](../cli/) | `kbve-render` : traite un fichier WAV avec le moteur | MIT |
| [`tests/`](../tests/) | tests du cœur et des vues | MIT |
| [`locale/`](../locale/) | les textes affichés, communs à tous les hôtes, en français et en anglais | MIT |

Points d'entrée dans `core/include/kbve/` :

- `Module.h` : l'interface commune des modules (`prepare`, `reset`, `process`, latence).
- `Modules.h` : le registre des modules, dans l'ordre de la chaîne. C'est la seule liste : le moteur, les vues, le
  panneau d'OBS et la CLI en dérivent.
- `Engine.h` : le moteur complet, tel qu'un hôte l'utilise.
- `Parameters.h` : les 73 réglages, avec leur identifiant, leur numéro fixe (celui que voit l'automatisation d'un
  hôte, jamais réutilisé), leur plage et leur unité, et la table d'alias des identifiants renommés. Le son d'un preset
  tient entièrement dans ces réglages.
- `ParameterValues.h` : ce que la fenêtre d'un hôte fait d'un réglage : échelle (linéaire, logarithmique ou par pas),
  valeur entre 0 et 1 pour l'automatisation, valeur par défaut, texte affiché avec son unité, saisie, réglage sans
  effet (grisé).
- `QuickSettings.h` : les réglages rapides (intensité, décalage de hauteur, volume), appliqués par-dessus un preset.
- `EditHistory.h` : annuler / rétablir et la comparaison A/B, sur des instantanés des réglages.
- `Presets.h` : les 30 presets d'usine.
- `PresetFile.h` : le format des fichiers `.kbvoice`, versionné et vérifié à l'import.
- `PresetLibrary.h` : la bibliothèque de presets personnels, un fichier `.kbvoice` par preset.
- `Preferences.h` : les préférences d'affichage d'un hôte (thème du panneau du module, bulles d'aide), dans un fichier
  de l'ordinateur, hors des presets et du projet.
- `Texts.h` : la lecture des textes du dossier `locale/`, pour un hôte qui les intègre à son binaire (le plugin VST3).
- `Telemetry.h` : les files de mesures vers les vues (niveaux de tous les canaux et de chaque côté, gauche et
  droite, pour les vu-mètres).

Les textes affichés (libellés et aides des réglages, noms et descriptions des presets, textes des vues) sont dans
`locale/`, un fichier par langue, communs à tous les hôtes : OBS les lit à côté de ses propres textes
(`obs/data/locale`), le plugin VST3 les reprendra. Les noms des modules n'y sont pas : ils viennent du registre
(`Modules.h`), en anglais dans toutes les langues.

## La chaîne

Onze modules, toujours dans le même ordre : hauteur (et sa correction), compresseur, coupe-bas, modulateur en
anneau, résonateur, saturation, bitcrusher, filtre de bande, de-esser, écho, réverbération. Viennent ensuite les
réglages d'ensemble : intensité (mélange avec la voix d'origine) et volume.

- **Latence** : 1049 échantillons à 44,1 kHz (23,79 ms), 1141 à 48 kHz (23,77 ms). Ce sont deux périodes de 85 Hz
  pour l'analyse de hauteur, plus 8 échantillons pour le compresseur. Elle est la même quels que soient le preset et
  les modules actifs. La voix d'origine est retardée d'autant : le mélange de l'intensité ne crée pas d'effet de
  phase.
- **Module coupé** : il l'est par ses propres réglages (dosage à zéro, filtre ouvert), donc sans clic, et sa latence
  ne change pas. Une fois son dosage posé à zéro, il ne calcule plus. La hauteur garde seulement son analyse, dont la
  vue Hauteur et la porteuse suiveuse du modulateur ont besoin. Rallumé, un module repart de son état de départ sous
  la montée du dosage. Coupe-bas, compresseur et de-esser coupés continuent de tourner : ils coûtent peu, et le
  coupe-bas ouvert reste un passe-haut à 1 Hz qui retire le continu.
- **Porteuse suiveuse** : le module de hauteur publie la fondamentale de la voix sur un bus que lit le modulateur en
  anneau.

## Règles du temps réel

- Aucune allocation, aucun verrou, aucune entrée-sortie dans le traitement : utilisable en temps réel dans n'importe
  quel hôte.
- La sortie ne dépend pas de la façon dont l'hôte découpe l'audio en blocs, et un même départ donne toujours le même
  rendu. Les tests le vérifient au bit près.
- Les réglages changent sans clic (lissage échantillon par échantillon). Les bascules qui changent le trajet du
  calcul passent en fondu de 20 ms : la pente du filtre de bande (les deux pentes tournent en permanence), le
  ping-pong de l'écho (ce qui entre dans les lignes passe d'un trajet à l'autre) ; la fréquence du de-esser glisse.
  Réglage tenu, le son est celui du réglage seul, au bit près.
- L'entrée est assainie : un échantillon NaN devient 0, une valeur démesurée est ramenée à ±1e6. Si une sortie
  devenait malgré tout non finie, le moteur se remet à zéro (compté par `Engine::faults()`, signalé dans le journal
  d'OBS). Un réglage non fini est ignoré.
- Les mesures destinées aux vues passent par une file sans verrou : le traitement n'attend jamais l'affichage, et le
  son est le même avec ou sans panneau (vérifié au bit près).
- Le coût d'un bloc (vue Latence et CPU) se mesure par deux lectures d'une horloge monotone, au début et à la fin du
  traitement, seulement si l'hôte le demande.
- Dans OBS, le moteur repart de zéro quand le filtre est réactivé, et quand l'horodatage du flux saute de plus de
  250 ms ou recule (`core/include/kbve/util/StreamContinuity.h`).

## Les vues

Les vues (`viz/`) ne connaissent pas Qt : elles dessinent sur une surface abstraite (`Canvas.h`), et chaque hôte
fournit la sienne. Le panneau d'OBS la dessine avec Qt, le plugin VST3 avec VSTGUI.

Les matières de l'interface (`Raster.h`, `Materials.h`) sont calculées pixel par pixel, sans bibliothèque graphique,
comme un navigateur dessine les boîtes CSS de la maquette : rectangles arrondis lissés et calés sur les pixels de
l'écran, dégradés linéaires et radiaux, ombres portées et intérieures (flou gaussien calculé exactement), grain (le
bruit `feTurbulence` du SVG, porté du code de référence du W3C). L'hôte affiche l'image obtenue (`Canvas::image`) et
la garde tant qu'elle ne change pas. Comparée au rendu d'un navigateur, une planche de toutes les pièces s'en écarte
de moins d'un niveau sur 255 en moyenne. Seule différence voulue : le grain garde une maille par pixel de l'écran,
il est donc plus fin sur un écran à haute densité.

Les commandes (`Controls.h` : potard, curseur, interrupteur, bouton de marche, sélecteur, sélecteur de notes,
vu-mètre, champ de saisie, bulle d'aide) ne connaissent pas non plus l'hôte. Elles reçoivent des événements simples
(`Events.h` : pointeur, molette, touches, caractère tapé) et rendent la main par des fonctions de rappel (début d'un
geste, valeur, fin). Une surface (`Surface`) les réunit : elle trouve la commande sous le pointeur, la garde pendant
un glisser, mène le focus (Tab) et la saisie au clavier, choisit le curseur de la souris et ouvre les bulles d'aide.
Elle peut poser une couche (le tiroir de la bibliothèque) : rien dessous ne se touche ni ne se parcourt au clavier.
Chaque commande garde son image tant que son état ne change pas ; un compteur de révisions dit à l'hôte s'il faut
redessiner, et rien ne l'est au repos. Les mouvements (retour d'un potard, fondu des bulles, chute des crêtes) sont
lents et continus, et figés si le système demande moins d'animations.

Les pièces de la fenêtre (`Chrome.h` : touche, afficheur du preset, module de la chaîne, barre de défilement) suivent
le même contrat, avec leurs icônes (`Icons.h` : les tracés SVG de la maquette et le monogramme, lus et peints sans
bibliothèque), comme celles du tiroir de la bibliothèque de presets (`Library.h` : champ de recherche ou de nom,
liste des presets par famille), et la fiche des paramètres (`Sheet.h` : le voile, la fiche, ses textes et les
touches des raccourcis dessinées ; la fenêtre pose dessus ses commandes). La composition de la fenêtre, propre au
plugin, est dans `vst3/src/PluginWindow.h` ; ses presets personnels passent par `PresetLibrary`, et le preset
personnel chargé est gardé dans l'état du contrôleur, que le projet enregistre à côté de celui du traitement
(`vst3/src/State.h`). L'historique et les emplacements A et B (`EditHistory.h`, sur des instantanés de ce qu'un geste
peut changer : réglages, réglages rapides, preset, preset personnel chargé) vivent dans le contrôleur, qui survit à
la fenêtre ; les préférences d'affichage sont communes à toutes les fenêtres du plugin (`SharedPreferences`,
`vst3/src/Library.h`). En haut de
l'écran de chaque module, la voix reçue en direct (`LiveBand.h` : le niveau de chaque tranche de 10 ms, écrit par un
curseur qui balaie la bande sans la faire défiler). Dessous, l'écran du modulateur en anneau montre la voix réelle au
ralenti (`RingScope.h`) : un extrait du son le plus récent pris dans la chaîne d'ombre à l'entrée du module, repéré sur la
bande, la porteuse dont le moteur a noté la phase, et le résultat recalculé avec les formules du module (porteuse,
passe-haut), égal à sa sortie gauche. Celui de la hauteur (`PitchScreen.h`) écrit, au temps de la bande, la hauteur
de la voix reçue, mesurée par le détecteur du module (`PitchDetector`, mêmes réglages, mêmes instants que le moteur),
et la voix produite : la correction du moteur rejouée sur cette mesure par le modèle de la vue de hauteur d'OBS
(`PitchView.h`, réglages en cours et preset, glissade, explication du réglage qui vient de bouger). Ceux du
compresseur et du de-esser (`DynamicsScreen.h`) écrivent, au même temps, le niveau de ce qui entre dans le module et de
ce qui en sort, et le gain appliqué, lus dans la chaîne d'ombre et recalés sur la bande (`ShadowChain::stageLatency`,
d'après `Engine::latencyThrough`) ; pour le de-esser, sur la bande des sifflantes (`DeEsser::designDetector`). Ceux
du coupe-bas, du filtre de bande et du résonateur (`ResponseScreen.h`) tracent la courbe du module, mesurée en passant
une impulsion dans un moteur où il est seul allumé (le moteur de l'écran est gardé et remis à zéro : même courbe qu'un
moteur neuf), sur le spectre moyen de la voix qui entre dans le module pendant le passage que montre la bande. Ceux
de la saturation et du bitcrusher (`ShapeScreen.h`) tracent la courbe de transfert du module (`Saturator::transfer`,
le pas de `Bitcrusher::quantizationStep`) sur la répartition des valeurs de la voix qui entre, et un extrait lu dans
la chaîne d'ombre à l'entrée et à la sortie du module, au même moment de la voix (latence du module retirée). Ceux
de l'écho et de la réverbération (`TailScreen.h`) mesurent un son bref passé dans le module seul avec les fonctions
mêmes des vues d'OBS (`EchoView::measureTaps`, `ReverbView::measureDecay`), et lisent dans la chaîne d'ombre la fin
de la dernière phrase, cherchée sur la voix reçue, à l'entrée et à la sortie du module. Le cycle des extraits de ces
quatre écrans (fondu, maintien, relecture après un recalcul, remplacement) est commun (`ExtractCycle.h`). Les
gestes de ces écrans (un seul réglage du module qui change) sont reconnus par `Gesture.h`. Un écran qui vient de
s'ouvrir attend que la chaîne d'ombre ait rempli les étages qu'il lit (`ShadowChain::filled`) : en attendant, ils se
lisent nuls.

Quand une vue dessine une formule d'un module (la courbe de la saturation, la porteuse du modulateur en anneau, les
niveaux du bitcrusher, la durée des résonances, le temps de l'écho, la bande des sifflantes du de-esser), elle appelle
la fonction publique du module, celle que le moteur utilise lui-même : rien n'est recopié, la vue ne peut pas
s'écarter du son.

La chaîne d'ombre (`ShadowChain.h`) garde les dernières secondes de la voix d'entrée et les passe dans deux copies du
moteur : l'une avec les valeurs enregistrées du preset, l'autre avec le réglage en cours. Le signal est gardé après
chaque module : une vue montre ce qui entre dans son module et ce qui en sort, calculé par le code même du moteur. La
phase de la porteuse du modulateur en anneau est gardée aussi (`Engine::processStages` la demande au module,
`RingModulator::setPhaseTap`, sans effet sur le son). Elle écarte le silence après une seconde de voix tue, et sait
replacer chaque échantillon gardé dans le flux reçu (`streamIndex`) : c'est ce qui place sur la bande en direct le
repère d'un extrait, et les courbes des écrans au temps de la bande. Elle peut ne garder que les étages qu'un écran lit
(`setStages`) : le plugin garde ainsi deux traversées de la bande (13 s) sans multiplier la mémoire. Dans OBS et dans le plugin, ces recalculs tournent dans un fil de travail, pour ne jamais figer
l'interface. Le résultat est le même, au bit près, que s'ils étaient faits sur place.

## Tests

- **Cœur et vues** : `ctest` lance les deux programmes de test. Ils vérifient notamment :
  - l'indépendance au découpage en blocs (de 1 à 4096 échantillons) ;
  - la remise à zéro reproductible ;
  - les mesures sans effet sur le son ;
  - le moteur à 48 kHz et en 6 canaux ;
  - les entrées invalides ;
  - les modules coupés puis rallumés en pleine voix ;
  - les vues et la chaîne d'ombre (dont l'écran du modulateur en anneau : résultat égal au module, ralenti, fondus ;
    sa bande en direct : curseur sans à-coups, arrêt avec le son, figée page par page ; l'écran de la hauteur : même
    mesure que le module du moteur, échelle, glissade, trace du preset ; ceux du compresseur et du de-esser : entrée
    recalée sur la bande tranche par tranche, voix compressée, sifflantes baissées, geste expliqué ; ceux du coupe-bas
    et du filtre de bande : courbe égale à celle d'un moteur neuf, effet par zone, module coupé ou sans dosage à plat ;
    celui du résonateur : pics sur les harmoniques, impaires seules ; ceux de la saturation et du bitcrusher : courbe
    du module, extrait lu dans la chaîne au même moment de la voix, marches sur les niveaux, remplacé en fondu par de
    la voix nouvelle seulement ; ceux de l'écho et de la réverbération : son bref mesuré comme les vues d'OBS, fin de
    phrase trouvée sur la voix reçue, niveaux de la chaîne tranche par tranche, queue du module après la voix ; la chaîne d'ombre réduite à quelques étages, au bit près, remplis seulement après le recalcul) ;
  - les commandes (gestes de la souris et du clavier, focus, bulles d'aide, rien à redessiner au repos) ;
  - le moteur des matières (aires exactes, ombres, dégradés, grain conforme à celui du navigateur).
- **Empreintes du son** : `tests/golden_presets.inc` garde une empreinte de la sortie des 30 presets d'usine, à
  44,1 et 48 kHz. Toute correction ou optimisation doit les laisser intactes. Elles dépendent de la bibliothèque
  mathématique et ne sont donc vérifiées qu'avec MSVC x64. On ne les régénère (`kbve_tests --print-golden`) que pour
  un changement de son voulu.
- **Banc du filtre OBS** : [obs/tests/harness](../obs/tests/harness) charge le filtre compilé dans le moteur d'OBS,
  sans interface. Il rejoue les gestes de la fenêtre des réglages et vérifie l'état après chacun. Il sert aussi à
  vérifier chaque zip de version.
- **Intégration continue** : [.github/workflows/ci.yml](../.github/workflows/ci.yml) compile et teste le cœur, les
  vues et la CLI sous Windows, Linux et macOS à chaque push, avertissements traités en erreurs.

Les fichiers audio de test restent hors du dépôt (voir [.gitignore](../.gitignore)).

## Construire

Windows, avec Visual Studio 2022 Build Tools et CMake :

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

Linux et macOS, avec GCC ou Clang et CMake :

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

L'option `-DKBVE_WARNINGS_AS_ERRORS=ON` traite les avertissements en erreurs, comme l'intégration continue.

Le plugin VST3 se construit avec l'option `-DKBVE_BUILD_VST3=ON` (CMake 3.25 ou plus récent, configuration
Release) : voir [vst3/README.md](../vst3/README.md).

Le filtre OBS se construit à part : voir [obs/README.md](../obs/README.md). Son banc de test se compile avec l'option
`-DKBVE_BUILD_OBS_HARNESS=ON` (voir [obs/tests/harness](../obs/tests/harness)).
