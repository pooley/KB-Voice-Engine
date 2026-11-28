# Tests du cœur DSP : règles communes (découpage, remise à zéro, robustesse) et valeurs de référence du
# preset KlubBot Original. Sans framework externe : un échec affiche le test et la ligne, et ctest échoue.
add_executable(kbve_tests test_core.cpp)
target_link_libraries(kbve_tests PRIVATE kbve_core)
add_test(NAME kbve_core COMMAND kbve_tests)
