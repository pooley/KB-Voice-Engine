#pragma once
#include <vector>

#include "kbve/Module.h"

namespace kbve {

/// Chaîne de modules traités dans l'ordre d'ajout : c'est le moteur vu par un hôte.
/// La chaîne ne possède pas les modules : leur propriétaire (preset, hôte) les garde en vie.
class Chain {
public:
    /// Ajoute un module en fin de chaîne (hors fil audio, avant prepare()).
    void add(Module& module) { modules_.push_back(&module); }

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;

    /// Traite en place. Les blocs plus longs que maxBlockSize sont découpés, sans effet sur le
    /// résultat puisque chaque module est indépendant du découpage. Dénormalisés désactivés.
    void process(float* const* channels, int numChannels, int numFrames) noexcept;
    /// Comme process(), en recopiant aussi le premier canal après chaque module : stages[k] (numFrames
    /// échantillons) reçoit la sortie du k-ième module. Pour l'affichage ; le son est le même.
    void process(float* const* channels, int numChannels, int numFrames, float* const* stages) noexcept;
    std::size_t size() const noexcept { return modules_.size(); }
    /// Identifiant du module à la position `k` de la chaîne.
    const char* moduleId(std::size_t k) const noexcept { return modules_[k]->id(); }

    /// Latence totale de la chaîne, en échantillons.
    int latencySamples() const noexcept;
    /// Latence des modules 0..k (k compris), en échantillons : le retard de la sortie du k-ième module sur l'entrée.
    int latencyThrough(std::size_t k) const noexcept;

private:
    std::vector<Module*> modules_;
    ProcessSpec spec_;
};

}  // namespace kbve
