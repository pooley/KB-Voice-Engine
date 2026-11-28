# Cœur DSP : tout le son du moteur. Aucune dépendance externe, aucun appel système dans le
# traitement : utilisable par n'importe quel hôte (VST 2.x, OBS, autres formats, outil de test).
add_library(klubbot_core STATIC
  src/BandFilter.cpp
  src/Bitcrusher.cpp
  src/Chain.cpp
  src/Compressor.cpp
  src/Engine.cpp
  src/Filter.cpp
  src/Pitch.cpp
  src/PitchCorrector.cpp
  src/PitchDetector.cpp
  src/RingModulator.cpp
  src/Resonator.cpp
  src/Saturator.cpp
)

target_include_directories(klubbot_core PUBLIC include)
target_compile_features(klubbot_core PUBLIC cxx_std_17)
