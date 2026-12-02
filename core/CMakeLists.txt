# Cœur DSP : tout le son du moteur. Aucune dépendance externe, aucun appel système dans le
# traitement : utilisable par n'importe quel hôte (VST 2.x, OBS, autres formats, outil de test).
add_library(kbve_core STATIC
  src/BandFilter.cpp
  src/Bitcrusher.cpp
  src/Chain.cpp
  src/Compressor.cpp
  src/DeEsser.cpp
  src/Delay.cpp
  src/Engine.cpp
  src/FileIO.cpp
  src/Filter.cpp
  src/ParameterValues.cpp
  src/Pitch.cpp
  src/PitchCorrector.cpp
  src/PitchDetector.cpp
  src/Preferences.cpp
  src/PresetFile.cpp
  src/PresetLibrary.cpp
  src/RingModulator.cpp
  src/Resonator.cpp
  src/Reverb.cpp
  src/Saturator.cpp
  src/Texts.cpp
)

target_include_directories(kbve_core PUBLIC include)
target_compile_features(kbve_core PUBLIC cxx_std_17)
