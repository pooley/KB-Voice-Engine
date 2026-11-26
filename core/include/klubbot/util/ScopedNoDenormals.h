#pragma once
// Nombres dénormalisés désactivés le temps d'un traitement.
//
// Un filtre récursif qui s'éteint dans le silence descend vers des valeurs minuscules (dénormalisées)
// que les processeurs x86 traitent jusqu'à cent fois plus lentement : pics de charge en plein stream.
// Les modes « flush-to-zero » et « denormals-are-zero » les remplacent par zéro. Tous les hôtes et
// l'outil de test traitent sous ce mode : même règle de calcul partout, donc même résultat partout.

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>
#define KLUBBOT_DENORMALS_X86 1
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
#define KLUBBOT_DENORMALS_ARM64 1
#endif

namespace klubbot {

class ScopedNoDenormals {
public:
    ScopedNoDenormals() noexcept {
#if defined(KLUBBOT_DENORMALS_X86)
        saved_ = _mm_getcsr();
        _mm_setcsr(saved_ | 0x8040u);  // bit 15 : flush-to-zero, bit 6 : denormals-are-zero
#elif defined(KLUBBOT_DENORMALS_ARM64)
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(saved_));
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_ | (1ull << 24)));  // FZ
#endif
    }

    ~ScopedNoDenormals() {
#if defined(KLUBBOT_DENORMALS_X86)
        _mm_setcsr(saved_);
#elif defined(KLUBBOT_DENORMALS_ARM64)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_));
#endif
    }

    ScopedNoDenormals(const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

private:
#if defined(KLUBBOT_DENORMALS_X86)
    unsigned int saved_ = 0;
#elif defined(KLUBBOT_DENORMALS_ARM64)
    unsigned long long saved_ = 0;
#endif
};

}  // namespace klubbot
