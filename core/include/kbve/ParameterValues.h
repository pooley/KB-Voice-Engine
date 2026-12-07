#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

#include "kbve/Parameters.h"
#include "kbve/Presets.h"
#include "kbve/QuickSettings.h"

namespace kbve {

/// Valeurs d'un réglage telles qu'un hôte les manipule : position normalisée (0 à 1 : celle d'un curseur, d'un potard,
/// d'une automatisation), valeur par défaut, texte affiché et saisie. Communes à tous les hôtes (filtre OBS, plugin
/// VST3, maquette) : un réglage se règle et se lit pareil partout.

/// Course d'un réglage. Logarithmique pour les fréquences et les grandeurs qui s'entendent en rapports (taux, attaque
/// et retour du compresseur, temps d'écho, déclin de la réverbération, Q de la résonance) : chaque cran de course
/// change la valeur dans la même proportion. Par pas pour les interrupteurs et les entiers ; linéaire sinon.
enum class Scale { Linear, Logarithmic, Steps };

inline Scale scaleOf(const Parameter& p) {
    if (p.kind != Parameter::Kind::Continuous) return Scale::Steps;
    static const char* const kLogarithmic[] = {"compressor.ratio", "compressor.attack", "compressor.release",
                                               "delay.time",       "reverb.decay",      "band.peakQ"};
    bool log = std::strcmp(p.unit, "Hz") == 0;
    for (const char* id : kLogarithmic) log = log || std::strcmp(p.id, id) == 0;
    return log && p.min > 0.0 ? Scale::Logarithmic : Scale::Linear;
}

/// Nombre de pas d'un réglage par pas (1 pour un interrupteur) ; 0 pour un réglage continu.
inline int stepCount(const Parameter& p) {
    return p.kind == Parameter::Kind::Continuous ? 0 : static_cast<int>(std::lround(p.max - p.min));
}

/// Réglage qu'un hôte peut automatiser. Les notes permises de la correction (un masque de 12 notes) ne le sont pas :
/// une automatisation n'a pas de sens pour un masque, l'interface les édite par son sélecteur de notes.
inline bool isAutomatable(const Parameter& p) { return std::strcmp(p.id, "correction.notes") != 0; }

/// Valeur par défaut : celle de KlubBot Original, le preset des instances neuves, d'où dérivent tous les presets.
inline double defaultValue(const Parameter& p) {
    static const EngineParams original = presets::klubbotOriginal();
    return p.get(original);
}

/// Position normalisée (0 à 1) d'une valeur, ramenée dans la plage. Les bornes tombent exactement sur 0 et 1.
inline double toNormalized(const Parameter& p, double value) {
    const double v = std::clamp(value, p.min, p.max);
    switch (scaleOf(p)) {
        case Scale::Steps: return (std::round(v) - p.min) / (p.max - p.min);
        case Scale::Logarithmic: return std::clamp(std::log(v / p.min) / std::log(p.max / p.min), 0.0, 1.0);
        case Scale::Linear: break;
    }
    return std::clamp((v - p.min) / (p.max - p.min), 0.0, 1.0);
}

/// Valeur d'une position normalisée (ramenée entre 0 et 1). Les positions 0 et 1 donnent exactement les bornes ; un
/// réglage par pas tombe sur un pas.
inline double fromNormalized(const Parameter& p, double normalized) {
    const double n = std::isfinite(normalized) ? std::clamp(normalized, 0.0, 1.0) : 0.0;
    if (n <= 0.0) return p.min;
    if (n >= 1.0) return p.max;
    switch (scaleOf(p)) {
        case Scale::Steps: return p.min + std::round(n * (p.max - p.min));
        case Scale::Logarithmic: return std::clamp(p.min * std::pow(p.max / p.min, n), p.min, p.max);
        case Scale::Linear: break;
    }
    return std::clamp(p.min + n * (p.max - p.min), p.min, p.max);
}

/// Valeur d'une position normalisée reçue d'un hôte, qui garde la valeur actuelle si la position est exactement la
/// sienne. Un hôte qui relit une position et la renvoie (rechargement d'un projet, automatisation en lecture) ne la
/// fait pas bouger d'un bit : sans cela, un aller-retour par la position peut changer la valeur au dernier chiffre.
inline double fromNormalizedKeeping(const Parameter& p, double normalized, double current) {
    return toNormalized(p, current) == normalized ? std::clamp(current, p.min, p.max) : fromNormalized(p, normalized);
}

/// Réglage qui agit sur le son avec les autres réglages actuels ; sinon une interface le grise et dit pourquoi
/// (textes « sans effet » des traductions). Règle commune à tous les hôtes.
inline bool parameterActive(const Parameter& p, const EngineParams& e) {
    const CorrectionParams& c = e.pitch.correction;
    const bool monotone = c.monotoneMidi >= 0;
    const auto is = [&p](const char* id) { return std::strcmp(p.id, id) == 0; };
    if (is("ringmod.frequency")) return e.ringModulator.trackRatio <= 0.0;  // porteuse suiveuse : elle suit la voix
    if (is("band.peakHz") || is("band.peakQ")) return e.bandFilter.peakDb != 0.0;
    if (is("band.shelfHz")) return e.bandFilter.shelfDb != 0.0;
    if (is("compressor.threshold") || is("compressor.attack") || is("compressor.release"))
        return e.compressor.ratio > 1.0;  // taux de 1 : pas de compression classique
    if (is("correction.intonation")) return !monotone;
    if (is("correction.notes") || is("correction.snapMin") || is("correction.snapMax") || is("correction.syllableGap"))
        return !monotone && c.amount > 0.0;
    return true;
}

/// Réglage avancé : une interface le cache en mode simple, qui ne garde que ce qui fait le caractère d'un module (la
/// liste validée sur la maquette). Les interrupteurs des modules ne le sont jamais.
inline bool isAdvanced(const Parameter& p) {
    static const char* const kAdvanced[] = {
        "pitch.formantFollow", "pitch.mix", "pitch.outputDb", "correction.snapMin", "correction.snapMax", "correction.smoothing",
        "correction.intonation", "correction.syllableGap", "correction.notes", "compressor.attack", "compressor.release",
        "compressor.makeup", "ringmod.bias", "ringmod.rectify", "ringmod.spread", "resonator.odd", "resonator.dry",
        "saturator.asymmetry", "saturator.outputDb", "band.steep", "band.peakHz", "band.peakDb", "band.peakQ", "band.shelfHz",
        "band.shelfDb", "band.outputDb", "deesser.frequency", "delay.tone", "delay.pingPong", "reverb.tone", "reverb.predelay",
    };
    for (const char* id : kAdvanced)
        if (std::strcmp(p.id, id) == 0) return true;
    return false;
}

/// Langue du texte d'une valeur : séparateur décimal (virgule en français), unités (« dt » ou « st » pour les
/// demi-tons), mots (« oui » ou « on », « fixe » ou « fixed »), noms de notes (« La3 » ou « A3 »).
enum class Language { French, English };

/// Texte d'une valeur, avec son unité : « 70 Hz », « 3,3 kHz », « +4,4 dt », « −0,6 dB », « 75 % », « 4,0 : 1 »,
/// « 27° », « La3 », « oui ». Une espace insécable sépare la valeur de son unité ; le signe moins est typographique.
std::string formatValue(const Parameter& p, double value, Language language);

/// Valeur d'une saisie, dans l'unité affichée par formatValue : virgule ou point, « k » pour les kilohertz, unités
/// et espaces ignorés, signe moins typographique compris, mots (« oui », « off », « désactivé », « fixe ») et noms de
/// notes (« La3 », « A3 ») selon le réglage. NaN si le texte est illisible ; la valeur n'est pas ramenée dans la
/// plage (c'est à l'appelant, par setParameter par exemple).
double parseValue(const Parameter& p, std::string_view text);

/// Texte d'un réglage rapide (QuickSettings.h) : « 75 % », « +1,5 dt », « −3 dB », « 0 dt » (une décimale au plus,
/// sans zéro final ; zéro sans signe).
std::string formatQuickValue(const QuickRange& r, double value, Language language);

/// Valeur d'une saisie de réglage rapide, dans l'unité affichée ; NaN si illisible, non ramenée dans la plage.
double parseQuickValue(const QuickRange& r, std::string_view text);

}  // namespace kbve
