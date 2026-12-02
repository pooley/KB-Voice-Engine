# Tests du cœur DSP : règles communes (découpage, remise à zéro, robustesse) et valeurs de référence du
# preset KlubBot Original. Sans framework externe : un échec affiche le test et la ligne, et ctest échoue.
add_executable(kbve_tests test_core.cpp)
target_link_libraries(kbve_tests PRIVATE kbve_core)
# Les textes traduits communs (locale/) sont relus par le test, à leur place dans le dépôt.
target_compile_definitions(kbve_tests PRIVATE "KBVE_LOCALE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../locale\"")
add_test(NAME kbve_core COMMAND kbve_tests)

# Vues des modules : ce qu'elles montrent est bien ce que fait le moteur.
add_executable(kbve_viz_tests test_viz.cpp)
target_link_libraries(kbve_viz_tests PRIVATE kbve_viz)
add_test(NAME kbve_viz COMMAND kbve_viz_tests)
