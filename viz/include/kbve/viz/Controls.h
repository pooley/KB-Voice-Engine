#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "kbve/Telemetry.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Events.h"
#include "kbve/viz/Materials.h"
#include "kbve/viz/Raster.h"

namespace kbve::viz {

/// Les commandes du kit d'interface, celles de la maquette validée (potard, curseur, interrupteur, bouton marche,
/// sélecteur, sélecteur de notes, vu-mètre), avec leurs états, leurs gestes et leurs bulles d'aide. Elles se
/// dessinent sur un Canvas (matières calculées par Raster.h, texte de l'hôte) et reçoivent les événements d'Events.h
/// par une Surface, qui tient le survol, le focus, la capture du pointeur, la saisie d'une valeur et la bulle.
///
/// Une commande ne connaît pas les réglages : son propriétaire lui donne, à chaque image, ce qu'elle montre (valeur,
/// valeur du preset, textes), et elle lui rend les gestes (début, nouvelle valeur, fin) par des fonctions. Pixels
/// logiques ; mouvements calmes (Surface::setReducedMotion : aucun mouvement).

class Surface;

/// Bulle d'aide : un titre en gras, un texte, des lignes discrètes (plage, état du réglage).
struct Tip {
    std::string title, body;
    std::vector<std::string> notes;
    bool empty() const { return title.empty() && body.empty() && notes.empty(); }
    bool operator==(const Tip& o) const { return title == o.title && body == o.body && notes == o.notes; }
};

/// Bulle que montre une commande au point survolé : son contenu, le rectangle au-dessus duquel elle se pose, et si
/// elle s'affiche même quand les bulles au survol sont coupées (celle du « ? » d'un réglage sans effet : on la
/// demande).
struct TipRequest {
    Tip tip;
    Rect anchor;
    bool always = false;
};

/// Matière d'une commande : une image en pixels de l'écran, repeinte seulement quand ce qu'elle montre change (sa
/// clé), et posée calée sur les pixels de l'écran.
class Art {
public:
    /// Prépare l'image du rectangle (pixels logiques) à la densité `scale`, origine calée sur un pixel de l'écran. Vrai
    /// s'il faut la repeindre (clé, taille ou densité changées) : elle est alors vidée.
    bool prepare(Rect r, float scale, const std::string& key);
    /// Même chose, rectangle donné en pixels de l'écran.
    bool preparePixels(int x, int y, int w, int h, float scale, const std::string& key);
    Image& image() { return image_; }
    /// Origine de l'image (pixels logiques) : les boîtes à peindre s'y rapportent.
    Point origin() const { return {static_cast<float>(x_) / scale_, static_cast<float>(y_) / scale_}; }
    void draw(Canvas& c);

private:
    Image image_;
    std::string key_;
    float scale_ = 1.0f;
    int x_ = 0, y_ = 0;
};

/// Commande : place, thème, bulle, états tenus par la surface, gestes.
class Control {
public:
    virtual ~Control() = default;

    Rect frame;  ///< place de la commande (pixels logiques), posée par le propriétaire
    /// Zone où elle se montre (une zone qui défile) : hors d'elle, rien n'est dessiné ni touché. Vide : partout.
    Rect clip;

    /// Sur le panneau clair (matières et encres du thème clair) ; sinon sombre (le cadre l'est toujours).
    void setLight(bool light);
    bool light() const { return light_; }
    /// Bulle d'aide au survol (le nom du réglage, son aide, sa plage, son état).
    void setTip(Tip tip);
    /// Cachée : ni dessinée, ni touchée, ni dans l'ordre de tabulation ; elle garde sa place dans la surface (le
    /// potard de la porteuse fixe et celui de la porteuse suiveuse se relaient sans que le focus se perde).
    void setVisible(bool visible);
    bool visible() const { return visible_; }

    /// États imposés, pour une planche des états : survol, tenu (glisser, appui), focus clavier visible.
    struct Forced {
        bool hover = false, active = false, focus = false;
    } forced;

    // Ce que la surface demande à la commande.
    virtual bool hit(Point p) const { return frame.contains(p); }
    virtual bool focusable() const { return true; }
    /// Partie survolée (0 : aucune) : la surface redessine quand elle change.
    virtual int part(Point) const { return 0; }
    virtual void pointer(const PointerEvent&) {}
    virtual bool wheel(const WheelEvent&) { return false; }
    virtual bool key(const KeyEvent&) { return false; }
    virtual TipRequest tipAt(Point) const { return {tip_, frame, false}; }
    virtual Cursor cursor(Point) const { return Cursor::Default; }
    /// Avance les mouvements de `seconds` ; vrai si l'aspect a changé.
    virtual bool animate(double /*seconds*/, bool /*reducedMotion*/) { return false; }
    virtual void draw(Canvas& c, float scale) = 0;

    /// Change à chaque modification de ce que la commande montre.
    std::uint64_t version() const { return version_; }

protected:
    void touch() { ++version_; }
    Surface* surface() const { return surface_; }
    const material::Tokens& tokens() const;
    bool hovered() const;       ///< pointeur au-dessus
    bool held() const;          ///< pointeur capturé (glisser, appui)
    bool focused() const;       ///< focus clavier (après un clic ou une tabulation)
    bool focusVisible() const;  ///< focus montré (après une touche)
    Point pointerAt() const;
    bool reducedMotion() const;

    Tip tip_;

private:
    friend class Surface;
    Surface* surface_ = nullptr;
    bool light_ = false, visible_ = true;
    std::uint64_t version_ = 1;
};

/// Ce que demande le propriétaire d'une saisie, en plus du texte validé (Surface::edit).
struct EditOptions {
    std::function<void(const std::string&)> change;  ///< le texte a changé (une frappe) : une recherche suit la saisie
    std::function<void(const std::string&)> enter;   ///< Entrée, après la validation
    std::function<void()> cancel;                    ///< Échap : rien n'est validé
    /// Où est le champ maintenant (il suit son propriétaire : un tiroir qui glisse) ; vide : la boîte d'ouverture.
    std::function<Rect()> box;
    /// Le propriétaire dessine le champ : le texte est calé à gauche, à `padLeft` du bord de la boîte (et jusqu'à
    /// `padRight` de l'autre), aux encres du cadre ; il glisse pour que le curseur reste visible. Sinon, la saisie d'une
    /// valeur : fond blanc, texte centré.
    bool plain = false;
    float padLeft = 0.0f, padRight = 0.0f;
    TextStyle style = TextStyle::Value;
};

/// Champ de saisie d'une ligne (valeur d'un potard, recherche, nom d'un preset) : curseur fixe (il ne clignote pas),
/// sélection, Entrée valide, Échap annule. Ouvert par Surface::edit.
class TextField {
public:
    void begin(Rect box, std::string text, const EditOptions& options = {});
    /// Touche : vrai si le champ l'a prise.
    bool key(const KeyEvent& e);
    void pointer(const PointerEvent& e);
    void draw(Canvas& c, float scale, const material::Tokens& t);
    const std::string& text() const { return text_; }
    Rect box() const { return box_; }
    void moveTo(Rect box) { box_ = box; }

private:
    std::size_t caretAt(float x) const;
    void erase();  ///< efface la sélection

    Rect box_;
    std::string text_;
    bool plain_ = false;
    float padLeft_ = 0.0f, padRight_ = 0.0f, scroll_ = 0.0f;  ///< texte calé à gauche : marges, glissement
    TextStyle style_ = TextStyle::Value;
    std::size_t caret_ = 0, anchor_ = 0;  ///< octets UTF-8 ; la sélection va de l'un à l'autre
    std::vector<float> edges_;            ///< x de chaque limite de caractère (au dernier dessin)
    std::vector<std::size_t> offsets_;    ///< octet de chaque limite
    bool selecting_ = false;
    Art art_;
};

/// La surface des commandes : les reçoit dans l'ordre de tabulation (et de dessin), leur distribue les événements de
/// l'hôte, tient le survol, le focus, la capture du pointeur, le champ de saisie ouvert et la bulle d'aide.
class Surface {
public:
    Surface();

    void add(Control& c);
    void clear();

    // Événements de l'hôte.
    void pointer(const PointerEvent& e);
    /// Vrai si une commande a pris la molette (sinon l'hôte peut faire défiler).
    bool wheel(const WheelEvent& e);
    /// Vrai si une commande a pris la touche (sinon elle revient à l'hôte : barre d'espace du transport…).
    bool key(const KeyEvent& e);
    void leave();      ///< le pointeur a quitté la fenêtre
    void lostFocus();  ///< la fenêtre a perdu le clavier

    /// Avance les mouvements (commandes, bulle) ; vrai s'il faut redessiner.
    bool animate(double seconds);
    /// Dessine les commandes, puis le champ de saisie ouvert et la bulle (au-dessus de tout).
    void draw(Canvas& c, float width, float height, float scale);
    /// Les mêmes en deux temps, pour poser quelque chose entre les commandes et la bulle (fondus d'une zone qui défile) ;
    /// les commandes de `from` (comprise) à `to` (exclue) dans l'ordre d'ajout, nullptr : du début, jusqu'à la fin.
    void drawControls(Canvas& c, float scale, const Control* from = nullptr, const Control* to = nullptr);
    void drawOverlays(Canvas& c, float width, float height, float scale);
    Cursor cursor() const;
    /// Change dès qu'il y a quelque chose à redessiner.
    std::uint64_t revision() const;

    /// Préférences d'affichage : bulles au survol (celles qu'on demande restent), mouvements réduits (aucun).
    void setHoverTips(bool on);
    void setReducedMotion(bool on);
    bool reducedMotion() const { return reducedMotion_; }

    /// Une couche posée sur les autres (un tiroir) : seules les commandes ajoutées à partir de `first` se touchent et se
    /// parcourent au clavier ; nullptr : toutes. Le focus et le survol d'une commande dessous la quittent.
    void setModal(const Control* first);

    // Services pour les commandes.
    /// Ouvre un champ de saisie sur `box`, au texte tout sélectionné ; `commit` reçoit le texte validé (Entrée, clic
    /// ailleurs, perte du clavier) ; Échap ferme sans rien valider. `options` : frappes, Entrée, Échap, aspect.
    void edit(Control& owner, Rect box, std::string text, std::function<void(const std::string&)> commit, EditOptions options = {});
    bool editing(const Control& owner) const { return editOwner_ == &owner; }
    /// Un champ de saisie est ouvert : les caractères tapés lui reviennent (sinon ils restent à l'hôte).
    bool editing() const { return editOwner_ != nullptr; }
    const material::Tokens& tokens(bool light) const { return light ? light_ : dark_; }
    void changed() { ++revision_; }
    /// Donne le focus clavier à une commande, montré ou non (flèches d'une rangée : le voisin le prend, montré).
    void focus(Control& c, bool visible = true);
    bool hasFocus(const Control& c) const { return focus_ == &c; }
    bool showsFocus() const { return focusVisible_; }

private:
    friend class Control;
    Control* hit(Point p) const;
    void setHover(Control* c, Point p);
    void setFocus(Control* c, bool visible);
    void hidden(Control& c);  ///< une commande vient d'être cachée : survol, capture, focus et saisie la quittent
    /// Ferme la saisie : sans rien dire (commande cachée), validée (clic ailleurs, tabulation, perte du clavier), par
    /// Entrée (validée), par Échap (rien de validé).
    enum class Close { Silent, Commit, Enter, Escape };
    void closeEdit(Close how);
    /// Le champ ouvert suit son propriétaire (EditOptions::box).
    void followOwner();
    /// Commande sous la couche posée (setModal) : ni touchée, ni parcourue.
    bool beneath(const Control* c) const;
    void updateTip();
    void drawTip(Canvas& c, float width, float height, float scale);

    std::vector<Control*> controls_;
    Control* hover_ = nullptr;
    int hoverPart_ = 0;
    Control* capture_ = nullptr;
    Control* focus_ = nullptr;
    bool focusVisible_ = false;
    Point pointer_;
    bool inside_ = false;

    TextField field_;
    Control* editOwner_ = nullptr;
    std::function<void(const std::string&)> commit_;
    EditOptions editOptions_;
    const Control* modal_ = nullptr;
    bool fieldCaptured_ = false;

    TipRequest tip_;
    bool tipShown_ = false;
    float tipOpacity_ = 0.0f;
    Art tipArt_;

    bool hoverTips_ = true, reducedMotion_ = false;
    std::uint64_t revision_ = 1;
    material::Tokens dark_, light_;
};

// --- Potard --------------------------------------------------------------------------------------------------------

/// Potard d'un réglage : libellé, cadran (socle, cuvette, fil de lumière, corps, repère, calotte), valeur. Course de
/// 270° (de 7 h 30 à 4 h 30), un réglage bipolaire part du haut. Trois tailles : L 112, M 84, S 60 px.
/// Gestes : glisser verticalement (toute la course en 180 px, 900 px avec Maj), double-clic (valeur du preset),
/// molette (1 % par cran, 0,2 % avec Maj ; un pas pour un réglage par pas), flèches (1 %, 0,1 % avec Maj), Page
/// haut et bas (10 %), Début et Fin ; un clic sur la valeur ouvre sa saisie. La valeur glisse en 0,2 s vers une
/// nouvelle position (clavier, molette, hôte), sauf pendant un glisser.
class Knob final : public Control {
public:
    enum class Size { L, M, S };
    explicit Knob(Size size = Size::M);

    static float diameter(Size size);
    /// Taille de la colonne (libellé, cadran, valeur) : largeur minimale et hauteur. `tight` : libellé sur une ligne.
    static float columnWidth(Size size);
    static float columnHeight(Size size, bool tight = false);
    /// Change de taille (une mise en page qui se resserre).
    void setSize(Size size);
    Size size() const { return size_; }
    /// Rangée serrée : le libellé tient sur une ligne, sans la place d'une seconde (`.knob-row.tight` de la maquette).
    void setTight(bool tight);

    // Ce que montre le potard (positions normalisées, 0 à 1).
    void setValue(double normalized);
    void setPreset(double normalized);
    void setModified(bool modified);  ///< retouché : losange, encoche du preset, hachures entre preset et valeur
    void setLabel(std::string label);
    void setValueText(std::string text);
    void setEditText(std::string text);  ///< texte proposé à la saisie (sans espace insécable)
    void setSteps(int steps);            ///< 0 : continu ; sinon nombre de pas (1 : interrupteur)
    void setBipolar(bool bipolar);
    /// Sans effet (les autres réglages le rendent inutile) : grisé, ne se règle plus ; `why` dans la bulle de son « ? ».
    void setDisabled(bool disabled, std::string why = {});
    /// Module coupé : le fil s'éteint presque, le repère passe au gris ; le potard se règle toujours.
    void setBypassed(bool bypassed);

    /// Gestes, vers le propriétaire : début, nouvelle position (déjà ramenée sur un pas), fin. `parse` lit une saisie
    /// et rend une position normalisée (NaN : illisible, rien ne change).
    std::function<void()> onBegin, onEnd;
    std::function<void(double)> onChange;
    std::function<double(const std::string&)> parse;

    double value() const { return value_; }
    Point dialCenter() const;

    bool hit(Point p) const override;
    bool focusable() const override { return !disabled_; }
    int part(Point p) const override;
    void pointer(const PointerEvent& e) override;
    bool wheel(const WheelEvent& e) override;
    bool key(const KeyEvent& e) override;
    TipRequest tipAt(Point p) const override;
    Cursor cursor(Point p) const override;
    bool animate(double seconds, bool reducedMotion) override;
    void draw(Canvas& c, float scale) override;

private:
    enum Part { kNone, kDial, kValue, kWhy };
    float s() const { return diameter(size_); }
    float labelBlock() const;
    Rect valueBox() const;
    Rect whyBox() const;
    void move(double normalized);  ///< geste complet (début, valeur, fin)
    double snap(double n) const;
    void paintDial(float scale, bool bright);

    Size size_;
    double value_ = 0.0, preset_ = 0.0, shown_ = 0.0;
    double glideFrom_ = 0.0, glideTime_ = -1.0;
    bool modified_ = false, bipolar_ = false, disabled_ = false, bypassed_ = false, tight_ = false;
    int steps_ = 0;
    std::string label_, valueText_, editText_, why_;
    float valueWidth_ = 56.0f;  ///< largeur du champ de la valeur (au dernier dessin)
    struct Drag {
        bool active = false;
        float y = 0.0f;
        double n = 0.0;
        bool shift = false;
    } drag_;
    float wheelRest_ = 0.0f;
    bool placed_ = false;  ///< valeur déjà posée une fois (la première ne glisse pas)
    Art art_, valueArt_, whyArt_;
};

// --- Curseur -------------------------------------------------------------------------------------------------------

/// Curseur (réglages rapides ; fader s'il est vertical) : socle en gélule, lit creux, rail où la lumière part de
/// `from` (le neutre), calotte. Une seule mesure : l'épaisseur (30 px). Valeurs dans l'unité du réglage.
/// Gestes : appui et glisser (la calotte suit le pointeur), double-clic (valeur neutre), molette et flèches (un pas),
/// Page haut et bas (dix pas), Début et Fin.
class Slider final : public Control {
public:
    Slider(double min, double max, double step, double from, double neutral, bool vertical = false);

    void setValue(double value);
    double value() const { return value_; }
    float thickness = 30.0f;

    std::function<void()> onBegin, onEnd;
    std::function<void(double)> onChange;

    void pointer(const PointerEvent& e) override;
    bool wheel(const WheelEvent& e) override;
    bool key(const KeyEvent& e) override;
    Cursor cursor(Point) const override { return Cursor::Pointer; }
    void draw(Canvas& c, float scale) override;

private:
    double norm(double v) const { return (v - min_) / (max_ - min_); }
    double snap(double v) const;
    double fromPointer(Point p) const;
    void change(double v);
    void gesture(double v);
    Rect body() const;

    double min_, max_, step_, from_, neutral_;
    bool vertical_;
    double value_ = 0.0;
    bool dragging_ = false;
    float wheelRest_ = 0.0f;
    Art art_;
};

// --- Interrupteur et bouton marche ---------------------------------------------------------------------------------

/// Interrupteur oui / non : socle en gélule, gouttière, lumière dévoilée de gauche à droite derrière la calotte qui
/// glisse (0,3 s). Hauteur 24 px (petit : 20), largeur 2,24 fois la hauteur. Un clic, Espace ou Entrée (focus
/// montré) : bascule.
class Switch final : public Control {
public:
    explicit Switch(float height = 24.0f);

    void setOn(bool on);
    /// Retouché : un anneau creux sous la position du preset (`presetOn`).
    void setOrigin(bool modified, bool presetOn);
    void setDisabled(bool disabled);
    void setBypassed(bool bypassed);
    float height() const { return h_; }
    float width() const { return 2.24f * h_; }

    std::function<void(bool)> onToggle;

    bool hit(Point p) const override;
    bool focusable() const override { return !disabled_; }
    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    Cursor cursor(Point) const override { return disabled_ ? Cursor::Default : Cursor::Pointer; }
    bool animate(double seconds, bool reducedMotion) override;
    void draw(Canvas& c, float scale) override;

private:
    void toggle();
    double slide() const;  ///< position de la calotte et du dévoilement (0 : coupé, 1 : actif)
    double fade() const;   ///< opacité de la lumière

    float h_;
    bool on_ = false, modified_ = false, presetOn_ = false, disabled_ = false, bypassed_ = false;
    bool placed_ = false;
    double slideFrom_ = 0.0, slideTo_ = 0.0, fadeFrom_ = 0.0, fadeTo_ = 0.0, time_ = 0.0, duration_ = 0.0;
    Art art_;
};

/// Bouton marche d'un module : socle rond, anneau creux qui s'emplit de lumière, calotte, icône. Diamètre 43 px.
class PowerButton final : public Control {
public:
    explicit PowerButton(float diameter = 43.0f);

    void setOn(bool on);
    void setOrigin(bool modified, bool presetOn);
    float diameter() const { return p_; }

    std::function<void(bool)> onToggle;

    bool hit(Point p) const override;
    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    Cursor cursor(Point) const override { return Cursor::Pointer; }
    void draw(Canvas& c, float scale) override;

private:
    void toggle();
    float p_;
    bool on_ = false, modified_ = false, presetOn_ = false;
    Art art_;
};

// --- Sélecteur -----------------------------------------------------------------------------------------------------

/// Sélecteur de mode : une gorge, le choix est une touche en relief avec son voyant. Un clic choisit ; au clavier, les
/// flèches passent d'un choix à l'autre.
class Selector final : public Control {
public:
    explicit Selector(std::vector<std::string> options);

    void setSelected(int index);
    /// Retouché : un anneau creux sous le choix du preset (-1 : aucun).
    void setOrigin(int presetIndex);
    /// Onglets (ceux du tiroir de la bibliothèque) : les choix se partagent toute la largeur, aux encres du cadre ; le
    /// choix est une touche allumée.
    void setTabs(bool tabs);
    /// Largeur voulue (texte des choix compris) : la place à lui donner.
    float preferredWidth(Canvas& c) const;
    static constexpr float kHeight = 32.0f;

    std::function<void(int)> onSelect;

    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    int part(Point p) const override;
    Cursor cursor(Point) const override { return Cursor::Pointer; }
    void draw(Canvas& c, float scale) override;

private:
    int indexAt(Point p) const;
    void choose(int index);

    std::vector<std::string> options_;
    std::vector<Rect> buttons_;  ///< place de chaque choix (au dernier dessin)
    int selected_ = 0, origin_ = -1;
    bool tabs_ = false;
    Art art_;
};

// --- Sélecteur de notes --------------------------------------------------------------------------------------------

/// Sélecteur des 12 notes permises : un petit clavier, chaque note permise a son voyant allumé ; une note retouchée
/// (différente du preset) a son voyant cerclé. Sans effet : à moitié transparent (les notes restent réglables).
class NotePicker final : public Control {
public:
    explicit NotePicker(std::array<std::string, 12> names);

    void setMask(int mask);
    void setPresetMask(int mask);
    void setDisabled(bool disabled);
    static constexpr float kHeight = 36.0f;

    std::function<void(int)> onToggle;  ///< note basculée (0 = do)

    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    int part(Point p) const override;
    Cursor cursor(Point) const override { return Cursor::Pointer; }
    void draw(Canvas& c, float scale) override;

private:
    Rect keyBox(int i) const;
    int indexAt(Point p) const;

    std::array<std::string, 12> names_;
    int mask_ = 0, preset_ = 0, focusIndex_ = 0, pressedIndex_ = -1;
    bool disabled_ = false;
    Art art_;
};

// --- Vu-mètre ------------------------------------------------------------------------------------------------------

/// Vu-mètre gauche / droite d'une entrée ou d'une sortie, celui du kit : en-tête (nom, niveau, voyant CLIP), prise,
/// bloc en relief et son creux, deux barres de cellules (une tranche du dégradé par cellule), graduation non
/// linéaire. Niveau moyen sur 300 ms ; cellule de crête tenue 1,5 s puis qui descend ; à l'écrêtage (crête au-dessus
/// de −0,3 dB), toutes les cellules passent au rouge 1,5 s et le voyant CLIP reste allumé jusqu'au clic.
class Meter final : public Control {
public:
    /// `output` : la sortie (prise à droite) ; sinon l'entrée (prise à gauche).
    Meter(std::string label, bool output);

    /// Hauteur de la commande (en-tête, bloc, graduation).
    static constexpr float kHeight = 70.4f;
    /// Largeur la plus étroite prévue, celle de la maquette. Plus étroit, rien ne se chevauche pour autant : le niveau
    /// perd son unité, puis disparaît, et la graduation ne garde que ses bornes.
    static constexpr float kMinWidth = 150.0f;
    /// Position (0 à 1) d'un niveau en dB sur la graduation (de −60 à 0 dB).
    static double position(double db);

    void prepare(double sampleRate);
    /// Un bloc mesuré par le traitement (niveaux par canal d'entrée ou de sortie, selon le vu-mètre).
    void push(const kbve::LevelFrame& frame);
    /// Niveaux posés directement (moyenne et crête par canal, dB), pour une planche ou un essai.
    void setLevels(double averageLeft, double peakLeft, double averageRight, double peakRight);
    /// Texte du niveau affiché (dB) ; par défaut defaultFormat (virgule).
    std::function<std::string(double)> formatDb;
    /// « −12,3 dB » : une décimale, le séparateur `decimal`, le signe moins typographique, une espace insécable ;
    /// « — dB » sous −60 dB.
    static std::string defaultFormat(double db, char decimal = ',');
    bool clipLatched() const { return latched_; }
    /// Centre de la prise (où le fil du signal se branche) et force de son voyant (0,25 à 1, suit le niveau moyen).
    Point jack() const;
    float signal() const;

    int part(Point p) const override;
    void pointer(const PointerEvent& e) override;
    bool focusable() const override { return false; }
    TipRequest tipAt(Point p) const override;
    Cursor cursor(Point p) const override;
    bool animate(double seconds, bool reducedMotion) override;
    void draw(Canvas& c, float scale) override;

    /// Bulles du voyant CLIP : éteint, allumé.
    Tip clipOffTip, clipOnTip;

private:
    Rect blockBox() const;
    Rect clipBox() const;
    int cellCount() const;

    std::string label_;
    bool output_;
    double rate_ = 0.0;
    struct Window {
        double squares = 0.0, peak = 0.0;
        int frames = 0;
    };
    std::vector<std::array<Window, 2>> recent_;  ///< blocs des 300 dernières ms
    double average_[2] = {-120.0, -120.0}, peak_[2] = {-120.0, -120.0};
    double held_[2] = {-120.0, -120.0}, holdAge_[2] = {0.0, 0.0};
    double clipLeft_ = 0.0;  ///< secondes de rouge qui restent
    bool latched_ = false;
    float clipWidth_ = 40.0f;
    Art art_, jackArt_, clipArt_;
    std::vector<Art> cells_[2];
};

}  // namespace kbve::viz
