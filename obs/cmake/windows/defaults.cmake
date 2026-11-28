# CMake Windows defaults module

include_guard(GLOBAL)

# Enable find_package targets to become globally available targets
set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL TRUE)

include(buildspec)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  # KB Voice Engine : chemin converti au format CMake (barres obliques). Tel quel, le « \P » de
  # C:\ProgramData casse le script d'installation (« Invalid character escape »).
  file(TO_CMAKE_PATH "$ENV{ALLUSERSPROFILE}" _allusers_profile)
  set(
    CMAKE_INSTALL_PREFIX
    "${_allusers_profile}/obs-studio/plugins"
    CACHE STRING
    "Default plugin installation directory"
    FORCE
  )
endif()
