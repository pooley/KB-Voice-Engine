# Filtre OBS « KB Voice Engine »

Filtre audio natif pour OBS Studio, autour du cœur du moteur ([`../core/`](../core/)). Construit à partir
du modèle officiel [obsproject/obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate)
(dossier `cmake/`, `CMakePresets.json`). Licence : GPL v2 ou ultérieure ([LICENSE](LICENSE)).

## Construire (Windows)

Prérequis : Visual Studio 2022 Build Tools (C++, SDK Windows 10.0.22621), CMake 3.28 ou plus récent.

```
cmake --preset windows-x64
cmake --build --preset windows-x64
```

La première configuration télécharge les sources d'OBS 31.1.1 et ses dépendances précompilées, toutes
vérifiées par empreinte SHA-256 ([buildspec.json](buildspec.json)), puis compile la partie d'OBS dont le
plugin a besoin. Le plugin construit avec OBS 31.1.1 fonctionne avec les versions plus récentes.

## Installer

Sans compiler : le zip de la page [Releases](https://github.com/pooley/KB-Voice-Engine/releases), à
décompresser dans `C:\ProgramData\obs-studio\plugins\` (voir le [README](../README.md#installer-dans-obs)).

Depuis le build :

```
cmake --install build_x64 --config RelWithDebInfo
```

Le plugin s'installe dans `C:\ProgramData\obs-studio\plugins\kb-voice-engine\`. Redémarre OBS pour le
charger.

## Utiliser

Dans les filtres d'une source audio : **+** → **KB Voice Engine**.

La fenêtre s'ouvre en **mode simple** : on choisit un preset, puis on dose avec les **réglages rapides**. La case
**Mode avancé** ajoute chaque module et la création de presets perso ; les réglages rapides restent actifs.

- **Réglages rapides**, par-dessus le preset (ils n'en font pas partie : ils restent quand on change de preset, et
  ne le marquent pas « modifié ») :
  - **Intensité** : part de l'effet, de 0 % (voix d'origine) à 100 % (voix du preset) ; la voix d'origine est
    retardée comme la voix traitée, pour un mélange sans effet de phase ;
  - **Décalage de hauteur** : en demi-tons, ajouté à la transposition du preset ;
  - **Volume** : volume de sortie du filtre.
- Cadre **Preset**, comme dans un plugin audio :
  - la liste range les presets d'usine par famille — **Voix et parole** (Clean Speech, Warm Voice,
    Broadcast, Soft Spoken, Clear & Present), **Robots** (KlubBot
    Original, KlubBot Clear, Assistante douce,
    Roger Roger, Centurion de chrome, Exterminator, GLaGLa, AL, MUR-e), **Radio et téléphone** (Vieille radio,
    Téléphone, Talkie-walkie, Mégaphone), **Créatures** (Alien, Géant, Lutin, Démon, Fantôme), **Lieux** (Écho de montagne,
    Stade, Cathédrale), **Fun** (Console 8 bits, Hélium, Fête foraine, DJ old school) —, puis **Mes presets** (vos
    presets « (perso) ») ; choisir un preset remplit tous les réglages, et toute retouche le marque « — modifié » ;
  - **Annuler les modifications** (actif dès qu'une retouche existe) revient aux valeurs enregistrées ;
  - en mode avancé seulement :
    - **Enregistrer les modifications dans « … »** (presets perso seulement : ceux d'usine ne changent pas) ;
    - **Supprimer « … »** (presets perso seulement, deux clics ; le son ne change pas) ;
    - **Nom du nouveau preset** + **Créer le preset avec ces réglages** : nouveau preset perso (un nom déjà
      pris reçoit un numéro ; aucun preset n'est remplacé) ;
    - **Exporter ce preset…** : le preset en cours, avec ses retouches, dans un fichier `.kbvoice` (du JSON
      lisible, avec un numéro de version) ;
    - **Exporter mes presets…** : tous les presets perso dans un seul fichier, pour une autre machine ;
    - **Importer des presets…** : les presets d'un fichier `.kbvoice` (ou d'un `presets.json` du plugin) rejoignent
      « Mes presets ». Le fichier est vérifié : version plus récente, autre format ou JSON invalide sont refusés ;
      réglages inconnus ignorés, valeurs hors plage ramenées. Un compte rendu le dit. Aucun preset n'est remplacé :
      un nom déjà pris reçoit « (2) », et un preset au nom d'un preset d'usine devient un preset perso ;
  - filet de sécurité : des retouches abandonnées (changement de preset, annulation) sont gardées dans le preset
    « Réglages précédents (perso) ».
  Les presets perso sont dans `presets.json`, dossier `plugin_config/kb-voice-engine` de la configuration
  d'OBS, et servent à toutes les sources.
- En mode avancé, les modules en accordéon, dans l'ordre de la chaîne, sous leur nom anglais, le même dans toutes
  les langues : **Pitch & Correction** (hauteur), avec à part **Correction de hauteur**, **Compressor**
  (compresseur), **Low Cut** (coupe-bas), **Ring Modulator** (modulateur en anneau), **Resonator** (résonateur),
  **Saturator** (saturation), **Bitcrusher**, **Band Filter** (filtre de bande), **De-esser**, **Delay** (écho),
  **Reverb** (réverbération).
  - La case du titre montre et change l'état du module (actif ou coupé), même replié.
  - **Régler ▸**, sur la ligne du titre à droite, déplie ses curseurs (le module ouvert jusque-là se replie) ;
    **Replier ▴**, au même endroit, les range. Replié, un module tient sur une ligne. Les curseurs règlent le
    son en direct et sans clic.
  - Le panneau d'affichage suit : il montre la vue du module ouvert.
  - Un module coupé se déplie aussi, mais son contenu est grisé (comportement d'OBS) : on l'active pour le
    régler.

Latence du traitement : 23,8 ms (1049 échantillons à 44,1 kHz), la même quels que soient le preset et les
modules actifs ; la vue **Latence et CPU** du panneau l'affiche. OBS ne compense pas la latence des filtres audio : si
la voix semble en retard sur l'image, baissez de 24 ms le décalage de synchronisation de la source (Propriétés audio
avancées : à 0, réglez-le à −24 ms).

Lisibilité des vues : les courbes gardent leurs rôles (voix d'origine en gris, preset en trace large, réglage
en cours en trait vif) ; un liseré de la couleur du fond détache le trait vif et la voix d'origine de ce
qu'ils croisent, et les zones sont d'un gris neutre qui ne noie aucune courbe.

## Panneau d'affichage

Bouton **Afficher le panneau**, en tête de la fenêtre du filtre (ou menu **Docks** → **KB Voice Engine**) :
un panneau ancrable qui montre en direct ce que fait un module du filtre choisi. La fenêtre du filtre ne sait
pas dessiner, d'où ce panneau : ancré à côté d'elle, il montre l'effet des curseurs pendant qu'on les tire.
- Le **nom de la vue**, en tête, ouvre la liste des vues (clic, ou clic droit n'importe où). Ouvrir un module
  dans la fenêtre du filtre affiche aussi sa vue.
- La liste **Filtre** n'apparaît que si plusieurs sources portent le filtre.
- Prévu pour un panneau étroit (320 px et plus) : quand la place manque, les informations secondaires
  disparaissent (description, mesures en trop, noms de zones) plutôt que de tout rétrécir.

La **vue Preset** est la vue par défaut en mode simple : le preset (nom, famille, « modifié » et **Rétablir**), ce
qu'on entend en une phrase, la chaîne des modules actifs (pastilles avec leur valeur clé, un point sur celles qu'on
a retouchées ; clic, ou flèches et Entrée, pour ouvrir la vue d'un module), les réglages rapides s'ils ne sont pas
neutres, et les niveaux d'entrée et de sortie (moyenne et crête échantillon, alerte près de 0 dB). En mode avancé,
le panneau suit le module ouvert dans la fenêtre du filtre.

Toutes les vues partagent le même cadre, de haut en bas :
1. **Nom** du module et **état**, toujours en haut à droite : **En direct** (voix reçue), **En pause** (la voix
   s'est tue : la vue s'arrête sur la dernière phrase, on peut régler sur elle), **Pas de signal** (aucune voix
   reçue : une phrase dit quoi faire), **Inactif** (module coupé : le tracé reste, estompé).
2. **Légende**, la même partout : **Entrée** (gris : la voix qui entre dans le module), **Preset** (trace large,
   bleu soutenu : les valeurs enregistrées), **Réglage en cours** (trait fin, bleu clair, par-dessus). Sans
   retouche, le trait court dans la trace.
3. **Mesures** : quelques valeurs clés, en gras ; quand le réglage en cours diffère du preset, la valeur du
   preset est rappelée (« Coupure 460 → 900 Hz »).
4. **Description** : ce que fait le module, en une phrase sans chiffres. Pendant un geste, elle cède la place à
   l'explication du réglage qui bouge, avec son effet mesuré (« Fréquence 900 Hz : graves −28 dB, médiums
   −13 dB »), et la mesure de ce réglage est soulignée ; le tout s'efface trois secondes après le dernier geste.
5. Le **tracé**, puis son axe. Le pointeur affiche les valeurs exactes en un point.

Un réglage qui change ne fait pas sauter les courbes : elles glissent vers leur nouvelle forme en un cinquième de
seconde. La vue Hauteur et les vues des modules ne se redessinent que si ce qu'elles montrent change (voix
reçue, réglage, animation en cours) : en pause, elles ne coûtent rien. Les vues **Preset** et **Latence et CPU**
suivent les niveaux et la charge : elles se redessinent, au plus quinze fois par seconde, tant que la source envoie du
son, même du silence. Les vues des modules recalculent la voix des dernières secondes à part, hors du fil de
l'interface d'OBS : tirer un curseur ne la fige pas.

Vue **Pitch & Correction** :
- **Entrée** : la hauteur détectée de la source ; **Preset** et **Réglage en cours** : la hauteur de la voix
  produite, recalculées sur les dernières secondes à chaque retouche (même sur une phrase déjà passée).
- **Notes permises** (ou note du mode **monocorde**), placées là où tombe la voix transposée. La **zone
  libre** et la **hauteur moyenne** n'apparaissent que le temps d'expliquer leur réglage.
- Mesures : transposition, notes permises (ou monocorde, ou correction coupée), intonation, force.

Vues des modules, une par module de la chaîne. Chacune montre ce qui entre dans le module et ce qui en sort, sur
la dernière phrase :
- **Compressor** : l'enveloppe de la voix avant et après, et dessous le **gain appliqué** (sortie − entrée) :
  sous 0 dB le module baisse, au-dessus il remonte. Mesures : écart entre passages forts et faibles (avant →
  après), plus forte réduction, gain moyen, dosage.
- **Low Cut** et **Band Filter** : la courbe du filtre (0 dB = inchangé) posée sur la silhouette de la voix
  qui y entre ; les fréquences de coupure repérées sur l'axe ; l'effet par zone (« Graves −16 dB »).
- **Resonator** : les pics de résonance (fréquences repérées au-dessus) sur les harmoniques de la voix, à une
  échelle plus serrée ; mesures : fréquence, harmoniques, durée pendant laquelle les résonances sonnent.
- **Ring Modulator** : au ralenti, la voix, la porteuse et leur produit, en trois voies ; mesures :
  fréquence de la porteuse (celle du moment si elle suit la voix), suivi, dosage.
- **Saturator** : la courbe **Entrée** → **Sortie**, la diagonale « sans effet », les seuils où les crêtes
  s'arrondissent (un de chaque côté : ils diffèrent avec de l'asymétrie), et la silhouette des niveaux de la voix ;
  mesures : intensité, part de la voix dans la courbe, seuil(s), dosage.
- **Bitcrusher** : au ralenti, la voix et ses marches (paliers de maintien, niveaux de quantification) ;
  mesures : échantillonnage, résolution, dosage.
- **De-esser** : le niveau de la bande des sifflantes avant et après, le seuil en tireté, et dessous la baisse
  mesurée de cette bande là où la voix parle ; mesures : part de la voix réduite, plus forte baisse, seuil,
  fréquence.
- **Delay** : ce que devient un son bref (la voix, à l'instant zéro) : chaque répétition en barre, à son temps et à
  son niveau, le preset en repère ; on voit le rythme des répétitions et leur extinction. Mesures : temps,
  répétitions audibles, niveau.
- **Reverb** : ce que devient un son bref : la courbe d'extinction de la réverbération à 1 kHz (pré-délai,
  montée des réflexions, extinction). Mesures : durée mesurée (extinction de 60 dB à 1 kHz ; plus courte que le
  réglage quand la couleur assourdit les aigus), taille, niveau.

Ces vues et la vue Timbre lisent des copies du moteur (le même code, mono) sur la voix des 3 dernières
secondes : calculées seulement quand l'une d'elles est à l'écran.

Vue **Timbre** :
- Spectre moyen de la dernière phrase : **Entrée** (voix d'origine), **Preset** et **Réglage en cours**, niveaux
  égalisés pour comparer le timbre et non le volume ; zones nommées (graves, médiums, présence, aigus).
- **Brillance** (repère en pointillés) : le centre de gravité du spectre ; plus il est à droite, plus la voix est
  claire. Mesures : la brillance comparée à la référence (le preset s'il est retouché, sinon la voix d'origine),
  puis les deux zones qui changent le plus.
- Tous les réglages du moteur agissent sur cette vue : un geste donne son effet sur la brillance
  (« Coupe-bas · Fréquence 900 Hz : brillance 1027 → 1369 Hz »).

Vue **Latence et CPU** (en fin de liste) :
- **Latence** : celle du traitement de ce filtre, exacte (fixée par le moteur, en ms et en échantillons) ; puis,
  séparés, ce qu'OBS en dit : la taille des blocs audio reçus (mesurée), le décalage de synchronisation de la source
  et le tampon audio d'OBS (réglages ; quand le tampon varie, OBS ne publie que son plafond, et la vue le dit).
  Rien n'est estimé ni additionné. Un conseil dit de combien baisser le décalage de synchronisation de la source
  pour compenser le filtre, et rappelle sa valeur actuelle (la vue ne peut pas savoir quel décalage la source aurait
  sans le filtre : une caméra peut en demander un).
- **CPU** : la part du temps réel d'un cœur prise par ce filtre (moyenne sur 1 s, pointe sur 3 s) et le temps de
  calcul d'un bloc, mesurés dans le fil audio (deux lectures d'horloge par bloc, sans verrou). C'est du temps écoulé :
  le système peut ajouter des pointes. Un module coupé ne coûte presque rien ; la hauteur coupée garde son analyse
  (la vue Hauteur la montre).
