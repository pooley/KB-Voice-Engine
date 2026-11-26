# Filtre audio OBS natif du moteur KlubBot (GPL v2 ou ultérieure, comme libobs).
# Construit à partir du modèle officiel obsproject/obs-plugintemplate (cmake/, CMakePresets.json).
#
# Windows :
#   cmake --preset windows-x64             (télécharge et compile la partie d'OBS nécessaire, une fois)
#   cmake --build --preset windows-x64
#   cmake --install build_x64 --config RelWithDebInfo   (C:\ProgramData\obs-studio\plugins par défaut)
cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

# Cœur DSP du moteur (MIT), commun à toutes les versions : tout le son est là.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../core" "${CMAKE_CURRENT_BINARY_DIR}/klubbot_core")

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs klubbot_core)
target_compile_features(${CMAKE_PROJECT_NAME} PRIVATE cxx_std_17)

target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.cpp src/klubbot-filter.cpp src/klubbot-filter.h)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
