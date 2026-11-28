# Vues des modules : ce que fait chaque module, dessiné en direct à partir des mesures du cœur.
# Sans bibliothèque graphique : chaque hôte fournit sa surface de dessin (kbve/viz/Canvas.h). Le panneau OBS
# s'en sert aujourd'hui ; le plugin autonome reprendra les mêmes vues.
add_library(kbve_viz STATIC
  src/PitchView.cpp
)

target_include_directories(kbve_viz PUBLIC include)
target_link_libraries(kbve_viz PUBLIC kbve_core)
target_compile_features(kbve_viz PUBLIC cxx_std_17)
