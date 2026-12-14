#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "State.h"
#include "kbve/Modules.h"
#include "kbve/Preferences.h"
#include "kbve/PresetLibrary.h"
#include "kbve/ParameterValues.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Chrome.h"
#include "kbve/viz/Controls.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/DynamicsScreen.h"
#include "kbve/viz/Library.h"
#include "kbve/viz/PitchScreen.h"
#include "kbve/viz/ResponseScreen.h"
#include "kbve/viz/RingScope.h"
#include "kbve/viz/ShadowChain.h"
#include "kbve/viz/Sheet.h"
#include "kbve/viz/ShapeScreen.h"
#include "kbve/viz/TailScreen.h"

namespace kbve::vst3 {

class Controller;

/// La fenêtre du plugin, celle de la maquette validée (jalon 4, lot 4), dessinée par le kit (kbve/viz).
///
/// - Barre du haut : bibliothèque, logo, preset précédent et suivant autour de l'afficheur (famille, nom, retouches),
///   enregistrer, rétablir le preset ; annuler, rétablir, A/B, paramètres.
/// - Historique : chaque geste terminé dans la fenêtre (un potard lâché, un preset chargé, « Rétablir »…) est gardé
///   avec son libellé (« Porteuse 70 Hz → 120 Hz ») ; Annuler et Rétablir (touches, Ctrl+Z, Ctrl+Y) le défont et le
///   refont, en un geste pour l'hôte. A/B : deux emplacements, la première fois B reçoit une copie de A ; « A → B »
///   copie l'emplacement affiché dans l'autre. L'historique et les emplacements vivent dans le contrôleur.
/// - Fiche des paramètres (touche engrenage, touche ?) : thème du panneau du module, bulles d'aide au survol (mémorisés
///   sur l'ordinateur, pour toutes les fenêtres du plugin), raccourcis clavier.
/// - Bibliothèque : un tiroir sombre sur toute la hauteur, à gauche (il glisse en 0,22 s ; Échap ou un clic à côté le
///   referme). Recherche, onglets Usine et Mes presets, liste par famille (le preset chargé a son voyant), puis les
///   actions : enregistrer (un preset d'usine ne s'écrase jamais : il devient un preset personnel, nommé), dupliquer,
///   renommer, exporter et importer des fichiers .kbvoice (ceux du filtre OBS), supprimer (en deux clics). Les presets
///   personnels sont des fichiers .kbvoice du dossier Documents\KB Voice Engine\Presets ; le preset personnel chargé
///   est la référence des retouches. Un message bref, au bas de la fenêtre, dit ce qui a été fait.
/// - Baie : vu-mètres d'entrée et de sortie, réglages rapides, les onze modules de la chaîne dans l'ordre du traitement
///   (un clic ouvre le module, son voyant le coupe ou le rallume), le fil du signal de la prise d'entrée à la prise de
///   sortie, qui s'éclaire avec le niveau d'entrée.
/// - Panneau du module ouvert, relié à son module par une encoche : en-tête (icône, nom, phrase, bouton marche,
///   retouches et « Rétablir le module », mode avancé), écran, réglages. En haut de chaque écran, la bande en direct
///   (LiveBand.h) : le niveau de la voix qui entre. Dessous, ce que montre le module : pour le modulateur en anneau
///   (composition de la maquette), la voix réelle et sa porteuse, puis le résultat, au ralenti (RingScope.h), calculés
///   par la chaîne d'ombre (ShadowChain.h, recalculs dans un fil de travail), et en mode avancé la forme de la porteuse
///   sur une période ; pour la hauteur, la hauteur de la voix qui entre et celle qu'il produit, sur le temps de la
///   bande (PitchScreen.h) ; pour le compresseur et le de-esser, ce qu'ils reçoivent et ce qu'ils rendent, et le gain
///   qu'ils appliquent, sur le temps de la bande (DynamicsScreen.h, par la chaîne d'ombre) ; pour le coupe-bas, le
///   filtre de bande et le résonateur, leur courbe en fréquence posée sur la voix qui entre et sur ce qu'ils en font
///   (ResponseScreen.h) ; pour la saturation et le bitcrusher, leur courbe de transfert sur les valeurs de la voix, et un
///   extrait de la voix avant et après eux (ShapeScreen.h) ; pour l'écho et la réverbération, ce que devient un son
///   bref (répétitions, courbe d'extinction) et la fin de la dernière phrase, la voix et la queue qu'ils y ajoutent
///   (TailScreen.h). Après un geste, une phrase posée sur la bande dit ce que fait le réglage.
/// - Pied : latence exacte, charge du processeur.
/// - Largeurs : celles de la maquette (sous 1000 px, réglages rapides sans graduation et chaîne resserrée ; sous 840 px,
///   chaîne en icônes, réglages rapides sous les vu-mètres, écran au-dessus des réglages). Une zone trop haute défile.
///
/// Les commandes montrent le modèle du contrôleur (sync, à chaque image) et lui rendent les gestes comme le veut le
/// SDK : beginEdit, puis setParamNormalized et performEdit à chaque valeur, endEdit.
class PluginWindow {
public:
    explicit PluginWindow(Controller& controller);
    ~PluginWindow();
    PluginWindow(const PluginWindow&) = delete;
    PluginWindow& operator=(const PluginWindow&) = delete;

    /// Met la fenêtre à jour : réglages en cours, valeurs du preset de référence, réglages rapides.
    void sync(const PluginState& model, const kbve::EngineParams& reference);
    /// Mesures du traitement : fréquence d'échantillonnage (vu-mètres, latence), niveaux, coût des blocs.
    void prepare(double sampleRate);
    void push(const kbve::LevelFrame& frame);
    void pushLoad(const kbve::LoadFrame& frame);
    /// Voix d'entrée du moteur (canaux mélangés), pour les écrans des modules.
    void pushVoice(const float* samples, std::size_t count);
    /// Attend les calculs de la chaîne d'ombre en cours et les montre (instantanés et tests).
    void settle();

    /// Panneau du module sur le thème clair (par défaut) ou sombre.
    void setLight(bool light);
    /// Clavier : une saisie ouverte d'abord ; puis Ctrl+Z (annuler), Ctrl+Y ou Ctrl+Maj+Z (rétablir), ? (la fiche des
    /// paramètres) ; puis les commandes ; Échap referme enfin la fiche ou le tiroir. Vrai si la touche est prise.
    bool key(const kbve::viz::KeyEvent& e);

    /// Un réglage (son numéro pour l'hôte, valeur normalisée) changé depuis la fenêtre, comme un potard lâché : un geste
    /// pour l'hôte et pour l'historique.
    void edit(unsigned id, double normalized);

    // Historique et A/B.
    /// Annuler et Rétablir : le dernier geste de la fenêtre, défait ou refait en un geste pour l'hôte.
    void undo();
    void redo();
    /// A/B : l'emplacement affiché (0 : A, 1 : B). En changer garde l'état affiché dans l'emplacement quitté ; la
    /// première fois, B reçoit une copie de A.
    void showSlot(int slot);
    int slot() const;
    /// « A → B » : copie l'état affiché dans l'autre emplacement.
    void copyToOtherSlot();

    // Fiche des paramètres.
    void openSettings(bool open);
    bool settingsOpen() const { return sheetOpen_; }
    /// Préférences d'affichage (thème du module, bulles au survol) : mémorisées sur l'ordinateur, communes à toutes les
    /// fenêtres du plugin.
    void setPreferences(const kbve::DisplayPreferences& prefs);

    // Bibliothèque.
    /// Ouvre ou referme le tiroir (`instant` : sans glisser, pour une image).
    void openLibrary(bool open, bool instant = false);
    bool libraryOpen() const { return lib_.open; }
    /// Onglet du tiroir : presets d'usine (0) ou personnels (1).
    void showTab(int tab);
    /// Charge un preset d'usine (sa place dans la liste) ou un preset personnel (son nom) : un seul geste pour l'hôte.
    void loadFactoryPreset(int index);
    bool loadUserPreset(const std::string& name);
    /// La touche Enregistrer de la barre du haut : un preset personnel retouché est remplacé ; un preset d'usine demande
    /// un nom (le tiroir s'ouvre sur le champ).
    void quickSave();
    /// Le bouton Supprimer du tiroir : armé au premier appui, le preset personnel est supprimé au second.
    void pressDelete();
    /// Les boutons Dupliquer et Renommer du tiroir (ouvert au besoin) : le formulaire du nom, sur « X (copie) » ou le nom
    /// du preset personnel chargé.
    void pressDuplicate();
    void pressRename();
    /// Boîte de dialogue de fichier, fournie par la vue : titre, nom proposé (enregistrer), puis le chemin choisi (UTF-8 ;
    /// vide : annulé). Sans elle, exporter ou importer est grisé.
    using FileDialog = std::function<void(const std::string& title, const std::string& name, std::function<void(const std::string&)> done)>;
    FileDialog chooseSaveFile, chooseOpenFile;
    /// Importe les presets d'un fichier .kbvoice dans Mes presets et charge le premier ; écrit le preset affiché dans un
    /// fichier .kbvoice. Vrai si c'est fait.
    bool importFile(const std::string& path);
    bool exportFile(const std::string& path);
    /// Message bref au bas de la fenêtre (2,4 s), et le dernier montré.
    void toast(std::string text);
    const std::string& toastText() const { return toastText_; }
    /// Avance les mouvements (commandes, encoche) ; vrai s'il faut redessiner.
    bool animate(double seconds);
    /// Molette : d'abord à la commande survolée, sinon la zone qui défile sous le pointeur. Vrai si elle est prise.
    bool wheel(const kbve::viz::WheelEvent& e);
    /// Dessine la fenêtre (sur le boîtier déjà posé), à la taille de la vue (pixels logiques).
    void draw(kbve::viz::Canvas& c, float width, float height, float scale);

    kbve::viz::Surface& surface() { return surface_; }
    /// Change dès qu'il y a quelque chose à redessiner.
    std::uint64_t revision() const { return surface_.revision() + revision_; }

private:
    /// Un réglage du module ouvert : sa commande (potard, interrupteur ou sélecteur de notes), ses textes fixes, sa
    /// carte et sa place.
    struct Item;
    /// Une carte du panneau : son titre, son repère (« calculé »), sa place.
    struct Card {
        std::string title, kind;
        kbve::viz::Rect box;
        float titleHeight = 26.0f;  ///< ligne du titre (celle de la porteuse porte son sélecteur, plus haut)
        float titleRight = 0.0f;    ///< bord droit du titre (le repère le suit)
    };
    /// Un réglage rapide : son curseur, son nom (court, en capitales, et entier pour la bulle), sa valeur, sa graduation.
    struct Quick {
        const kbve::QuickRange* range = nullptr;
        kbve::viz::Slider slider;
        std::string label, title, help, rangeText, value;
        std::string first, zero, last;
        explicit Quick(const kbve::QuickRange& r);
    };

    // Gestes.
    void begin(unsigned id);
    void perform(unsigned id, double normalized);
    void end(unsigned id);
    void stepPreset(int direction);
    void select(int module);
    void setModuleOn(int module, bool on);
    /// Valeurs du preset pour un module (nullptr : tous les réglages).
    void restore(const kbve::ModuleInfo* module);
    /// Donne aux réglages (ceux d'un module, nullptr : tous) les valeurs de `target` : un seul geste pour l'hôte, notes
    /// permises comprises.
    void applyValues(const kbve::EngineParams& target, const kbve::ModuleInfo* module);
    /// Un geste de la fenêtre commence ou finit (ils s'emboîtent : seul le plus extérieur compte). À la fin, l'historique
    /// garde l'état d'avant et celui d'après, avec `label` (celui du geste le plus extérieur qui en donne un), sinon un
    /// libellé tiré de ce qui a changé.
    void beginGesture(std::string label = {});
    void endGesture();
    EditSnapshot snapshot() const;
    /// Rend un état (annuler, rétablir, A/B) en un geste pour l'hôte, sans l'ajouter à l'historique.
    void applySnapshot(const EditSnapshot& s);
    std::string describe(const EditSnapshot& before, const EditSnapshot& after) const;
    std::string presetNameOf(const EditSnapshot& s) const;
    void syncHistory();
    void applyPreferences();
    void layoutSheet(kbve::viz::Canvas& c, float width, float height);

    // Bibliothèque.
    enum class Naming { None, Save, Duplicate, Rename };
    void syncLibrary(int retouches);
    void readUsers();
    void saveCurrent();
    void startNaming(Naming mode, std::string initial);
    void confirmName();
    void closeNaming();
    void exportCurrent();
    void importChosen();
    void setDrawerVisible(bool visible);
    /// Nom du preset affiché (preset personnel, sinon le nom traduit du preset d'usine).
    std::string currentName() const;
    /// Position du tiroir à l'image en cours : 0 rentré, 1 sorti.
    float drawerShown() const;
    float toastOpacity() const;

    // Contenu.
    void rebuild();
    void buildItems();
    Item& addItem(const kbve::Parameter& p, int card, kbve::viz::Knob::Size size);
    void syncItem(Item& item, bool bypassed);
    int retouchesOf(const kbve::ModuleInfo* module, bool advancedOnly) const;
    std::vector<std::string> retouchLines(const kbve::ModuleInfo* module) const;
    std::string keyValue(int module) const;
    std::string shortLabel(const kbve::Parameter& p) const;
    std::string format(const kbve::Parameter& p, double value) const;
    const kbve::ModuleInfo& selected() const;

    // Mise en page et dessin.
    void layout(kbve::viz::Canvas& c, float width, float height);
    void layoutTopBar(kbve::viz::Canvas& c, float width);
    float layoutRack(kbve::viz::Canvas& c, float width);
    void layoutEditor(kbve::viz::Canvas& c, float width, float top, float bottom);
    float layoutCards(kbve::viz::Canvas& c, float x, float y, float width);
    void layoutLibrary(kbve::viz::Canvas& c, float height);
    void drawToast(kbve::viz::Canvas& c, float width, float height, float scale);
    void drawEditor(kbve::viz::Canvas& c, float scale);
    void drawScreen(kbve::viz::Canvas& c, float scale);
    void drawCards(kbve::viz::Canvas& c, float scale);
    void drawWire(kbve::viz::Canvas& c, float scale);
    void drawFades(kbve::viz::Canvas& c, float scale);
    /// Position de l'encoche à l'image en cours (elle glisse vers le module choisi).
    float notchShown() const;
    /// Le modulateur en anneau est ouvert : son écran se sert de la chaîne d'ombre.
    bool ringShown() const;
    /// Le module de hauteur est ouvert.
    bool pitchShown() const;
    /// Le compresseur ou le de-esser est ouvert : leur écran se sert de la chaîne d'ombre.
    bool dynamicsShown() const;
    /// Le coupe-bas, le filtre de bande ou le résonateur est ouvert : leur écran se sert de la chaîne d'ombre.
    bool responseShown() const;
    /// La saturation ou le bitcrusher est ouvert : leur écran se sert de la chaîne d'ombre.
    bool shapeShown() const;
    /// L'écho ou la réverbération est ouvert : leur écran se sert de la chaîne d'ombre.
    bool tailShown() const;
    /// L'écran ouvert se sert de la chaîne d'ombre.
    bool shadowShown() const;
    /// La phrase qui explique un geste sur le réglage `id` (modules qui ont leur écran), avec sa valeur ; vide sans
    /// geste.
    std::string explanation(const std::string& id) const;
    /// Mesures du compresseur ou du de-esser, pour l'en-tête de l'écran : « nom valeur ».
    std::vector<std::string> dynamicsMetrics() const;
    /// Celles du coupe-bas ou du filtre de bande (coupure ou bande, puis ce qu'ils font à la voix, par zone), ou du
    /// résonateur (fréquence, harmoniques, durée de résonance).
    std::vector<std::string> responseMetrics() const;
    /// Celles de la saturation (intensité, part de la voix dans la courbe) ou du bitcrusher (résolution, échantillonnage,
    /// niveaux que la voix parcourt).
    std::vector<std::string> shapeMetrics() const;
    /// Celles de l'écho (temps, répétitions audibles, niveau) ou de la réverbération (durée mesurée, taille, niveau).
    std::vector<std::string> tailMetrics() const;

    Controller& controller_;
    kbve::Language language_;
    kbve::viz::Surface surface_;
    std::uint64_t revision_ = 0;

    // Barre du haut.
    kbve::viz::Keycap library_, previous_, next_, save_, revert_, undo_, redo_, slotA_, slotB_, copy_, settings_;
    // Historique (dans le contrôleur) : le geste en cours.
    int gestureDepth_ = 0;
    std::optional<EditSnapshot> gestureBefore_;
    std::string gestureLabel_;
    bool replaying_ = false;   ///< un état rendu (annuler, rétablir, A/B) : pas d'historique
    double copiedAge_ = -1.0;  ///< depuis « A → B » (la touche dit « Copié » 0,9 s) ; -1 : au repos
    // Fiche des paramètres (posée sur tout le reste).
    std::unique_ptr<kbve::viz::SettingsSheet> sheet_;
    kbve::viz::Keycap sheetClose_;
    std::unique_ptr<kbve::viz::Selector> theme_;
    kbve::viz::Switch tips_{24.0f};
    bool sheetOpen_ = false;
    unsigned prefsGeneration_ = 0;
    kbve::DisplayPreferences prefs_;
    // Textes de l'historique.
    std::string undoTitle_, redoTitle_, undoNone_, redoNone_, slotBHelp_, copyLabel_, copyBack_, copyDone_, copyHelp_;
    std::string historyPreset_, historyRevert_, historyRevertModule_, historyOn_, historyOff_, historyChange_, historySet_, historyNotes_,
        historyMany_, historyQuick_, savedPattern_;
    kbve::viz::Display display_;
    // Baie.
    kbve::viz::Meter in_, out_;
    std::vector<std::unique_ptr<Quick>> quick_;
    std::array<kbve::viz::Tile, kbve::kModuleCount> tiles_;
    // Panneau du module.
    kbve::viz::PowerButton power_;
    kbve::viz::Keycap revertModule_;
    kbve::viz::Switch advanced_;
    std::unique_ptr<kbve::viz::Control> retouchHint_, hiddenHint_;  ///< bulles des retouches (on les demande)
    std::vector<std::unique_ptr<Item>> items_;
    std::unique_ptr<kbve::viz::Selector> carrier_;  ///< porteuse fixe ou qui suit la voix (modulateur en anneau)
    std::vector<Card> cards_;
    kbve::viz::ScrollBar scroll_;
    // Tiroir de la bibliothèque (posé sur le reste : ajouté en dernier à la surface).
    std::unique_ptr<kbve::viz::Control> drawerBack_;  ///< matière du tiroir ; prend les clics à côté (il se referme)
    kbve::viz::InputField search_{kbve::viz::InputField::Kind::Search}, name_{kbve::viz::InputField::Kind::Name};
    std::unique_ptr<kbve::viz::Selector> tabs_;
    kbve::viz::PresetList list_;
    kbve::viz::ScrollBar listScroll_;
    kbve::viz::Keycap saveAs_{kbve::viz::Keycap::Kind::Button}, nameOk_{kbve::viz::Keycap::Kind::Button};
    kbve::viz::Keycap duplicate_{kbve::viz::Keycap::Kind::Button}, rename_{kbve::viz::Keycap::Kind::Button};
    kbve::viz::Keycap export_{kbve::viz::Keycap::Kind::Button}, import_{kbve::viz::Keycap::Kind::Button};
    kbve::viz::Keycap delete_{kbve::viz::Keycap::Kind::Button};
    struct LibraryState {
        bool open = false;
        double time = -1.0;  ///< depuis le début du glissement (-1 : au repos)
        float from = 0.0f;   ///< position du tiroir au début du glissement
        int tab = 0;         ///< 0 : Usine, 1 : Mes presets
        Naming naming = Naming::None;
        bool armed = false;  ///< Supprimer armé : le prochain appui supprime
        bool reveal = false; ///< montrer le preset chargé dans la liste au prochain dessin
        std::vector<kbve::PresetLibrary::Entry> users;
        int usersVersion = 0;
        std::string rowsKey, lastUser;
        float actionsY = 0.0f;
    } lib_;
    std::string toastText_;
    double toastAge_ = -1.0;  ///< -1 : aucun message
    float toastShown_ = 0.0f;  ///< opacité au dernier dessin
    // Textes de la bibliothèque.
    std::string libSaveAs_, libSave_, libSaveUserHelp_, libSaveFactoryHelp_, libRenameHelp_, libRenameFactory_, libDeleteHelp_,
        libDeleteFactory_, libDelete_, libDeleteConfirm_, libNoMatch_, libNoUser_, libPerso_, libCopy_, libUntitled_, libUserFamily_,
        libExportTitle_, libImportTitle_, libExportHelp_, libImportHelp_, libNoDialog_;

    // Modèle montré.
    kbve::EngineParams values_, reference_;
    int program_ = 0;
    double lastTrack_ = 0.0;  ///< multiple de la voix repris quand la porteuse suit de nouveau la voix
    bool light_ = true;
    int builtModule_ = -1;
    int hiddenCount_ = 0;  ///< retouches cachées du module ouvert (mode simple)
    bool builtAdvanced_ = false;

    // Textes fixes.
    std::string word_, retouchOne_, retouchMany_, hiddenOne_, hiddenMany_, advancedLabel_;
    std::string mainTitle_, advancedTitle_, carrierTitle_, shapeTitle_, shapeKind_, shapePeriod_, notesTitle_;
    std::string latencyLabel_, cpuLabel_, modifiedPattern_, presetNote_;
    std::string ringKind_, ringSlow_, ringFixed_, ringTrack_, ringWaiting_, ringWaitingBody_;
    kbve::viz::RingScope::Labels ringLabels_;
    std::string pitchKind_, pitchWaiting_, pitchWaitingBody_;
    kbve::viz::PitchScreen::Labels pitchLabels_;
    std::string compressorKind_, compressorWaitingBody_, deEsserKind_, deEsserWaitingBody_, deEsserFrom_;
    std::string gapLabel_, meanGainLabel_, maxReductionLabel_, reducedLabel_;
    kbve::viz::DynamicsScreen::Labels dynamicsLabels_;
    std::string lowCutKind_, bandKind_, resonatorKind_, cutoffLabel_, bandLabel_;
    std::string frequencyLabel_, harmonicsLabel_, oddLabel_, allLabel_, ringingLabel_;
    std::string saturatorKind_, bitcrusherKind_, driveLabel_, inCurveLabel_, resolutionLabel_, rateLabel_, levelsPattern_;
    kbve::viz::ShapeScreen::Labels shapeLabels_;
    std::string delayKind_, reverbKind_, timeLabel_, repeatsLabel_, levelLabel_, sizeLabel_, decayLabel_;
    kbve::viz::TailScreen::Labels tailLabels_;
    std::array<std::string, 4> regionNames_;  ///< graves, médiums, présence, aigus (mesures de l'en-tête)
    kbve::viz::ResponseScreen::Labels responseLabels_;
    std::string liveLabel_, frozenTag_, waiting_;
    // Textes du moment.
    std::string description_, retouchText_, hiddenText_, latencyText_, cpuText_;

    // Mesures.
    double sampleRate_ = 0.0;
    kbve::viz::ShadowChain shadow_;  ///< la voix reçue, passée dans des copies du moteur
    kbve::viz::RingScope scope_;
    kbve::viz::LiveBand band_;  ///< la voix reçue, en direct (silences compris)
    kbve::viz::PitchScreen pitch_;  ///< sa hauteur, mesurée au fil du son
    kbve::viz::DynamicsScreen dynamics_;  ///< compresseur ou de-esser, lu sur la chaîne d'ombre
    kbve::viz::ResponseScreen response_;  ///< coupe-bas, filtre de bande ou résonateur, leur courbe et la voix qui entre
    kbve::viz::ShapeScreen shape_;  ///< saturation ou bitcrusher, leur courbe de transfert et un extrait de la voix
    kbve::viz::TailScreen tail_;  ///< écho ou réverbération, un son bref et la fin de la dernière phrase
    std::deque<kbve::LoadFrame> loads_;  ///< blocs de la dernière seconde
    double loadSeconds_ = 0.0, loadFrames_ = 0.0, cpuShownAt_ = -1.0, clock_ = 0.0;

    // Mise en page (au dernier dessin).
    struct Layout {
        float width = 0.0f, height = 0.0f;
        bool compact = false, narrow = false;
        float monogramX = 0.0f, wordX = 0.0f, barCenter = 0.0f;
        bool word = true, separators = true;
        float separator[2] = {0.0f, 0.0f};
        float quickHeadY = 0.0f;
        bool quickScale = true;
        std::vector<kbve::viz::Point> wire;
        kbve::viz::Rect panel, viewport, screen;
        float notchTarget = 0.0f;
        bool notch = true;
        float iconX = 0.0f, iconY = 0.0f, titleX = 0.0f, titleY = 0.0f;
        std::vector<std::string> description;
        float descriptionY = 0.0f;
        float retouchX = 0.0f, hiddenX = 0.0f, modeLabelX = 0.0f, headCenter = 0.0f;
        float contentHeight = 0.0f, contentTop = 0.0f;
        kbve::viz::Rect shape;  ///< écran de la forme de la porteuse (mode avancé du modulateur en anneau)
        float footY = 0.0f;
    } lay_;
    float scrollOffset_ = 0.0f;
    float notchX_ = -1.0f, notchFrom_ = 0.0f, notchTime_ = -1.0f;
    bool notchGlide_ = false;
    kbve::viz::Art brandArt_, wireArt_, panelArt_, notchArt_, iconArt_, screenArt_, glassArt_, shapeArt_, fadeTopArt_, fadeBottomArt_, toastArt_;
    std::vector<kbve::viz::Art> cardArts_;
};

}  // namespace kbve::vst3
