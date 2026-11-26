# Tests du cœur DSP : règles communes (découpage, remise à zéro, robustesse) et valeurs de référence du
# preset KlubBot Original. Sans framework externe : un échec affiche le test et la ligne, et ctest échoue.
add_executable(klubbot_tests test_core.cpp)
target_link_libraries(klubbot_tests PRIVATE klubbot_core)
add_test(NAME klubbot_core COMMAND klubbot_tests)
