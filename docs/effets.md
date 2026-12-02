# Les effets

KB Voice Engine enchaîne onze effets, toujours dans le même ordre :

**Hauteur** (et sa correction) → **Compresseur** → **Coupe-bas** → **Modulateur en anneau** → **Résonateur** →
**Saturation** → **Bitcrusher** → **Filtre de bande** → **De-esser** → **Écho** → **Réverbération**

Un preset allume les effets dont il a besoin et règle chacun d'eux. Dans OBS, le **mode avancé** de la fenêtre du
filtre montre chaque effet dans sa carte : la case du titre l'active ou le coupe, **Régler ▸** affiche ses
réglages. Un effet coupé laisse passer la voix sans la changer.

Chaque effet a aussi sa **vue** dans le panneau d'affichage d'OBS (menu **Docks** → **KB Voice Engine**, ou bouton
**Afficher le panneau** du filtre). Les images de cette page sont ces vues, dessinées par le moteur sur une vraie
réplique.

- [La vue Preset](#la-vue-preset)
- [Lire une vue](#lire-une-vue)
- [Réglages rapides](#réglages-rapides)
- [Hauteur et correction](#hauteur-et-correction)
- [Compresseur](#compresseur)
- [Coupe-bas](#coupe-bas)
- [Modulateur en anneau](#modulateur-en-anneau)
- [Résonateur](#résonateur)
- [Saturation](#saturation)
- [Bitcrusher](#bitcrusher)
- [Filtre de bande](#filtre-de-bande)
- [De-esser](#de-esser)
- [Écho](#écho)
- [Réverbération](#réverbération)
- [Timbre (toute la chaîne)](#timbre-toute-la-chaîne)

## La vue Preset

![La vue Preset](images/panneau/preset.png)

C'est la vue par défaut en mode simple : elle explique le preset, sans détail de traitement.

1. **Le preset** : son nom, sa famille, et « modifié » dès qu'un réglage s'écarte des valeurs enregistrées
   (**Rétablir** les ramène).
2. **Ce qu'on entend**, en une phrase.
3. **La chaîne** : une pastille par module actif, dans l'ordre du traitement, avec sa valeur la plus parlante. Un
   point marque un module retouché (la bulle et le texte lu par les lecteurs d'écran le disent en mots). Un clic,
   ou les flèches puis Entrée au clavier, ouvre la vue du module.
4. **Les réglages rapides**, seulement s'ils ne sont pas neutres.
5. **Les niveaux** d'entrée (avant tout traitement) et de sortie (après tout) : moyenne sur 300 ms (barre) et
   crête échantillon maintenue 1,5 s (repère), sur la même échelle ; une alerte écrite signale une sortie proche
   de 0 dB.

## Lire une vue

![Vue du coupe-bas pendant un geste](images/panneau/geste-coupe-bas.png)

Toutes les vues partagent le même cadre, de haut en bas :

1. **Le nom de l'effet**, qui ouvre la liste des vues, et son **état**, toujours en haut à droite : *En direct*
   (la voix arrive), *En pause* (la voix s'est tue : la vue garde la dernière phrase, on peut régler dessus),
   *Pas de signal*, *Inactif* (effet coupé : le tracé reste, estompé).
2. **La légende**, la même partout : **Entrée** en gris (la voix qui arrive dans l'effet), **Preset** en trace large
   bleu soutenu (les valeurs enregistrées), **Réglage en cours** en trait fin bleu clair, par-dessus. Tant qu'on ne
   touche à rien, le trait court dans la trace.
3. **Quelques mesures**, en gras. Quand un réglage s'écarte du preset, l'ancienne valeur est rappelée :
   « Coupure 460 → 900 Hz ».
4. **Une phrase** qui dit ce que fait l'effet. Pendant un geste, elle cède la place à l'effet mesuré de ce geste
   (« Fréquence 900 Hz : graves −28 dB, médiums −13 dB »), et la mesure concernée est soulignée.
5. **Le tracé.** Les courbes glissent vers leur nouvelle forme quand un réglage bouge : on voit d'où elles partent
   et où elles vont. Le pointeur donne les valeurs exactes.

## Réglages rapides

Ils se placent par-dessus le preset, dans le mode simple comme dans le mode avancé. Ils restent quand on change de
preset et ne le marquent pas « modifié ».

- **Intensité** : la part de l'effet, de 0 % (la voix d'origine) à 100 % (la voix du preset). La voix d'origine
  est retardée exactement comme la voix traitée : le mélange ne crée pas d'effet de phase.
- **Décalage de hauteur** : en demi-tons, ajouté à la transposition du preset (+12 = une octave plus aiguë).
- **Volume** : le volume de sortie du filtre.

## Hauteur et correction

La **hauteur** transpose la voix (plus aiguë, plus grave) en gardant ou non sa couleur : les *formants*, ces
résonances qui font qu'une voix sonne « grande » ou « petite ». S'ils suivent la hauteur, la voix monte comme un
disque accéléré ; s'ils restent en place, la même personne parle simplement plus haut.

La **correction** ramène la voix sur des notes : c'est elle qui donne aux robots leur diction chantée ou leur
voix monocorde. Elle peut aussi amplifier l'intonation (une voix qui chante) ou l'aplatir (une voix sans émotion).

**Réglages** — Hauteur : *Transposition*, *Formants qui suivent la hauteur*, *Décalage des formants*, *Dosage*,
*Gain*. Correction : *Force*, *Notes permises* (douze cases), *Zone libre* (en deçà, la voix garde ses inflexions),
*Accroche* (la note est tenue tant que la voix ne s'en écarte pas plus), *Lissage* (passage d'une note à l'autre),
*Monocorde* (toute la voix sur une note), *Intonation* (1 = naturelle, 0 = plate, 2 = chantée), *Nouvelle note
après une coupure de* (chaque syllabe choisit sa note).

![Vue de la hauteur](images/panneau/hauteur.png)

**Dans le panneau** — La hauteur de la voix au fil du temps : la voix d'origine en gris, la voix produite en bleu.
Les lignes fines sont les notes permises, placées là où tombe la voix transposée ; celle sur laquelle la voix est
tenue en ce moment ressort, avec son nom en clair. Les détails (zone libre, hauteur moyenne) n'apparaissent que le
temps d'expliquer leur réglage.

**Utilisée par** — tous les robots ; Alien, Géant, Lutin, Démon, Fantôme, Console 8 bits, Hélium. Notes imposées :
KlubBot Original, KlubBot Clear, Assistante douce, Roger Roger, Centurion de chrome, GLaGLa, Console 8 bits.

## Compresseur

Il rapproche les passages forts et les passages faibles : la voix devient plus égale, plus « radio », et ne se
perd pas derrière la musique ou le jeu. Il fait deux choses, qui s'additionnent :

- le **nivellement** de KlubBot, une courbe qui remonte nettement les passages faibles et tasse les forts. C'est lui
  qui donne aux robots leur voix pleine et constante ; il remonte aussi le bruit de fond ;
- la **compression classique** : au-dessus du seuil, la voix ne monte plus que d'1 dB pour *taux* dB (coude doux).
  Elle ne remonte jamais les passages faibles : c'est celle d'une voix naturelle (Clean Speech).

**Réglages** — *Nivellement (courbe KlubBot)*, de 0 (aucun) à 1 (complet). Compression classique : *Seuil*, *Taux*
(1 = aucune ; seuil, attaque et retour sont alors grisés), *Attaque*, *Retour*. *Gain de compensation* : remonte
toute la voix après le compresseur.

![Vue du compresseur](images/panneau/compresseur.png)

**Dans le panneau** — En haut, l'enveloppe de la voix (son niveau toutes les 10 ms) avant et après le compresseur.
En dessous, le **gain appliqué** : sous 0 dB le compresseur baisse la voix, au-dessus il la remonte. Mesures :
l'écart entre passages forts et faibles (avant → après), la plus forte réduction, le gain moyen, le nivellement.
Le gain appliqué compte les deux compressions et la compensation.

**Utilisé par** — les cinq voix Voix et parole (compression classique ; Broadcast y ajoute 30 % de nivellement) ;
tous les robots ; Vieille radio, Téléphone,
Talkie-walkie, Mégaphone, Géant, Démon, Stade, Fête foraine, DJ old school.

## Coupe-bas

Il retire le grave sous une fréquence (12 dB par octave) : la voix s'allège, perd son côté sourd ou boueux.

**Réglages** — *Fréquence*.

Coupé, il garde un passe-haut à 1 Hz, qui ne retire que la composante continue (le décalage du zéro de certaines
cartes son) : rien d'audible.

![Vue du coupe-bas](images/panneau/coupe-bas.png)

**Dans le panneau** — La courbe du filtre (0 dB = voix inchangée) posée sur la silhouette grise de la voix qui y
entre : on voit quelle part de la voix est coupée. La fréquence de coupure est repérée sur l'axe. Mesures : la
coupure, puis l'effet par zone (« Graves −16 dB »).

**Utilisé par** — les cinq voix Voix et parole ; tous les robots.

## Modulateur en anneau

Il multiplie la voix par une onde, la *porteuse* : la voix devient métallique, hachée, synthétique. Une porteuse
fixe grésille ; une porteuse qui suit la hauteur de la voix donne un son électronique, sans grésillement.

**Réglages** — *Porteuse* (sa fréquence), *Porteuse suiveuse* (× la hauteur de la voix, 0 = fixe), *Part directe*,
*Redressement*, *Écart stéréo*, *Dosage*.

![Vue du modulateur en anneau](images/panneau/modulateur-en-anneau.png)

**Dans le panneau** — Au ralenti, sur la dernière phrase : la voix, la porteuse, et leur produit, en trois voies.
On voit la voix découpée par la porteuse. Mesures : fréquence de la porteuse (celle du moment si elle suit la
voix), suivi, dosage.

**Utilisé par** — KlubBot Original, KlubBot Clear, Assistante douce, Roger Roger, Centurion de chrome, Exterminator,
MUR-e, Alien, Démon.

## Résonateur

Il fait sonner une fréquence et ses harmoniques, comme une voix qui parle dans un tuyau ou une boîte en métal :
timbre métallique, voix de robot « en boîte ».

**Réglages** — *Fréquence*, *Harmoniques impaires seulement*, *Durée de résonance*, *Signal d'origine*,
*Résonance*.

![Vue du résonateur](images/panneau/resonateur.png)

**Dans le panneau** — Les pics de résonance (leurs fréquences repérées au-dessus) posés sur les harmoniques de la
voix, en gris : on voit quelles harmoniques de la voix tombent dans les résonances. La fondamentale est repérée
plus nettement que ses harmoniques. Mesures : fréquence,
harmoniques, durée pendant laquelle les résonances sonnent.

**Utilisé par** — KlubBot Original, KlubBot Clear, Assistante douce, Roger Roger, Centurion de chrome, GLaGLa, MUR-e,
Mégaphone, Alien.

## Saturation

Au-delà d'un seuil, elle arrondit les crêtes de la voix : chaleur légère, ou son rauque et poussé à fond. Avec
de l'asymétrie, elle ajoute des harmoniques paires, un son plus sale.

**Réglages** — *Intensité*, *Asymétrie*, *Dosage*, *Gain de sortie*.

![Vue de la saturation](images/panneau/saturation.png)

**Dans le panneau** — La courbe qui transforme l'entrée en sortie, la diagonale « sans effet », les seuils
(pointillés) où les crêtes commencent à s'arrondir, et en gris la répartition des niveaux de la voix : on voit
quelle part de la voix atteint la courbe. Avec de l'asymétrie, les deux seuils diffèrent : les crêtes d'un côté
s'arrondissent plus tôt que de l'autre. Mesures : intensité, part de la voix dans la courbe, seuil(s), dosage.

**Utilisée par** — Warm Voice, Roger Roger, Centurion de chrome, Exterminator, AL, Vieille radio, Téléphone, Talkie-walkie,
Mégaphone, Démon, Fête foraine, DJ old school.

## Bitcrusher

Il réduit la précision du son, comme les voix de synthèse et les consoles des années 80 : la voix est tenue par
paliers (fréquence d'échantillonnage réduite) et arrondie à quelques niveaux (résolution réduite). Grain numérique.

**Réglages** — *Fréquence d'échantillonnage*, *Résolution (bits)*, *Dosage*.

![Vue du bitcrusher](images/panneau/bitcrusher.png)

**Dans le panneau** — Au ralenti, quelques millisecondes de voix (en gris) et ses marches : les paliers tenus et
les niveaux de quantification. Mesures : échantillonnage, résolution, dosage.

**Utilisé par** — AL, MUR-e, Vieille radio, Téléphone, Talkie-walkie, Console 8 bits.

## Filtre de bande

Il réduit la voix à une bande de fréquences, comme un petit haut-parleur, une radio ou un téléphone, avec au
besoin une résonance au milieu (son nasillard) et une brillance (aigus relevés).

**Réglages** — *Coupe le grave sous*, *Coupe l'aigu au-dessus de*, *Pente raide*, *Résonance* (fréquence, gain,
finesse), *Brillance* (à partir de, gain), *Dosage*, *Gain de sortie*.

![Vue du filtre de bande](images/panneau/filtre-de-bande.png)

**Dans le panneau** — Comme le coupe-bas : la courbe du filtre sur la silhouette de la voix, les deux coupures
repérées sur l'axe (ici, la bande d'un téléphone). Mesures : la bande, puis l'effet par zone.

**Utilisé par** — presque tous les presets : il donne la couleur finale et ramène chaque voix au même niveau.

## De-esser

Il adoucit les sifflantes (« s », « ch », « z ») quand elles ressortent trop, sans toucher au reste de la voix.
C'est un module dynamique, qui n'agit que pendant les sifflantes, et pas un simple égaliseur.

Les canaux mélangés passent dans un passe-haut à la fréquence réglée. Quand la crête de cette bande dépasse le seuil,
une étagère d'aigus baisse la bande : 1 dB de plus pour 4 dB de dépassement, sans aller au-delà de la réduction
maximale, en 1 ms ; elle la relâche en 60 ms. Le grave et le médium ne bougent pas, et sans sifflante au-dessus du
seuil, la voix passe exactement telle quelle. Sans latence. Il vient après le filtre de bande, qui peut relever les
aigus, et avant l'écho et la réverbération, pour ne pas étaler les sifflantes.

**Réglages** — *Fréquence* (début de la bande des sifflantes, 5 à 8 kHz pour la plupart des voix), *Seuil*,
*Réduction max*.

![Vue du de-esser](images/panneau/de-esser.png)

**Dans le panneau** — Le niveau de la bande des sifflantes (crête toutes les 10 ms) avant et après le de-esser, et le
seuil en tireté ; en dessous, la baisse mesurée de cette bande là où la voix parle. Mesures : la part de la voix
réduite (de plus d'1 dB), la plus forte baisse, le seuil, la fréquence.

**Utilisé par** — les cinq voix Voix et parole : Clean Speech, Warm Voice, Broadcast, Soft Spoken, Clear & Present.

## Écho

La voix répétée à intervalles réguliers, chaque répétition plus faible et plus sombre que la précédente, comme un
écho à bande ou un écho de montagne. Les répétitions s'ajoutent à la voix, qui reste entière.

**Réglages** — *Temps entre les répétitions* (le changer fait glisser l'écho, comme une bande qui ralentit),
*Répétitions* (part de chaque répétition renvoyée), *Couleur des répétitions* (elles perdent leurs aigus à chaque
passage), *Gauche / droite* (ping-pong, sur une source stéréo), *Niveau des répétitions*.

![Vue de l'écho](images/panneau/echo.png)

**Dans le panneau** — Ce que devient un son bref : la voix en gris à l'instant zéro, puis chaque répétition en
barre, à son temps et à son niveau. On voit le rythme des répétitions et leur extinction ; le preset est un
repère à son niveau. Mesures : temps, nombre de répétitions audibles, niveau.

**Utilisé par** — Mégaphone, Alien, Fantôme, Écho de montagne, Stade, Fête foraine, DJ old school.

## Réverbération

La voix prolongée par les réflexions d'une pièce, de plus en plus denses, qui s'éteignent peu à peu (les aigus
d'abord) : d'une petite pièce à une cathédrale.

**Réglages** — *Taille de la pièce*, *Durée* (temps pour s'éteindre de 60 dB), *Couleur* (au-dessus, les aigus
s'éteignent plus vite : une pièce plus sourde), *Pré-délai* (silence avant les premières réflexions : une pièce
plus vaste), *Niveau de la réverbération*.

![Vue de la réverbération](images/panneau/reverberation.png)

**Dans le panneau** — Ce que devient un son bref : la courbe d'extinction de la réverbération, mesurée à 1 kHz. On
voit le pré-délai, la montée des réflexions, puis la pente de l'extinction. Mesures : durée mesurée (plus courte
que le réglage quand la couleur assourdit les aigus), taille, niveau.

**Utilisée par** — Vieille radio, Mégaphone, Géant, Lutin, Démon, Fantôme, Écho de montagne, Stade, Cathédrale,
Fête foraine, DJ old school.

## Timbre (toute la chaîne)

Cette vue ne montre pas un effet mais leur résultat : le spectre moyen de la dernière phrase, avant le moteur
(gris) et après, avec le preset et avec le réglage en cours, niveaux égalisés pour comparer le timbre et non le
volume.

![Vue du timbre](images/panneau/timbre.png)

**Brillance** : le centre de gravité du spectre ; plus il est à droite, plus la voix est claire. Tous les réglages
agissent sur cette vue : un geste donne son effet sur la brillance (« Coupe-bas · Fréquence 900 Hz : brillance
1027 → 1369 Hz »).
