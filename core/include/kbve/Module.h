#pragma once
// Interface commune des modules du moteur KB Voice Engine.
//
// Règles valables pour tous les modules :
// - prepare() alloue tout ce qui est nécessaire. process() n'alloue jamais, ne verrouille jamais et
//   ne fait aucune entrée-sortie : il peut tourner dans le fil audio de n'importe quel hôte.
// - Le résultat ne dépend pas du découpage en blocs : traiter N échantillons en un appel ou en
//   plusieurs donne exactement la même sortie, à réglages identiques.
// - Même état de départ et même entrée donnent la même sortie : reset() ramène l'état de départ.
// - Les réglages sont appliqués dans le fil audio, entre deux appels à process(). Transmettre les
//   réglages venus d'autres fils (interface, automatisation) est le rôle de la couche hôte.

namespace kbve {

/// Conditions de traitement fixées par l'hôte avant de traiter.
struct ProcessSpec {
    double sampleRate = 44100.0;  ///< fréquence d'échantillonnage, en Hz
    int maxBlockSize = 512;       ///< nombre maximal d'échantillons par appel à process()
    int numChannels = 2;          ///< nombre de canaux traités
};

class Module {
public:
    virtual ~Module() = default;

    /// Prépare le module pour ces conditions (hors fil audio : peut allouer), puis appelle reset().
    virtual void prepare(const ProcessSpec& spec) = 0;

    /// Ramène l'état de départ (lignes à retard vides, oscillateurs à leur phase initiale).
    virtual void reset() noexcept = 0;

    /// Traite `numFrames` échantillons en place sur `numChannels` canaux (fil audio).
    /// numChannels et numFrames ne dépassent jamais les valeurs données à prepare().
    virtual void process(float* const* channels, int numChannels, int numFrames) noexcept = 0;

    /// Identifiant du module, celui du registre (kModules, Modules.h) : « pitch », « deesser »…
    virtual const char* id() const noexcept = 0;

    /// Latence introduite par le module, en échantillons, à la fréquence préparée.
    virtual int latencySamples() const noexcept { return 0; }
};

}  // namespace kbve
