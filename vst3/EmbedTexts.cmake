# Intègre au plugin les textes communs du moteur (locale/*.ini) : chaque fichier devient un tableau d'octets dans un
# en-tête généré, réécrit seulement s'il change.
# Usage : cmake -DOUT=<EngineTexts.inc> -DFRENCH=<fr-FR.ini> -DENGLISH=<en-US.ini> -P EmbedTexts.cmake
cmake_minimum_required(VERSION 3.25)

function(kbve_embed name file result)
  file(READ "${file}" hex HEX)
  string(LENGTH "${hex}" length)
  math(EXPR bytes "${length} / 2")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
  string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],))" "\\1\n  " hex "${hex}")
  set(${result} "inline constexpr unsigned char ${name}[${bytes}] = {\n  ${hex}\n};\n" PARENT_SCOPE)
endfunction()

kbve_embed(kFrenchTexts "${FRENCH}" french)
kbve_embed(kEnglishTexts "${ENGLISH}" english)
file(WRITE "${OUT}.tmp" "// Généré par vst3/EmbedTexts.cmake à partir de locale/ : ne pas modifier.\n${french}${english}")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
