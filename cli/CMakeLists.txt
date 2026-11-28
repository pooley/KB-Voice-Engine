# kbve-render : traite un fichier WAV avec le moteur, comme le ferait un hôte temps réel.
add_executable(kbve-render
  src/main.cpp
  src/WavFile.cpp
)
target_link_libraries(kbve-render PRIVATE kbve_core)
