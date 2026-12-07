#pragma once
// Identité du plugin VST3 de KB Voice Engine.
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace kbve::vst3 {

// Identifiants de classe, fixés pour toujours : un logiciel audio retrouve par eux le plugin d'un projet enregistré.
// Ne jamais les changer.
static const Steinberg::FUID kProcessorUID(0xEA0B86ED, 0x20794C11, 0x9AC3C1C5, 0xC066A7F5);
static const Steinberg::FUID kControllerUID(0x19FDF218, 0xC3844934, 0x8E6D3733, 0xB871155D);

// Numéros des réglages vus par l'hôte, fixés eux aussi (un projet enregistre ses automatisations par numéro). Ceux du
// moteur sont dans sa table (Parameters.h, à partir de 100) ; de 1 à 99, ceux de l'hôte : les réglages rapides
// (1 à 3, QuickSettings.h), le contournement et le choix d'un preset d'usine (liste de programmes de l'hôte).
inline constexpr Steinberg::Vst::ParamID kBypassId = 90;
inline constexpr Steinberg::Vst::ParamID kProgramId = 91;
inline constexpr Steinberg::Vst::ProgramListID kProgramListId = 91;

// Message du contrôleur au traitement : les notes permises de la correction (masque de 12 notes), un réglage que l'hôte
// ne voit pas (kbve::isAutomatable) et que la fenêtre édite.
inline constexpr const char* kNotesMessage = "kbve.notes";
inline constexpr const char* kNotesAttribute = "mask";

}  // namespace kbve::vst3

// Ce que le logiciel audio affiche (chaînes littérales : les macros de la fabrique du SDK les attendent ainsi).
#define KBVE_VST3_NAME "KB Voice Engine"
#define KBVE_VST3_VENDOR "KB Voice Engine"
#define KBVE_VST3_URL "https://github.com/pooley/KB-Voice-Engine"
