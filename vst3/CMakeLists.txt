# Plugin VST3 de KB Voice Engine (MIT). Construit seulement avec -DKBVE_BUILD_VST3=ON, en configuration Release.
# Le SDK VST3 de Steinberg (MIT depuis la version 3.8) est récupéré à une version fixée par l'empreinte de son commit.
cmake_minimum_required(VERSION 3.25)

include(FetchContent)

# Version du plugin : celle du projet (CMakeLists.txt racine), la même que le SDK écrit dans moduleinfo.json.
set(KBVE_VST3_VERSION "${PROJECT_VERSION}")

# Le SDK règle lui-même ses options de compilation : ce dossier part sans celles du dépôt (avertissements traités en
# erreurs, etc.), qui sont remises plus bas sur nos seuls fichiers.
set_property(DIRECTORY PROPERTY COMPILE_OPTIONS "")

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF)  # exemples de Steinberg : inutiles ici
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF)        # interface graphique : jalon 4
set(SMTG_CREATE_PLUGIN_LINK OFF)           # pas de lien dans Program Files (il demanderait les droits d'administrateur)
set(SMTG_RUN_VST_VALIDATOR ON)             # le validator du SDK passe sur le plugin après chaque compilation
set(SMTG_USE_STATIC_CRT ON)                # comme le reste du dépôt : aucune bibliothèque d'exécution à installer

FetchContent_Declare(vst3sdk
  GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
  GIT_TAG 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96  # v3.8.1_build_84 (11 août 2026)
  GIT_SUBMODULES base cmake pluginterfaces public.sdk
  SYSTEM  # en-têtes du SDK : leurs avertissements ne concernent pas nos fichiers
)
FetchContent_MakeAvailable(vst3sdk)

smtg_enable_vst3_sdk()
# smtg_enable_vst3_sdk() pose sur tout le dossier la virgule flottante approchée (/fp:fast) et son propre niveau
# d'avertissements : retirés, nos fichiers gardent les règles du dépôt (le son du cœur, lui, est compilé à part).
get_directory_property(_kbve_options COMPILE_OPTIONS)
list(REMOVE_ITEM _kbve_options /fp:fast /W3)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "${_kbve_options}")

set(KBVE_VST3_SOURCES
  src/Controller.cpp
  src/Factory.cpp
  src/Processor.cpp
)
smtg_add_vst3plugin(kbve_vst3
  PACKAGE_NAME "KB Voice Engine"
  SOURCES_LIST
    ${KBVE_VST3_SOURCES}
    src/Controller.h
    src/Ids.h
    src/Processor.h
)
target_link_libraries(kbve_vst3 PRIVATE sdk kbve_core)
target_compile_definitions(kbve_vst3 PRIVATE KBVE_VST3_VERSION="${KBVE_VST3_VERSION}")

if(MSVC)
  set(_kbve_strict /W4 /permissive- /utf-8)
  if(KBVE_WARNINGS_AS_ERRORS)
    list(APPEND _kbve_strict /WX)
  endif()
else()
  set(_kbve_strict -Wall -Wextra -Wpedantic)
  if(KBVE_WARNINGS_AS_ERRORS)
    list(APPEND _kbve_strict -Werror)
  endif()
endif()
set_source_files_properties(${KBVE_VST3_SOURCES} PROPERTIES COMPILE_OPTIONS "${_kbve_strict}")

# Le validator du SDK sur le plugin compilé, aussi dans ctest.
get_target_property(_kbve_package kbve_vst3 SMTG_PLUGIN_PACKAGE_PATH)
add_test(NAME kbve_vst3_validator COMMAND validator "${_kbve_package}")
