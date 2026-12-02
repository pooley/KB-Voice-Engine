# Filtre audio OBS natif du moteur KB Voice Engine (GPL v2 ou ultérieure, comme libobs).
# Construit à partir du modèle officiel obsproject/obs-plugintemplate (cmake/, CMakePresets.json).
#
# Windows :
#   cmake --preset windows-x64             (télécharge et compile la partie d'OBS nécessaire, une fois)
#   cmake --build --preset windows-x64
#   cmake --install build_x64 --config RelWithDebInfo   (C:\ProgramData\obs-studio\plugins par défaut)
cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

# Le panneau d'affichage (menu Docks) fait partie du plugin : API de l'interface d'OBS et Qt toujours utilisés.
set(ENABLE_FRONTEND_API ON)
set(ENABLE_QT ON)

include(compilerconfig)
include(defaults)
include(helpers)

# Cœur DSP du moteur (MIT), commun à toutes les versions : tout le son est là.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../core" "${CMAKE_CURRENT_BINARY_DIR}/kbve_core")
# Vues des modules (MIT), sans bibliothèque graphique : le panneau leur prête une surface de dessin Qt.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../viz" "${CMAKE_CURRENT_BINARY_DIR}/kbve_viz")

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
find_package(obs-frontend-api REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs OBS::obs-frontend-api Qt6::Core Qt6::Widgets kbve_core
                                                    kbve_viz)
target_compile_features(${CMAKE_PROJECT_NAME} PRIVATE cxx_std_17)

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE src/plugin-main.cpp
          src/kbve-accordion.cpp
          src/kbve-accordion.h
          src/kbve-filter.cpp
          src/kbve-filter.h
          src/kbve-preset-files.cpp
          src/kbve-preset-files.h
          src/kbve-dock.cpp
          src/kbve-dock.h
          src/qt-canvas.cpp
          src/qt-canvas.h
)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# Textes du moteur, communs à tous les hôtes (dossier locale/ du dépôt, MIT) : copiés dans data/engine du plugin, à côté
# des textes propres à OBS (data/locale) ; le plugin lit les deux (plugin-main.cpp).
file(GLOB KBVE_ENGINE_TEXTS "${CMAKE_CURRENT_SOURCE_DIR}/../locale/*.ini")
install(FILES ${KBVE_ENGINE_TEXTS} DESTINATION "${CMAKE_PROJECT_NAME}/data/engine")
add_custom_command(
  TARGET ${CMAKE_PROJECT_NAME}
  POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/rundir/$<CONFIG>/${CMAKE_PROJECT_NAME}/engine"
  COMMAND "${CMAKE_COMMAND}" -E copy ${KBVE_ENGINE_TEXTS} "${CMAKE_CURRENT_BINARY_DIR}/rundir/$<CONFIG>/${CMAKE_PROJECT_NAME}/engine"
  COMMENT "Copie des textes du moteur dans le rundir"
  VERBATIM
)

# Banc de test de la couche OBS (sans interface) : charge le module compilé dans le moteur d'OBS et rejoue les gestes de
# la fenêtre des réglages. Hors de la compilation par défaut ; voir tests/harness/README.md.
option(KBVE_BUILD_OBS_HARNESS "Compiler le banc de test de la couche OBS" OFF)
if(KBVE_BUILD_OBS_HARNESS)
  add_executable(kbve-obs-harness tests/harness/harness.cpp)
  target_link_libraries(kbve-obs-harness PRIVATE OBS::libobs kbve_core)
  target_compile_features(kbve-obs-harness PRIVATE cxx_std_17)
endif()
