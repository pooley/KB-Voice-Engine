#include "kbve/viz/ModuleViews.h"

#include <cstring>

namespace kbve::viz {

std::unique_ptr<ChainView> makeModuleView(const char* id) {
    const auto is = [id](const char* other) { return std::strcmp(id, other) == 0; };
    if (is("compressor")) return std::make_unique<EnvelopeView>();
    if (is("filter")) return std::make_unique<ResponseView>(ResponseView::Kind::LowCut);
    if (is("ringmod")) return std::make_unique<ScopeView>(ScopeView::Kind::RingModulator);
    if (is("resonator")) return std::make_unique<ResponseView>(ResponseView::Kind::Resonator);
    if (is("saturator")) return std::make_unique<CurveView>();
    if (is("bitcrusher")) return std::make_unique<ScopeView>(ScopeView::Kind::Bitcrusher);
    if (is("band")) return std::make_unique<ResponseView>(ResponseView::Kind::Band);
    if (is("deesser")) return std::make_unique<DeEsserView>();
    if (is("delay")) return std::make_unique<EchoView>();
    if (is("reverb")) return std::make_unique<ReverbView>();
    return nullptr;  // hauteur (PitchView, à part) ou module sans vue
}

}  // namespace kbve::viz
