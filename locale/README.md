# Textes affichés

Les textes du moteur, communs à tous les hôtes (filtre OBS, plugin VST3) : libellés et aides des réglages, noms,
descriptions et familles des presets d'usine, noms des notes, textes des vues. Un fichier par langue, au format
`clé="valeur"` : `fr-FR.ini` et `en-US.ini`, avec les mêmes clés.

- Les noms des modules n'y sont pas : ils viennent du registre du cœur (`core/include/kbve/Modules.h`), en anglais
  dans toutes les langues (« Ring Modulator »). Les phrases qui les expliquent, elles, sont traduites.
- Un preset d'usine garde son identifiant dans le cœur (`core/include/kbve/Presets.h`) ; son nom affiché est la clé
  `Preset.Name.<identifiant>`. Le nom français est celui du cœur.
- Les textes propres à la fenêtre d'un hôte restent chez lui (`obs/data/locale` pour OBS). À la compilation, OBS
  copie ce dossier dans `data/engine` et lit les deux.
- Typographie française : espace insécable dans les guillemets « » et devant : ; ? ! %.

Le test du cœur (`tests/test_core.cpp`, `testLocaleFiles`) vérifie ces règles : mêmes clés dans chaque langue, un
libellé par réglage, un nom, une description et une famille par preset, la typographie française.

Licence MIT, comme le cœur.
