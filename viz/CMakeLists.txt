# Vues des modules : ce que fait chaque module, dessiné en direct à partir des mesures du cœur.
# Sans bibliothèque graphique : chaque hôte fournit sa surface de dessin (kbve/viz/Canvas.h). Le panneau OBS
# s'en sert aujourd'hui ; le plugin autonome reprendra les mêmes vues.
add_library(kbve_viz STATIC
  src/ChainView.cpp
  src/Chrome.cpp
  src/Controls.cpp
  src/CurveView.cpp
  src/DeEsserView.cpp
  src/DynamicsScreen.cpp
  src/EchoView.cpp
  src/EnvelopeView.cpp
  src/Gesture.cpp
  src/Icons.cpp
  src/Library.cpp
  src/Sheet.cpp
  src/LiveBand.cpp
  src/Materials.cpp
  src/ModuleViews.cpp
  src/PerformanceView.cpp
  src/PitchScreen.cpp
  src/PitchView.cpp
  src/PresetView.cpp
  src/Raster.cpp
  src/ReverbView.cpp
  src/ResponseScreen.cpp
  src/ShapeScreen.cpp
  src/TailScreen.cpp
  src/ResponseView.cpp
  src/RingScope.cpp
  src/ScopeView.cpp
  src/ScreenStyle.cpp
  src/ShadowChain.cpp
  src/Spectrum.cpp
  src/SpectrumView.cpp
)

target_include_directories(kbve_viz PUBLIC include)
find_package(Threads REQUIRED)  # chaîne d'ombre : recalculs dans un fil de travail
target_link_libraries(kbve_viz PUBLIC kbve_core Threads::Threads)
target_compile_features(kbve_viz PUBLIC cxx_std_17)
