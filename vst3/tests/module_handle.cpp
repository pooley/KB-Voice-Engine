// Les programmes de test lient le code du plugin sans être le plugin : la poignée de module que fournit d'habitude
// le point d'entrée de la bibliothèque (dllmain du SDK) est définie ici, vide (les initialisations de module du SDK
// ne tournent pas hors d'un plugin chargé).
void* moduleHandle = nullptr;
