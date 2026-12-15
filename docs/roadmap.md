# Roadmap

Le plan des prochaines versions de KB Voice Engine. Il part du code tel qu'il est (audit du 29 novembre 2026) et des
retours d'utilisateurs, notamment du monde de la diffusion : églises, écoles, petites structures de stream. Le
[README](../README.md#roadmap) en donne le résumé. Cette page donne, pour chaque fonctionnalité, sa raison, ses
dépendances, sa complexité, ses critères d'acceptation et ses risques.

Ce qui ne change pas d'une version à l'autre :

- Le son, le format des fichiers et les mesures sont dans le cœur C++ (`core/`), portable et sans dépendance : ils
  sont écrits une seule fois, pour le filtre OBS aujourd'hui et pour le plugin VST3 demain. Chaque hôte n'a qu'une
  couche mince.
- Dans le fil audio : aucune allocation, aucun verrou, aucune attente.
- Aucune valeur estimée n'est présentée comme une mesure.
- Une fonctionnalité n'est « terminée » qu'implémentée et testée : tests du cœur et des vues, banc d'essai du filtre
  OBS pour l'intégration.

## Où en est chaque version

| Version | Contenu | État |
|---|---|---|
| 0.1.0 | filtre OBS (Windows), 25 voix, dix effets, mode simple et avancé, presets personnels, panneau | publiée |
| 0.2.0 | diffusion : Clean Speech, de-esser, compression classique, latence et CPU, export et import des presets | publiée ; retours en cours |
| 0.2.1 | quatre voix « Voix et parole » : Warm Voice, Broadcast, Soft Spoken, Clear & Present | publiée ; bases de travail |
| 0.2.2 | fiabilité, après l'audit du code (voir plus bas) | publiée |
| 0.2.3 | performance et tests, suite de l'audit : modules coupés sans calcul, panneau qui ne fige plus OBS | publiée |
| 0.3.0 | plugin VST3 (un écran par module, bibliothèque, historique, A/B) ; son corrigé, aussi dans OBS | publiée |

## Ce que l'audit a trouvé

Avant la version 0.2 :

- **Latence** : le moteur connaissait déjà sa latence exacte (1049 échantillons à 44,1 kHz, soit 23,79 ms, et 1141
  à 48 kHz, soit 23,77 ms : deux périodes de 85 Hz pour l'analyse de hauteur, plus 8 échantillons pour le
  compresseur ; à peu près la même durée à toute fréquence). Il la compensait en interne pour mélanger voix d'origine et voix traitée sans effet de phase. Elle
  n'apparaissait que dans le journal d'OBS et dans la documentation (« environ 24 ms »), jamais dans le panneau.
- **CPU** : aucune mesure. Seul l'outil en ligne de commande chronométrait un rendu complet.
- **Presets** : les presets personnels étaient enregistrés dans `presets.json` (créer, enregistrer, supprimer), sans
  export, sans import, sans numéro de version. Le son d'un preset tient entièrement dans les réglages de la table
  (`core/include/kbve/Parameters.h`) : c'est elle qu'un fichier doit transporter.
- **Compresseur** : une seule courbe, le nivellement de KlubBot, qui remonte les passages faibles de près de 15 dB.
  Seul son dosage était réglable. Impossible, donc, de faire une compression légère qui ne remonte pas le bruit de
  fond.
- **Coupe-bas** : un passe-haut de 12 dB par octave, utilisable tel quel pour la parole.
- **De-esser** : absent.
- Un bug trouvé en passant : l'empreinte qui décide de redessiner la fenêtre quand un réglage devient actif ou grisé
  ne couvrait que les 32 premiers réglages. Corrigé en 0.2.

## Version 0.2.0 — la diffusion (publiée)

L'ordre suit les dépendances. Viennent d'abord ce qui sert à tous les presets sans toucher au son (latence, CPU) et
le format des presets, puis les traitements (compression classique, de-esser), enfin Clean Speech, qui en dépend.

### Latence lisible dans le panneau — terminé

- **Pourquoi** : en diffusion, la synchronisation entre la voix et l'image compte. L'utilisateur doit savoir ce
  que le filtre ajoute, et le distinguer de ce qui vient d'OBS.
- **Ce qui est fait** : une vue **Latence et CPU** dans le panneau.
  - La latence du traitement est donnée en millisecondes et en échantillons, étiquetée « exacte, fixée par le
    moteur ».
  - La partie OBS est séparée. La taille des blocs audio reçus est étiquetée « mesuré ». Le décalage de
    synchronisation de la source et le tampon audio d'OBS sont étiquetés « réglage » : valeur fixe, ou plafond
    s'il varie. OBS ne publie pas la valeur du moment de son tampon, et la vue le dit.
  - Rien n'est additionné. Un conseil dit de combien baisser le décalage de synchronisation de la source pour
    compenser le filtre (24 ms), et rappelle sa valeur actuelle. Il est relatif depuis la 0.2.2 : la vue ne peut pas
    savoir quel décalage la source aurait sans le filtre.
- **Dépendances** : la latence du moteur (existante) ; l'API d'OBS (`obs_get_audio_info2`,
  `obs_source_get_sync_offset`).
- **Complexité** : faible.
- **Critères d'acceptation** (tests des vues) :
  - la latence affichée est celle du moteur, étiquetée exacte ;
  - chaque valeur d'OBS est étiquetée mesurée ou réglage, aucune n'est estimée ni additionnée ;
  - le conseil de compensation est relatif au décalage actuel de la source ;
  - aucun texte ne déborde à 320, 420 et 560 px.
- **Risques** : les latences hors de portée du plugin (pilote, périphérique, écoute de contrôle) ne sont pas
  affichées. C'est voulu : la vue montre ce qu'elle sait.

### Coût CPU de chaque filtre — terminé

- **Pourquoi** : sur une machine modeste, savoir ce que coûte chaque instance du filtre.
- **Ce qui est fait** :
  - Le moteur mesure le temps de traitement de chaque bloc : deux lectures d'une horloge monotone, seulement si
    l'hôte le demande.
  - Les mesures passent au panneau par une file sans verrou.
  - La vue montre la part du temps réel d'un cœur (moyenne sur 1 s, pointe sur 3 s) et le temps de calcul d'un
    bloc.
- **Dépendances** : la file de mesures du cœur (existante).
- **Complexité** : moyenne.
- **Critères d'acceptation** (tests du cœur et des vues) :
  - le son est identique au bit près, avec ou sans mesure ;
  - aucune allocation ni verrou dans le fil audio ;
  - l'horloge est remplaçable, ce qui rend la mesure testable exactement ;
  - moyenne et pointe sont justes sur des blocs connus, et une mesure invalide est ignorée.
- **Risques** : la mesure compte le temps écoulé, pas le temps processeur. Une interruption par le système compte
  aussi, d'où des pointes possibles ; la vue le dit. Seul le moteur est mesuré : la couche OBS autour est
  négligeable.

### Export et import des presets — terminé

- **Pourquoi** : garder ses réglages, les partager, les transférer d'une machine à l'autre.
- **Ce qui est fait** :
  - **Format** : le format de fichier est dans le cœur (`core/include/kbve/PresetFile.h`), commun à tous les
    hôtes. C'est du JSON lisible, extension `.kbvoice`, avec un identifiant de format et un numéro de version.
  - **Boutons** : en mode avancé, la fenêtre du filtre propose **Exporter ce preset…** (avec ses retouches),
    **Exporter mes presets…** (tous les presets personnels dans un fichier) et **Importer des presets…**.
  - **Scripts** : les mêmes actions sont des appels du filtre (`kbve_export_presets`, `kbve_import_presets`).
- **Règles de sûreté** :
  - un import n'ajoute que des presets personnels ;
  - un nom déjà pris reçoit « (2) », « (3) »… : aucun preset n'est remplacé ;
  - un preset qui porte le nom d'un preset d'usine devient un preset personnel, et l'usine ne bouge pas.
- **Vérification à l'import** :
  - format et version reconnus : un fichier d'une version plus récente est refusé, avec la raison ;
  - réglages inconnus ignorés ;
  - valeurs hors plage ramenées dans leur plage ;
  - réglages absents pris dans les valeurs de base ;
  - noms nettoyés, taille et imbrication bornées ;
  - le compte rendu dit tout cela.

  L'import lit aussi le fichier `presets.json` du filtre, pour transférer tous ses presets d'un coup.
- **Dépendances** : la table des réglages ; l'API de fichiers d'OBS ; Qt pour les fenêtres de choix de fichier.
- **Complexité** : moyenne.
- **Critères d'acceptation** :
  - tests du cœur :
    - aller-retour exact de tous les presets d'usine ;
    - chaque refus et chaque remarque ;
    - caractères échappés et UTF-8 ;
  - banc OBS :
    - export du preset en cours et de tous les presets ;
    - import, renommage au réimport, protection des presets d'usine ;
    - fichiers refusés.
- **Risques** : les fenêtres de choix de fichier et de compte rendu (Qt) ne sont pas testées automatiquement (le
  banc passe par les appels du filtre) : elles demandent une validation à la main. Les réglages rapides (intensité,
  décalage de hauteur, volume) ne font pas partie des presets, et donc pas des fichiers.

### Compression classique — terminé

- **Pourquoi** : la « compression légère » de la parole doit tenir les pointes sans remonter le bruit de fond, ce
  que le nivellement de KlubBot ne sait pas faire.
- **Ce qui est fait** :
  - Le compresseur gagne une compression classique, qui s'ajoute au nivellement (en dB) : seuil, taux, attaque,
    retour, coude doux de 6 dB, et un gain de compensation.
  - Avec un taux de 1 (valeur par défaut), rien n'est calculé : tous les presets existants sonnent au bit près
    comme avant.
  - Dans la fenêtre, seuil, attaque et retour sont grisés tant que le taux vaut 1.
- **Dépendances** : le compresseur existant (détection par tranches de 8 échantillons).
- **Complexité** : moyenne.
- **Critères d'acceptation** (tests du cœur et banc OBS) :
  - courbe statique exacte ;
  - un son tenu à −6 dB ressort vers −15 dB (seuil −18 dB, taux 4) ;
  - sous le seuil, la voix passe intacte, au gain de compensation près ;
  - indépendante du découpage en blocs ;
  - neutralisée quand le module est coupé ;
  - réglages grisés comme prévu.
- **Risques** : le compresseur est placé avant le coupe-bas dans la chaîne, comme dans la voix de KlubBot. Un fort
  grondement peut donc déclencher la compression. Avec une compression légère, l'effet reste faible. Changer
  l'ordre des modules serait une refonte du moteur (voir « Plus tard »).

### De-esser — terminé

- **Pourquoi** : les sifflantes (« s », « ch ») agressent à l'écoute, surtout une fois la voix compressée ou
  éclaircie.
- **Ce qui est fait** : un vrai module DSP dynamique, et non un simple égaliseur.
  - Détection par un passe-haut sur les canaux mélangés.
  - Réduction d'une étagère d'aigus qui suit la crête de la bande des sifflantes : 1 dB de plus pour 4 dB de
    dépassement, sans aller au-delà de la réduction maximale ; attaque de 1 ms, retour de 60 ms.
  - Sans latence ; tant qu'aucune sifflante ne dépasse le seuil, la voix passe au bit près.
  - Placé après le filtre de bande (qui peut relever les aigus) et avant l'écho et la réverbération (pour ne pas
    étaler les sifflantes). Il a sa vue dans le panneau.
- **Dépendances** : les filtres biquadratiques du cœur ; la chaîne d'ombre des vues.
- **Complexité** : élevée (nouveau module, nouvelle vue, nouvel étage de la chaîne).
- **Critères d'acceptation** (tests du cœur et des vues) :
  - le grave et le médium restent intacts ;
  - une sifflante forte est réduite exactement de l'étagère attendue ;
  - après la sifflante, la voix revient au bit près ;
  - indépendant du découpage en blocs ; silence en entrée, silence en sortie ; aucune valeur non finie sur une
    entrée extrême ;
  - la vue montre la baisse là où passent les sifflantes, et plus rien avec une réduction maximale nulle.
- **Risques** : le seuil est absolu, il dépend donc du niveau d'entrée (le compresseur placé avant aide). Pendant
  une réduction, l'étagère baisse aussi les aigus qui ne sont pas des sifflantes, brièvement.

### Clean Speech — terminé

- **Pourquoi** : un traitement de la voix simple et immédiatement exploitable pour la diffusion. C'est la demande
  des églises et des écoles.
- **Ce qui est fait** : un preset d'usine, **Clean Speech**, premier de la famille **Voix et parole** (« Voice &
  Speech »), en tête de liste. Il enchaîne :
  - un coupe-bas à 90 Hz ;
  - une compression classique légère : 2,5:1 au-dessus de −18 dB crête, attaque de 10 ms, retour de 150 ms, sans
    nivellement KlubBot ;
  - un de-esser : 6 kHz, seuil −32 dB, 6 dB au plus.

  Rien d'autre.
- **Mesures sur le corpus de référence** :
  - niveau moyen identique à celui de la voix d'origine (−20,7 dBFS) ;
  - crête de −0,5 à −2,4 dBFS ;
  - le de-esser agit pendant environ 10 % du temps de parole, et les sifflantes les plus fortes perdent environ
    3 dB.
- **Dépendances** : la compression classique et le de-esser.
- **Complexité** : faible, une fois ces deux modules faits.
- **Critères d'acceptation** (tests du cœur et banc OBS) :
  - seuls ces trois modules sont actifs ;
  - le preset est retrouvé à l'identique depuis la table des réglages ;
  - sous le seuil, le gain est exactement celui de la compensation ;
  - le grave sous le coupe-bas est atténué ;
  - la description et la famille sont traduites, et la famille est en tête de liste.
- **Risques** : le preset a été réglé sur une voix de synthèse. Sur un vrai micro (bruit de pièce, niveau plus
  faible), le seuil de −18 dB peut ne pas être atteint. À valider sur de vrais micros.

### À suivre après la 0.2.0

- **Retours d'utilisation dans OBS**, sur ce que les tests automatiques ne couvrent pas :
  - les fenêtres d'export et d'import (Qt) ;
  - les vues De-esser et Latence et CPU du panneau, en direct ;
  - Clean Speech sur de vrais micros (niveau, seuil de la compression).
- **Captures** de la fenêtre du filtre pour la documentation.

## Version 0.2.1 — quatre voix « Voix et parole » (publiée)

- **Pourquoi** : compléter Clean Speech pour d'autres usages de la voix naturelle (narration, annonces, voix
  douce, jeu). Le projet ne prétend pas détenir la recette universelle d'une bonne voix : ces presets sont une
  **base collaborative d'amélioration sonore**, à faire évoluer avec les presets et les retours de la communauté.
- **Ce qui est fait** : quatre presets d'usine, construits sur Clean Speech, chacun avec sa signature.
  - **Warm Voice** : la chaleur. Saturation légère en harmoniques paires (3,6 % sur un son tenu), corps relevé vers
    180 Hz, air un peu adouci, compression douce (2:1).
  - **Broadcast** : la densité. 30 % de nivellement KlubBot et une compression ferme (4:1 au-dessus de −24 dB) ;
    corps plein vers 150 Hz, présence large.
  - **Soft Spoken** : la douceur. Dynamique presque intacte (1,5:1, attaque lente), creux dans la zone dure vers
    3 kHz, air adouci, sifflantes tenues de près.
  - **Clear & Present** : la clarté. Coupe-bas à 160 Hz, présence et air relevés de 5 dB, compression rapide (3:1).
- **Mesures sur le corpus**, toutes au niveau moyen de la voix d'origine (−20,7 dBFS) :

  | Voix | Écart forts / faibles | Présence (2–5 kHz) | Air (> 5 kHz) | Harmoniques |
  |---|---|---|---|---|
  | Clean Speech | 25,0 dB | −17,9 dB | −25,1 dB | 0,06 % |
  | Warm Voice | 26,2 dB | −19,9 dB | −27,9 dB | 3,6 % |
  | Broadcast | 19,6 dB | −18,7 dB | −23,3 dB | 0,2 % |
  | Soft Spoken | 26,7 dB | −19,2 dB | −28,0 dB | 0,02 % |
  | Clear & Present | 19,8 dB | −15,5 dB | −20,4 dB | 0,2 % |

  L'écart forts / faibles est l'écart entre les niveaux dépassés 90 % et 10 % du temps ; plus il est petit, plus la
  voix est dense. Présence et air sont la part d'énergie de chaque bande dans la voix.
- **Critères d'acceptation** (tests du cœur et banc OBS) :
  - les modules attendus sont actifs ;
  - chaque voix est retrouvée à l'identique depuis la table des réglages ;
  - chacune a sa différence de construction (saturation, nivellement, taux le plus bas, coupe-bas le plus haut) ;
  - description et famille traduites.
- **Risques** :
  - réglées sur une voix de synthèse : à affiner sur de vrais micros ;
  - Broadcast remonte aussi le bruit de la pièce (nivellement) ;
  - Warm Voice sature de façon audible, peut-être trop pour certaines voix.

## Version 0.2.2 — fiabilité (publiée)

Un audit complet du code (code mort, temps réel, fils d'exécution, robustesse, performance, tests) a précédé le
chantier VST3. Ses corrections sont rangées en lots ; le premier, le plus urgent, fait la 0.2.2. Le son des presets
ne change pas : une empreinte de la sortie des 30 presets d'usine, à 44,1 et 48 kHz, est vérifiée par les tests.

- **Entrée invalide** : un seul échantillon NaN ou infini rendait le filtre muet jusqu'au redémarrage d'OBS. L'entrée
  est maintenant assainie (NaN → 0, valeurs démesurées ramenées à ±1e6) ; si une sortie devenait malgré tout non
  finie, le moteur se remet à zéro et le journal d'OBS le dit. Un réglage non fini est ignoré.
- **Réactivation** : à la réactivation du filtre, ou quand le flux s'interrompt plus de 250 ms, le moteur repart de
  zéro ; avant, ~24 ms de vieille voix et les anciennes queues d'écho ressortaient.
- **« Réglages précédents »** : le choisir échange les retouches en cours et la sauvegarde ; « Annuler » revient aux
  valeurs du chargement ; le bouton « Défauts » d'OBS met d'abord les retouches de côté. Avant, la sauvegarde
  pouvait s'écraser elle-même.
- **Preset des filtres** : enregistré en valeur explicite et désigné par son identifiant ; un changement futur du
  preset par défaut ne touchera plus les filtres existants (ceux de la 0.2.1 sont épinglés à leur ouverture).
- **Courbes du coupe-bas, du filtre de bande et du résonateur** : elles isolent vraiment leur module (avant, le
  de-esser, l'écho, la réverbération et le volume s'y mêlaient).
- **Fils d'exécution et fichiers** : état de la fenêtre et fichier des presets protégés par des verrous ; import et
  export en une lecture et une écriture (300 presets importés en 0,03 s) ; fenêtres de fichier ouvertes après le
  clic ; aucune exception ne traverse la création du filtre ; plus d'erreur dans le journal à la fermeture d'OBS.
- **Divers** : mélange intensité/volume indépendant du découpage même pendant un changement ; moteur non préparé qui
  laisse passer le son ; CLI `--modules` qui connaît les 11 modules ; clé de traduction manquante ajoutée.

## Version 0.2.3 — performance et tests (publiée)

Les autres lots de l'audit, avant le chantier VST3. Le son des presets ne change pas en mono et en stéréo : les
empreintes des 30 presets d'usine, à 44,1 et 48 kHz, sont identiques à celles de la 0.2.1.

- **Une seule liste des modules** : le registre du cœur (`core/include/kbve/Modules.h`) donne l'ordre de la chaîne,
  l'étage de chaque vue, les pastilles de la vue Preset, les vues du panneau et les noms de la CLI. Les tables des
  réglages, des presets et des familles n'ont plus de taille écrite à la main. Code mort retiré.
- **Multicanal** : en 5.1 ou 7.1, les détecteurs (hauteur, de-esser) et l'envoi de la réverbération écoutent la
  paire avant, là où OBS place une source stéréo. Avant, la moyenne de tous les canaux faisait voir la voix plus bas
  qu'elle n'est. Le son en mono et en stéréo ne change pas.
- **Tests** : à 48 kHz (latence 1141 échantillons) et en 6 canaux ; test « tous les modules actifs » complet ; banc
  OBS dans le dépôt (`obs/tests/harness`), à 48 kHz ; intégration continue GitHub Actions (Windows, Linux, macOS),
  avertissements traités en erreurs.
- **CPU du moteur** : un module coupé, une fois son dosage posé à zéro, ne calcule plus. La hauteur ne garde que son
  analyse, dont la vue Hauteur et la porteuse suiveuse ont besoin. Rallumé, un module repart de son état de départ
  sous la montée du dosage, sans clic. Quelques calculs coûteux ne sont refaits que quand leur réglage bouge. À
  48 kHz en stéréo, un filtre coûte en moyenne 1,5 % d'un cœur au lieu de 2,4 % ; Clean Speech, 0,6 % au lieu de
  2,3 %. Le son des presets ne change pas (empreintes identiques).
- **Panneau** : les recalculs des vues des modules tournent dans un fil de travail. Tirer un curseur ne fige plus
  l'interface d'OBS : 0,2 ms pour lancer un recalcul, au lieu de 30 à 70 ms pour le faire. Les vues Preset et Latence
  et CPU se redessinent au plus quinze fois par seconde. Le fichier des presets personnels est gardé en mémoire tant
  qu'il ne change pas : avec 300 presets personnels, changer de preset prend 0,2 ms au lieu de 31 ms.

Problème connu : Alien sort environ 1,1 dB plus bas à 48 kHz qu'à 44,1 kHz. L'écart vient du module de hauteur
(formants décalés et intonation amplifiée) ; il sera repris avec le travail sur ce module. Corrigé dans la
version 0.3.0.

## Version 0.3.0 — plugin VST3 (publiée)

- **D'abord, dans le cœur** : identifiants numériques stables des réglages (un hôte VST3 enregistre ses
  automatisations par numéro) et table d'alias pour les renommages ; version des réglages enregistrés ; logique de la
  fenêtre sortie de la couche OBS (réglages grisés, « modifié », réglages rapides, presets personnels au format
  `.kbvoice`) ; lissage des réglages qui claquent quand on les bascule ; noms des presets d'usine traduisibles.
  Fait (jalon 2) : les numéros fixes et les alias, les valeurs normalisées et le texte des réglages, la logique de
  la fenêtre (réglages grisés, réglages rapides, annuler / rétablir, comparaison A/B, bibliothèque de presets), les
  textes traduits communs (`locale/`, noms des modules en anglais), les bascules sans clic, les formules des modules
  appelées par les vues, les niveaux gauche / droite et les préférences d'affichage.
  Fait (jalons 3 et 4) : le plugin (son égal à celui du moteur au bit près, latence déclarée à l'hôte, état au format
  `.kbvoice`, presets d'usine dans la liste de programmes de l'hôte, contrôle par le `validator` du SDK), le kit
  d'interface dessiné sans bibliothèque graphique, la fenêtre de la maquette et le modulateur en anneau complet, avec
  son écran. Fait (jalon 5) : l'écran de chaque module (la bande en direct en haut de chacun, puis la hauteur, le
  compresseur, le de-esser, le coupe-bas, le filtre de bande, le résonateur, la saturation, le bitcrusher, l'écho et la
  réverbération), puis la bibliothèque de presets (tiroir de la maquette, presets personnels en fichiers `.kbvoice`,
  preset personnel chargé gardé dans le projet), annuler / rétablir (100 gestes, gardés quand la fenêtre se ferme),
  la comparaison A/B, la fiche des paramètres (thème du module, bulles d'aide, mémorisés sur l'ordinateur) et les
  raccourcis clavier. Fait (jalon 6) : la publication, un zip pour le plugin (dossier au monogramme KB, licences du
  SDK et de VSTGUI jointes) et un pour le filtre OBS, qui reçoit les corrections du son ci-dessous.

- **Son, déjà corrigé pour cette version** :
  - quand les formants descendent (Alien, Géant, Démon), le niveau ne dépend plus de l'instant où la voix commence :
    il variait jusqu'à 5 dB d'une phrase à l'autre. La première marque de période d'un son voisé tombe désormais
    sur la crête de la voix, toujours au même endroit du cycle. L'écart d'Alien entre 44,1 et 48 kHz disparaît ;
  - KlubBot Clear garde l'intonation de KlubBot Original (1 au lieu de 1,5), retouchée à l'oreille dans OBS ;
  - plus de clic quand on bascule la pente raide du filtre de bande, le ping-pong de l'écho ou la fréquence du
    de-esser en pleine voix : fondu de 20 ms entre les deux trajets, fréquence qui glisse. Réglages tenus, le son
    ne change pas (empreintes des presets identiques).

- **Pourquoi** : utiliser le moteur dans n'importe quel logiciel audio. Un hôte VST3 compense la latence que le
  plugin lui déclare, ce qu'OBS ne fait pas.
- **Déjà prêt** :
  - le cœur portable (son, presets, latence, mesure du coût) ;
  - le format de presets commun : les mêmes fichiers `.kbvoice` passeront d'OBS au VST3 ;
  - les vues, dessinées sur une surface abstraite.
- **Dépendances** : le SDK VST3, sous licence MIT depuis sa version 3.8, et VSTGUI, livré avec (licence de type
  BSD), qui porte l'interface du plugin ; l'état du plugin, enregistré au format des presets.
- **Complexité** : élevée.
- **Critères d'acceptation** :
  - même son que le filtre OBS au bit près, à réglages égaux ;
  - latence déclarée à l'hôte ;
  - mêmes fichiers de presets ;
  - les vues du panneau dans l'interface du plugin.
- **Décision prise** : VSTGUI, livré avec le SDK, pour la vue et les événements de l'hôte, et un kit d'interface
  propre au projet (`viz/`), dessiné sans bibliothèque graphique ; Qt aurait été lourd dans un plugin.

## Plus tard (prévu, sans version)

- **Faire évoluer les voix « Voix et parole » avec la communauté** : presets envoyés (fichiers `.kbvoice`),
  retours sur de vrais micros. Chaque voix garde une signature reconnaissable à l'écoute : pas de presets qui ne
  seraient que des variantes de compression et d'égalisation.
- **Porte de bruit ou expandeur**, pour baisser le bruit de pièce entre les phrases. C'est une demande probable en
  diffusion, et ce serait un nouveau module. Décision produit.
- **Sonie (LUFS) dans le panneau**, utile en diffusion. Elle demande une pondération et des fenêtres de 400 ms et
  3 s ; la mesure irait dans le cœur, l'affichage dans les vues.
- **Ordre des modules réglable**, par exemple le coupe-bas avant le compresseur pour la parole. C'est une refonte du
  moteur, pas justifiée tant que la compression légère suffit.
- **Compilation automatique des versions** (GitHub Actions) ; **le filtre OBS et le plugin VST3 pour Linux et macOS**,
  à faire : contributions bienvenues (voir le [README](../README.md#linux-et-macos)).

## Décisions en attente

Documentées ici plutôt qu'implémentées arbitrairement :

1. **Niveau de Clean Speech** : il garde celui de la voix d'origine (choix actuel : on l'ajoute à un micro sans
   que le volume ne change), alors que les voix créatives sont toutes alignées sur KlubBot, environ 6,7 dB plus
   bas sur le corpus.
2. **Place de la famille Voix et parole** : en tête de la liste (choix actuel). Le preset des filtres neufs reste
   KlubBot Original.
3. **Seuil du de-esser** : absolu (choix actuel), ou relatif au niveau de la voix, plus robuste aux différences
   d'entrée mais plus complexe.
4. **Compensation de latence** : le panneau donne le décalage à régler (choix actuel). Le régler automatiquement
   changerait un réglage de la source, ce qui revient à l'utilisateur.
