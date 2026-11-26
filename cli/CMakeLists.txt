# klubbot-render : traite un fichier WAV avec le moteur, comme le ferait un hôte temps réel.
add_executable(klubbot-render
  src/main.cpp
  src/WavFile.cpp
)
target_link_libraries(klubbot-render PRIVATE klubbot_core)
