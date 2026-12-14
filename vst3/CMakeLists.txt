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
set(SMTG_ENABLE_VSTGUI_SUPPORT ON)         # VSTGUI (licence de type BSD) : la fenêtre du plugin
set(SMTG_CREATE_PLUGIN_LINK OFF)           # pas de lien dans Program Files (il demanderait les droits d'administrateur)
set(SMTG_RUN_VST_VALIDATOR ON)             # le validator du SDK passe sur le plugin après chaque compilation
set(SMTG_USE_STATIC_CRT ON)                # comme le reste du dépôt : aucune bibliothèque d'exécution à installer

FetchContent_Declare(vst3sdk
  GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
  GIT_TAG 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96  # v3.8.1_build_84 (11 août 2026)
  GIT_SUBMODULES base cmake pluginterfaces public.sdk vstgui4
  SYSTEM  # en-têtes du SDK : leurs avertissements ne concernent pas nos fichiers
)
FetchContent_MakeAvailable(vst3sdk)

smtg_enable_vst3_sdk()
# smtg_enable_vst3_sdk() pose sur tout le dossier la virgule flottante approchée (/fp:fast) et son propre niveau
# d'avertissements : retirés, nos fichiers gardent les règles du dépôt (le son du cœur, lui, est compilé à part).
get_directory_property(_kbve_options COMPILE_OPTIONS)
list(REMOVE_ITEM _kbve_options /fp:fast /W3)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "${_kbve_options}")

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

# Textes communs du moteur (locale/), intégrés au binaire.
set(_kbve_locale "${CMAKE_CURRENT_SOURCE_DIR}/../locale")
set(_kbve_texts "${CMAKE_CURRENT_BINARY_DIR}/generated/EngineTexts.inc")
add_custom_command(
  OUTPUT "${_kbve_texts}"
  COMMAND "${CMAKE_COMMAND}" "-DOUT=${_kbve_texts}" "-DFRENCH=${_kbve_locale}/fr-FR.ini"
          "-DENGLISH=${_kbve_locale}/en-US.ini" -P "${CMAKE_CURRENT_SOURCE_DIR}/EmbedTexts.cmake"
  DEPENDS "${_kbve_locale}/fr-FR.ini" "${_kbve_locale}/en-US.ini" "${CMAKE_CURRENT_SOURCE_DIR}/EmbedTexts.cmake"
  COMMENT "Textes du moteur intégrés au plugin"
  VERBATIM
)

# Le plugin, sans sa fabrique : une bibliothèque, liée au plugin et aux tests.
set(KBVE_VST3_SOURCES
  src/Controller.cpp
  src/Editor.cpp
  src/Library.cpp
  src/Parameters.cpp
  src/PluginWindow.cpp
  src/Processor.cpp
  src/State.cpp
  src/Texts.cpp
  src/ViewTexts.cpp
  src/VstguiCanvas.cpp
)
add_library(kbve_vst3_impl STATIC
  ${KBVE_VST3_SOURCES}
  src/Controller.h
  src/Ids.h
  src/Library.h
  src/Measures.h
  src/Parameters.h
  src/PluginWindow.h
  src/Processor.h
  src/Programs.h
  src/State.h
  src/Texts.h
  src/Editor.h
  src/ViewTexts.h
  src/VstguiCanvas.h
  "${_kbve_texts}"
)
target_include_directories(kbve_vst3_impl PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(kbve_vst3_impl PUBLIC sdk vstgui_support kbve_core kbve_viz)
if(WIN32)
  target_link_libraries(kbve_vst3_impl PUBLIC shell32 ole32)  # dossier Documents (presets personnels)
endif()
target_compile_options(kbve_vst3_impl PRIVATE ${_kbve_strict})

# Icône du dossier du paquet sous Windows : le monogramme KB sur le boîtier de la fenêtre. Sans elle, le SDK y mettrait
# le logo VST de Steinberg, que seule une licence de la marque permet de diffuser.
set(SMTG_PACKAGE_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resource/PlugIn.ico")
smtg_add_vst3plugin(kbve_vst3
  PACKAGE_NAME "KB Voice Engine"
  SOURCES_LIST src/Factory.cpp
)
target_link_libraries(kbve_vst3 PRIVATE kbve_vst3_impl)
target_compile_definitions(kbve_vst3 PRIVATE KBVE_VST3_VERSION="${KBVE_VST3_VERSION}")
set_source_files_properties(src/Factory.cpp PROPERTIES COMPILE_OPTIONS "${_kbve_strict}")

# Polices de l'interface (licence OFL, textes à côté) : dans Resources/Fonts du paquet, où VSTGUI les charge. Copiées
# après l'édition de liens, à côté du binaire (Contents/x86_64-win/../Resources/Fonts) : la fonction de ressources
# du SDK passe par une macro de MSBuild et échoue dans l'intégration continue.
file(GLOB _kbve_fonts "${CMAKE_CURRENT_SOURCE_DIR}/resource/fonts/*")
add_custom_command(TARGET kbve_vst3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:kbve_vst3>/../Resources/Fonts"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_kbve_fonts} "$<TARGET_FILE_DIR:kbve_vst3>/../Resources/Fonts"
  VERBATIM)

# Le validator du SDK sur le plugin compilé, aussi dans ctest.
get_target_property(_kbve_package kbve_vst3 SMTG_PLUGIN_PACKAGE_PATH)
add_test(NAME kbve_vst3_validator COMMAND validator "${_kbve_package}")

# Tests du plugin : réglages vus par l'hôte, rendu identique au moteur seul (automatisation comprise).
add_executable(kbve_vst3_tests tests/test_vst3.cpp tests/module_handle.cpp
  "${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp"  # flux en mémoire de l'hôte d'essai
)
target_link_libraries(kbve_vst3_tests PRIVATE kbve_vst3_impl sdk_hosting)
set_source_files_properties(tests/test_vst3.cpp PROPERTIES COMPILE_OPTIONS "${_kbve_strict}")
add_test(NAME kbve_vst3 COMMAND kbve_vst3_tests)

# Banc d'hôte : le vrai paquet compilé, chargé comme par un logiciel audio (fabrique, branchement, son, échange de
# données de l'hôte, état). Avec les fichiers d'hôte du SDK qu'aucune de ses bibliothèques ne compile.
set(_kbve_host_sources tests/test_host.cpp
  "${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp"
  "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/hostdataexchangehandler.cpp"
)
if(WIN32)
  list(APPEND _kbve_host_sources "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/module_win32.cpp")
elseif(APPLE)
  list(APPEND _kbve_host_sources "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/module_mac.mm")
else()
  list(APPEND _kbve_host_sources "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/module_linux.cpp")
endif()
add_executable(kbve_vst3_host_tests ${_kbve_host_sources})
target_include_directories(kbve_vst3_host_tests PRIVATE src)
target_link_libraries(kbve_vst3_host_tests PRIVATE sdk_hosting kbve_core)
set_source_files_properties(tests/test_host.cpp PROPERTIES COMPILE_OPTIONS "${_kbve_strict}")
add_dependencies(kbve_vst3_host_tests kbve_vst3)
add_test(NAME kbve_vst3_host COMMAND kbve_vst3_host_tests "${_kbve_package}")

# Images de la fenêtre, de la planche des matières et de celle des commandes (chaque état, thèmes clair et sombre),
# dessinées hors écran avec les polices du paquet (Windows) : pour les regarder ; ctest vérifie qu'elles se dessinent
# (les planches à une densité d'écran de 150 %).
if(WIN32)
  add_executable(kbve_vst3_snapshot tests/snapshot.cpp tests/module_handle.cpp ${PROJECT_SOURCE_DIR}/cli/src/WavFile.cpp)
  target_include_directories(kbve_vst3_snapshot PRIVATE ${PROJECT_SOURCE_DIR}/cli/src)  # voix=<fichier.wav>
  target_link_libraries(kbve_vst3_snapshot PRIVATE kbve_vst3_impl)
  set_source_files_properties(tests/snapshot.cpp PROPERTIES COMPILE_OPTIONS "${_kbve_strict}")
  add_dependencies(kbve_vst3_snapshot kbve_vst3)
  add_test(NAME kbve_vst3_snapshot COMMAND kbve_vst3_snapshot "${_kbve_package}" "${CMAKE_CURRENT_BINARY_DIR}/fenetre.png")
  add_test(NAME kbve_vst3_planche COMMAND kbve_vst3_snapshot "${_kbve_package}" "${CMAKE_CURRENT_BINARY_DIR}/planche.png" planche 1.5)
  add_test(NAME kbve_vst3_commandes COMMAND kbve_vst3_snapshot "${_kbve_package}" "${CMAKE_CURRENT_BINARY_DIR}/commandes.png" commandes 1.5)
endif()
