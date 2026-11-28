# KB Voice Engine : moteur de voix de robot (cœur DSP portable + hôtes)
#
# Cibles :
#   kbve_core    cœur DSP, sans dépendance (ni OBS, ni framework audio)
#   kbve_viz     vues des modules, sans bibliothèque graphique (chaque hôte fournit sa surface de dessin)
#   kbve-render  outil en ligne de commande : traite un fichier WAV avec le moteur
#   kbve_tests   tests du cœur et des vues (ctest)
#
# Construction (Windows, Visual Studio 2022 Build Tools) :
#   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
#   ctest --test-dir build -C Release
cmake_minimum_required(VERSION 3.21...4.4)

project(KBVoiceEngine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Bibliothèque d'exécution C++ intégrée aux binaires : un plugin livré ne dépend d'aucun
# redistribuable Visual C++ installé chez l'utilisateur.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(KBVE_BUILD_CLI "Construire l'outil en ligne de commande kbve-render" ON)
option(KBVE_BUILD_TESTS "Construire les tests du cœur DSP" ON)

if(MSVC)
  # /utf-8 : sources et commentaires en UTF-8 ; /fp:precise (défaut) gardé volontairement :
  # le même calcul doit donner le même résultat dans tous les hôtes.
  add_compile_options(/W4 /permissive- /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_subdirectory(core)
add_subdirectory(viz)

if(KBVE_BUILD_CLI)
  add_subdirectory(cli)
endif()

if(KBVE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
