# Cœur DSP : tout le son du moteur. Aucune dépendance externe, aucun appel système dans le
# traitement : utilisable par n'importe quel hôte (VST 2.x, OBS, autres formats, outil de test).
add_library(klubbot_core STATIC
  src/Chain.cpp
  src/Compressor.cpp
  src/Filter.cpp
  src/RingModulator.cpp
  src/Resonator.cpp
)

target_include_directories(klubbot_core PUBLIC include)
target_compile_features(klubbot_core PUBLIC cxx_std_17)
