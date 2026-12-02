#pragma once
#include <cstddef>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kbve {

/// Historique annuler / rétablir d'une fenêtre de réglages. Chaque geste terminé (un potard lâché, une saisie, un
/// preset chargé) y laisse l'état d'avant et celui d'après, avec son libellé (« Porteuse 70 Hz → 120 Hz »), que
/// l'interface montre dans la bulle des touches Annuler et Rétablir.
///
/// T : l'état que l'hôte veut retrouver (réglages, réglages rapides, preset choisi…), comparé par Equal pour ignorer
/// les gestes sans effet. Hors du fil audio : il alloue.
template <typename T, typename Equal = std::equal_to<T>>
class EditHistory {
public:
    explicit EditHistory(std::size_t capacity = 100) : capacity_(capacity > 0 ? capacity : 1) {}

    /// Geste terminé, de `before` à `after`. Un geste sans effet n'est pas gardé. Ce qu'on pouvait rétablir est
    /// oublié ; au-delà de la capacité, le plus ancien geste aussi.
    void commit(std::string label, T before, T after) {
        if (Equal{}(before, after)) return;
        undo_.push_back(Entry{std::move(label), std::move(before), std::move(after)});
        if (undo_.size() > capacity_) undo_.pop_front();
        redo_.clear();
    }

    bool canUndo() const noexcept { return !undo_.empty(); }
    bool canRedo() const noexcept { return !redo_.empty(); }
    /// Libellé du geste qu'Annuler (ou Rétablir) défera ; vide s'il n'y en a pas.
    std::string undoLabel() const { return undo_.empty() ? std::string() : undo_.back().label; }
    std::string redoLabel() const { return redo_.empty() ? std::string() : redo_.back().label; }

    /// Annule le dernier geste : rend l'état d'avant ce geste, à afficher ; rien s'il n'y a rien à annuler.
    std::optional<T> undo() {
        if (undo_.empty()) return std::nullopt;
        redo_.push_back(std::move(undo_.back()));
        undo_.pop_back();
        return redo_.back().before;
    }

    /// Rétablit le dernier geste annulé : rend l'état d'après ce geste ; rien s'il n'y a rien à rétablir.
    std::optional<T> redo() {
        if (redo_.empty()) return std::nullopt;
        undo_.push_back(std::move(redo_.back()));
        redo_.pop_back();
        return undo_.back().after;
    }

    void clear() noexcept {
        undo_.clear();
        redo_.clear();
    }

private:
    struct Entry {
        std::string label;
        T before;
        T after;
    };
    std::deque<Entry> undo_;
    std::vector<Entry> redo_;
    std::size_t capacity_;
};

/// Comparaison A/B : deux emplacements, l'un affiché (celui qu'on règle), l'autre gardé de côté. La première fois
/// qu'on passe à l'autre emplacement, il reçoit une copie de l'état affiché.
template <typename T>
class ABSlots {
public:
    enum class Slot { A, B };

    Slot current() const noexcept { return current_; }

    /// Passe à l'emplacement `slot` : l'état affiché est gardé dans l'emplacement quitté ; rend l'état à afficher (le
    /// même si `slot` est déjà l'emplacement affiché).
    T switchTo(Slot slot, const T& shown) {
        if (slot == current_) return shown;
        stored_[index(current_)] = shown;
        current_ = slot;
        if (!stored_[index(slot)]) stored_[index(slot)] = shown;
        return *stored_[index(slot)];
    }

    /// Copie l'état affiché dans l'autre emplacement (« A → B »).
    void copyToOther(const T& shown) { stored_[index(current_ == Slot::A ? Slot::B : Slot::A)] = shown; }

    /// Oublie les deux emplacements (nouveau projet, preset chargé d'ailleurs) ; A redevient l'emplacement affiché.
    void reset() {
        stored_[0].reset();
        stored_[1].reset();
        current_ = Slot::A;
    }

private:
    static std::size_t index(Slot s) noexcept { return s == Slot::A ? 0 : 1; }
    std::optional<T> stored_[2];
    Slot current_ = Slot::A;
};

}  // namespace kbve
