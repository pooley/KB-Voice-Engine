# Filtre OBS « KB Voice Engine »

Filtre audio natif pour OBS Studio, autour du cœur du moteur ([`../core/`](../core/)). Construit à partir
du modèle officiel [obsproject/obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate)
(dossier `cmake/`, `CMakePresets.json`). Licence : GPL v2 ou ultérieure ([LICENSE](LICENSE)).

## Construire (Windows)

Prérequis : Visual Studio 2022 Build Tools (C++, SDK Windows 10.0.22621), CMake 3.28 ou plus récent.

```
cmake --preset windows-x64
cmake --build --preset windows-x64
```

La première configuration télécharge les sources d'OBS 31.1.1 et ses dépendances précompilées, toutes
vérifiées par empreinte SHA-256 ([buildspec.json](buildspec.json)), puis compile la partie d'OBS dont le
plugin a besoin. Le plugin construit avec OBS 31.1.1 fonctionne avec les versions plus récentes.

## Installer

```
cmake --install build_x64 --config RelWithDebInfo
```

Le plugin s'installe dans `C:\ProgramData\obs-studio\plugins\kb-voice-engine\`. Redémarre OBS pour le
charger.

## Utiliser

Dans les filtres d'une source audio : **+** → **KB Voice Engine**.

- Cadre **Preset**, comme dans un plugin audio :
  - la liste propose les presets d'usine (KlubBot Original, Assistante douce, Roger Roger, Centurion de chrome,
    Exterminator, GLaGLa, AL, MUR-e), puis vos presets « (perso) » ; choisir un preset remplit tous les
    réglages, et toute retouche le marque « — modifié » ;
  - **Annuler les modifications** (actif dès qu'une retouche existe) revient aux valeurs enregistrées ;
  - **Enregistrer les modifications dans « … »** (presets perso seulement : ceux d'usine ne changent pas) ;
  - **Supprimer « … »** (presets perso seulement, deux clics ; le son ne change pas) ;
  - **Nom du nouveau preset** + **Créer le preset avec ces réglages** : nouveau preset perso (un nom déjà pris
    reçoit un numéro ; aucun preset n'est remplacé) ;
  - filet de sécurité : des retouches abandonnées (changement de preset, annulation) sont gardées dans le preset
    « Réglages précédents (perso) ».
  Les presets perso sont dans `presets.json`, dossier `plugin_config/kb-voice-engine` de la configuration
  d'OBS, et servent à toutes les sources.
- Un groupe par module, dans l'ordre de la chaîne : **Hauteur**, **Correction de hauteur**, **Compresseur**,
  **Coupe-bas**, **Modulateur en anneau**, **Résonateur**, **Saturation**, **Bitcrusher**, **Filtre de bande**.
  La case du groupe active ou coupe le module ; ses curseurs le règlent, en direct et sans clic.

Latence : environ 24 ms (OBS ne la compense pas, comme pour tout filtre audio).

## Panneau d'affichage

Bouton **Afficher le panneau**, en tête de la fenêtre du filtre (ou menu **Docks** → **KB Voice Engine**) :
un panneau ancrable qui montre en direct ce que fait un module du filtre choisi (liste **Filtre**, une entrée
par source qui porte le filtre ; liste **Vue**). La fenêtre du filtre ne sait pas dessiner, d'où ce panneau :
ancré à côté d'elle, il montre l'effet des curseurs pendant qu'on les tire.

Vue **Hauteur** :
- **Voix d'origine** (gris) : la hauteur détectée de la source.
- **Réglage en cours** (trait vif) et **Preset enregistré** (trace large et claire, dessous) : la hauteur de
  la voix produite. Les deux sont recalculées sur les dernières secondes à chaque retouche : on voit tout de
  suite ce que change un réglage, même sur une phrase déjà passée. La courbe glisse vers sa nouvelle forme en
  un cinquième de seconde, pour qu'on voie d'où elle part et où elle va. Sans retouche, le trait court dans la
  trace.
- **Notes permises** et **zone libre** (là où la voix garde ses inflexions), placées là où tombe la voix
  transposée ; note du mode **monocorde** ; **hauteur moyenne** autour de laquelle l'intonation est amplifiée.
- Quand la voix se tait, la vue s'arrête sur la dernière phrase : on peut régler sur elle. Le pointeur
  affiche les valeurs exactes à un instant.
