# Plugin VST3

Le moteur de KB Voice Engine en plugin VST3, pour les logiciels audio (Audacity 4 par exemple). En construction pour
la version 0.3.0 : pas encore d'interface (le logiciel audio affiche ses propres curseurs).

## Ce que l'hôte voit

- Les réglages du moteur (tous sauf les notes permises de la correction, qu'éditera l'interface), avec leurs numéros
  fixes : un projet retrouve ses automatisations. Titre « Module · Réglage » (nom du module en anglais, réglage dans
  la langue du système, français ou anglais), valeur affichée avec son unité, saisie au clavier.
- Les trois réglages rapides : intensité, décalage de hauteur, volume.
- Le contournement (bypass) : un fondu vers la voix d'origine, retardée de la latence, sans clic.
- Les 30 presets d'usine, dans la liste de presets (programmes) du logiciel audio, noms traduits : en choisir un
  donne ses valeurs à tous les réglages du moteur (réglages rapides et contournement inchangés).
- Chaque changement s'applique à l'échantillon près, même au milieu d'un bloc.
- L'état enregistré dans le projet : les valeurs exactes des réglages (un document `.kbvoice`), les réglages
  rapides, le contournement et le dernier preset d'usine choisi (par son identifiant ; les retouches faites depuis
  sont gardées).

## Mesures

Le moteur mesure la voix d'entrée (canaux mélangés), la hauteur, les niveaux (gauche et droite) et le coût du
traitement. Ces mesures passent du traitement au contrôleur par l'échange de données du SDK (ou ses messages, chez un
hôte qui ne l'a pas), par blocs de taille fixe, sans allocation ni attente dans le fil audio : l'interface (à venir)
en tirera ses vues, comme le panneau d'OBS. Sans interface ouverte, elles sont jetées au fur et à mesure.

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
- Après chaque compilation, le `validator` du SDK vérifie le plugin ; `ctest` le relance, ainsi que les tests du
  plugin (`tests/test_vst3.cpp`) : réglages vus par l'hôte, rendu identique au moteur seul au bit près
  (automatisation au milieu d'un bloc, contournement, mono et stéréo), état relu tel quel ; et le banc d'hôte
  (`tests/test_host.cpp`), qui charge le vrai paquet compilé comme un logiciel audio : fabrique, branchement du
  traitement et du contrôleur, son identique au moteur seul, mesures passées par l'échange de données de l'hôte,
  état relu par une autre instance.
- L'intégration continue (GitHub Actions, tâche « Windows (VST3) ») fait tout cela à chaque envoi et garde le
  plugin compilé quatorze jours (artefact `KB-Voice-Engine-vst3-windows-x64`) : de quoi l'essayer sans compiler.

## Identité

Le plugin se présente comme « KB Voice Engine » (fabricant « KB Voice Engine », catégorie Fx / Vocals). Ses deux
identifiants de classe (`src/Ids.h`) sont fixés pour toujours : un logiciel audio retrouve par eux le plugin d'un
projet enregistré.

Licence MIT, comme le cœur. VST est une marque déposée de Steinberg Media Technologies GmbH.
