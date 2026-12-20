#include "PluginEditor.h"
#include "AtmosPresets.h"

namespace {
// Palette taken from the concept panel: black card, grey hairlines, white bold labels, grey values,
// one green accent (the mock's "Concept UI" pill, here the power state) and ice blue for Freeze.
const juce::Colour kPage     { 0xff0b0b0b };
const juce::Colour kCard     { 0xff000000 };
const juce::Colour kHairline { 0xff2b2b2b };
const juce::Colour kText     { 0xfff2f2f2 };
const juce::Colour kSubtle   { 0xff9a9a9a };
const juce::Colour kKnobFill { 0xff101010 };
const juce::Colour kKnobRing { 0xff4d4d4d };
const juce::Colour kSelected { 0xff333333 };
const juce::Colour kGreen    { 0xff4ade80 };
const juce::Colour kGreenBg  { 0xff0e2a18 };
const juce::Colour kIce      { 0xff8fd8ff };

// Layout (one place): window 760 x 520, card inset 12, content from x 40 to 720.
constexpr int kInset = 12, kX0 = 40, kX1 = 720;
constexpr int kTitleY = 28, kSubtitleY = 60;
constexpr int kHeaderRowY = 32, kHeaderRowH = 26, kPillW = 112, kPresetW = 250, kHeaderGap = 12;
constexpr int kCharLabelY = 100, kSegY = 120, kSegH = 36;
constexpr int kRowY[2] = { 222, 340 };
constexpr int kKnobBox = 70, kNameDy = 38, kValueDy = 55;
constexpr int kSepY = 426, kFreezeY = 432, kFreezeH = 66;

// Knob order: the panel's two rows of four (document: Mix, Decay, Size, Pre-delay / Tone, Diffusion, Mod, Shimmer).
constexpr const char* kKnobIds[]    = { "mix", "decay", "size", "predelay", "tone", "diffusion", "mod", "shimmer" };
constexpr const char* kKnobLabels[] = { "MIX", "DECAY", "SIZE", "PRE-DELAY", "TONE", "DIFFUSION", "MOD", "SHIMMER" };

juce::Font font(float size, bool bold = false) { return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain)); }
juce::String utf8(const char* s) { return juce::String(juce::CharPointer_UTF8(s)); }
int knobCentreX(int col) { return kX0 + (kX1 - kX0) / 8 + col * (kX1 - kX0) / 4; }
}

namespace atmos::ui {

// ---- Look and feel --------------------------------------------------------------------------
LookAndFeel::LookAndFeel()
{
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff141414));
    setColour(juce::PopupMenu::textColourId, kText);
    setColour(juce::PopupMenu::headerTextColourId, kSubtle);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kSelected);
    setColour(juce::PopupMenu::highlightedTextColourId, kText);
    setColour(juce::Label::textColourId, kText);
}

void LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto c = juce::Rectangle<float>((float) x, (float) y, (float) w, (float) h).getCentre();
    const float r = juce::jmin(w, h) * 0.5f - 6.0f;
    const float angle = a0 + pos * (a1 - a0);
    const bool hot = s.isMouseOverOrDragging();

    g.setColour(kKnobFill);
    g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
    g.setColour(hot ? kKnobRing.brighter(0.5f) : kKnobRing);
    g.drawEllipse(c.x - r, c.y - r, 2 * r, 2 * r, 1.5f);

    // Value arc just inside the ring (thin, grey) so the setting reads at a glance.
    juce::Path arc;
    arc.addCentredArc(c.x, c.y, r - 5.0f, r - 5.0f, 0.0f, a0, angle, true);
    g.setColour(juce::Colour(0xff8a8a8a));
    g.strokePath(arc, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // The mock's centre mark: a small ring with a dot.
    g.setColour(juce::Colour(0xffd9d9d9));
    g.drawEllipse(c.x - 7.0f, c.y - 7.0f, 14.0f, 14.0f, 1.5f);
    g.setColour(kText);
    g.fillEllipse(c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f);

    // Pointer dot on the knob face.
    const float pr = r - 12.0f;
    const juce::Point<float> p(c.x + pr * std::sin(angle), c.y - pr * std::cos(angle));
    g.fillEllipse(p.x - 2.5f, p.y - 2.5f, 5.0f, 5.0f);
}

// ---- Segmented choice -----------------------------------------------------------------------
SegmentedChoice::SegmentedChoice(juce::RangedAudioParameter& param, juce::StringArray l)
    : labels(std::move(l)),
      attachment(param, [this](float v) { index = juce::roundToInt(v); repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
}

void SegmentedChoice::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float segW = b.getWidth() / (float) labels.size();
    for (int i = 0; i < labels.size(); ++i) {
        const auto seg = juce::Rectangle<float>(b.getX() + i * segW, b.getY(), segW, b.getHeight());
        const bool sel = i == index;
        if (sel) { g.setColour(kSelected); g.fillRoundedRectangle(seg.reduced(2.0f), b.getHeight() * 0.5f - 2.0f); }
        g.setColour(sel ? kText : kSubtle);
        g.setFont(font(13.0f, sel));
        g.drawText(labels[i], seg, juce::Justification::centred);
    }
}

void SegmentedChoice::mouseDown(const juce::MouseEvent& e)
{
    const int i = juce::jlimit(0, labels.size() - 1, (int) (e.position.x * labels.size() / (float) getWidth()));
    if (i != index) attachment.setValueAsCompleteGesture((float) i);
}

// ---- Freeze row -----------------------------------------------------------------------------
FreezeRow::FreezeRow(juce::RangedAudioParameter& param)
    : attachment(param, [this](float v) { on = v > 0.5f; repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

static void drawSnowflake(juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col)
{
    juce::Path p;
    for (int k = 0; k < 6; ++k) {
        const float a = juce::MathConstants<float>::pi / 3.0f * (float) k;
        const auto dir = juce::Point<float>(std::sin(a), -std::cos(a));
        const auto tip = c + dir * r;
        p.startNewSubPath(c); p.lineTo(tip);
        const auto mid = c + dir * (r * 0.6f);
        for (float side : { -1.0f, 1.0f }) {   // small branches
            const float b = a + side * 0.75f;
            p.startNewSubPath(mid);
            p.lineTo(mid + juce::Point<float>(std::sin(b), -std::cos(b)) * (r * 0.35f));
        }
    }
    g.setColour(col);
    g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void FreezeRow::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const bool lit = on && !released;
    if (lit) { g.setColour(kIce.withAlpha(0.07f)); g.fillRoundedRectangle(b, 8.0f); }
    g.setColour(lit ? kIce : kText);
    g.setFont(font(14.0f, true));
    g.drawText("FREEZE", b.withTrimmedTop(10.0f).withHeight(18.0f).withTrimmedLeft(lit ? 12.0f : 0.0f), juce::Justification::centredLeft);
    g.setColour(kSubtle);
    g.setFont(font(11.0f));
    g.drawText(!on ? "Infinite sustain" : released ? "Released while bypassed" : "Holding the tail",
               b.withTrimmedTop(32.0f).withHeight(16.0f).withTrimmedLeft(lit ? 12.0f : 0.0f), juce::Justification::centredLeft);
    drawSnowflake(g, { b.getRight() - 22.0f, b.getCentreY() }, 13.0f, lit ? kIce : kSubtle);
}

void FreezeRow::mouseDown(const juce::MouseEvent&) { attachment.setValueAsCompleteGesture(on ? 0.0f : 1.0f); }

// ---- Power pill -----------------------------------------------------------------------------
PowerPill::PowerPill(juce::RangedAudioParameter& param)
    : attachment(param, [this](float v) { bypassed = v > 0.5f; repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void PowerPill::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto fg = bypassed ? kSubtle : kGreen;
    g.setColour(bypassed ? juce::Colour(0xff1c1c1c) : kGreenBg);
    g.fillRoundedRectangle(b, b.getHeight() * 0.5f);

    // Power glyph: open ring with a bar.
    const auto c = juce::Point<float>(b.getX() + 16.0f, b.getCentreY());
    juce::Path glyph;
    glyph.addCentredArc(c.x, c.y, 6.0f, 6.0f, 0.0f, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
    glyph.startNewSubPath(c.x, c.y - 8.0f); glyph.lineTo(c.x, c.y - 1.5f);
    g.setColour(fg);
    g.strokePath(glyph, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setFont(font(11.0f, true));
    g.drawText(bypassed ? "BYPASSED" : "ACTIVE", b.withTrimmedLeft(28.0f).withTrimmedRight(8.0f), juce::Justification::centred);
}

void PowerPill::mouseDown(const juce::MouseEvent&) { attachment.setValueAsCompleteGesture(bypassed ? 0.0f : 1.0f); }

// ---- Preset box -----------------------------------------------------------------------------
void PresetBox::setPresetName(const juce::String& name, bool modified)
{
    if (name != text || modified != dirty) { text = name; dirty = modified; repaint(); }
}

void PresetBox::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(juce::Colour(0xff0d0d0d));
    g.fillRoundedRectangle(b, b.getHeight() * 0.5f);
    g.setColour(kHairline);
    g.drawRoundedRectangle(b, b.getHeight() * 0.5f, 1.0f);

    // Arrows as triangles (no font glyph needed).
    const float cy = b.getCentreY();
    juce::Path left, right;
    left.addTriangle(b.getX() + 12.0f, cy, b.getX() + 19.0f, cy - 5.0f, b.getX() + 19.0f, cy + 5.0f);
    right.addTriangle(b.getRight() - 12.0f, cy, b.getRight() - 19.0f, cy - 5.0f, b.getRight() - 19.0f, cy + 5.0f);
    g.setColour(kSubtle);
    g.fillPath(left); g.fillPath(right);

    g.setColour(kText);
    g.setFont(font(12.0f, true));
    g.drawText(text + (dirty ? " *" : ""), b.reduced(30.0f, 0.0f), juce::Justification::centred, true);
}

void PresetBox::mouseDown(const juce::MouseEvent& e)
{
    if (e.position.x < 28.0f)                   { if (onStep) onStep(-1); }
    else if (e.position.x > getWidth() - 28.0f) { if (onStep) onStep(+1); }
    else if (onMenu) onMenu();
}

} // namespace atmos::ui

// ---- Editor ---------------------------------------------------------------------------------
AtmosEditor::AtmosEditor(AtmosProcessor& p)
    : AudioProcessorEditor(&p), proc(p),
      character(*p.apvts.getParameter("character"), { "SPACE", "AMBIENT" }),
      freeze(*p.apvts.getParameter("freeze")),
      power(*p.apvts.getParameter("bypass"))
{
    setLookAndFeel(&lnf);

    for (int i = 0; i < kKnobs; ++i) {
        auto& k = knobs[(size_t) i];
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        k.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        k.setMouseDragSensitivity(220);
        addAndMakeVisible(k);
        attachments[(size_t) i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, kKnobIds[i], k);
        const int pi = atmos::params::indexOf(kKnobIds[i]);
        k.setDoubleClickReturnValue(true, atmos::params::table[(size_t) pi].def);
        k.onValueChange = [this, i] { updateValueText(i); };

        auto& n = names[(size_t) i];
        n.setText(kKnobLabels[i], juce::dontSendNotification);
        n.setFont(font(11.0f, true));
        n.setJustificationType(juce::Justification::centred);
        n.setColour(juce::Label::textColourId, kText);
        n.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(n);

        auto& v = values[(size_t) i];
        v.setFont(font(11.0f));
        v.setJustificationType(juce::Justification::centred);
        v.setColour(juce::Label::textColourId, kSubtle);
        v.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(v);
        updateValueText(i);
    }

    addAndMakeVisible(character);
    addAndMakeVisible(freeze);
    addAndMakeVisible(power);
    addAndMakeVisible(presetBox);
    presetBox.onStep = [this](int d) { proc.presets.step(d); timerCallback(); };
    presetBox.onMenu = [this] { showPresetMenu(); };

    setSize(kWidth, kHeight);
    timerCallback();
    startTimerHz(10);
}

AtmosEditor::~AtmosEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void AtmosEditor::updateValueText(int i)
{
    const double v = knobs[(size_t) i].getValue();
    const int ch = proc.apvts.getRawParameterValue("character")->load() > 0.5f ? 1 : 0;
    juce::String t;
    switch (i) {
        case 1: {   // Decay in seconds; the range depends on Character
            const float s = atmos::decaySeconds((float) v, ch);
            t = s < 1.0f ? juce::String(s, 2) + " s" : s < 10.0f ? juce::String(s, 1) + " s" : juce::String(juce::roundToInt(s)) + " s";
            break;
        }
        case 3: t = juce::String(juce::roundToInt(v)) + " ms"; break;
        case 4: t = atmos::toneWord((float) v); break;
        case 7: t = v < 0.005 ? juce::String("Off") : juce::String(juce::roundToInt(v * 100.0)) + "%"; break;
        default: t = juce::String(juce::roundToInt(v * 100.0)) + "%"; break;
    }
    values[(size_t) i].setText(t, juce::dontSendNotification);
}

void AtmosEditor::timerCallback()
{
    const int ch = proc.apvts.getRawParameterValue("character")->load() > 0.5f ? 1 : 0;
    if (ch != lastCharacter) { lastCharacter = ch; updateValueText(1); }
    presetBox.setPresetName(proc.presets.getCurrentName(), proc.presets.isModified());
    freeze.setReleasedByBypass(proc.apvts.getRawParameterValue("bypass")->load() > 0.5f);
}

void AtmosEditor::showPresetMenu()
{
    const auto all = proc.presets.list();
    juce::PopupMenu menu, user;
    for (int c = 0; c < 2; ++c) {
        menu.addSectionHeader(c == 0 ? "SPACE" : "AMBIENT");
        for (int i = 0; i < all.size(); ++i) {
            if (!all[i].factory) continue;
            const auto* fp = atmos::presets::find(all[i].name.toRawUTF8());
            float chv = 0.0f;
            for (const auto& v : fp->values) if (juce::String(v.id) == "character") chv = v.value;
            if ((chv > 0.5f ? 1 : 0) != c) continue;
            menu.addItem(i + 1, all[i].name, true, all[i].name == proc.presets.getCurrentName());
        }
    }
    for (int i = 0; i < all.size(); ++i)
        if (!all[i].factory) user.addItem(i + 1, all[i].name, true, all[i].name == proc.presets.getCurrentName());
    if (user.getNumItems() > 0) { menu.addSectionHeader("USER"); menu.addSubMenu("User presets", user); }
    menu.addSeparator();
    menu.addItem(9001, utf8("Save preset\xe2\x80\xa6"));
    menu.addItem(9002, utf8("Load preset file\xe2\x80\xa6"));

    juce::Component::SafePointer<AtmosEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetBox),
                       [safe](int result) { if (safe != nullptr) safe->handleMenuResult(result); });
}

void AtmosEditor::handleMenuResult(int result)
{
    if (result <= 0) return;
    juce::Component::SafePointer<AtmosEditor> safe(this);
    const auto folder = PresetManager::userFolder();
    if (result == 9001) {
        folder.createDirectory();
        chooser = std::make_unique<juce::FileChooser>("Save preset", folder.getChildFile(proc.presets.getCurrentName()), juce::String("*") + PresetManager::fileExtension);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe](const juce::FileChooser& fc) { if (safe != nullptr) safe->savePresetChosen(fc.getResult()); });
        return;
    }
    if (result == 9002) {
        chooser = std::make_unique<juce::FileChooser>("Load preset", folder.exists() ? folder : juce::File(), juce::String("*") + PresetManager::fileExtension);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe](const juce::FileChooser& fc) { if (safe != nullptr) safe->loadPresetChosen(fc.getResult()); });
        return;
    }
    const auto all = proc.presets.list();
    if (result - 1 < all.size()) proc.presets.load(all[result - 1]);
    timerCallback();
}

void AtmosEditor::savePresetChosen(const juce::File& f)
{
    if (f != juce::File()) proc.presets.saveFile(f);
    timerCallback();
}

void AtmosEditor::loadPresetChosen(const juce::File& f)
{
    if (f.existsAsFile()) proc.presets.loadFile(f);
    timerCallback();
}

void AtmosEditor::paint(juce::Graphics& g)
{
    g.fillAll(kPage);
    const auto card = getLocalBounds().reduced(kInset).toFloat();
    g.setColour(kCard);
    g.fillRoundedRectangle(card, 10.0f);
    g.setColour(kHairline);
    g.drawRoundedRectangle(card.reduced(0.5f), 10.0f, 1.0f);

    g.setColour(kText);
    g.setFont(font(26.0f, true));
    g.drawText("ATMOS", kX0, kTitleY, 240, 32, juce::Justification::centredLeft);
    g.setColour(kSubtle);
    g.setFont(font(11.0f));
    g.drawText(utf8("STEREO REVERB \xc2\xb7 SPACE / AMBIENT"), kX0 + 1, kSubtitleY, 320, 16, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xffcfcfcf));
    g.setFont(font(11.0f, true));
    g.drawText("CHARACTER", kX0, kCharLabelY, kX1 - kX0, 14, juce::Justification::centred);

    g.setColour(kHairline);
    g.drawHorizontalLine(kSepY, (float) kX0, (float) kX1);
}

void AtmosEditor::resized()
{
    power.setBounds(kX1 - kPillW, kHeaderRowY, kPillW, kHeaderRowH);
    presetBox.setBounds(kX1 - kPillW - kHeaderGap - kPresetW, kHeaderRowY, kPresetW, kHeaderRowH);
    character.setBounds(kX0, kSegY, kX1 - kX0, kSegH);

    for (int i = 0; i < kKnobs; ++i) {
        const int cx = knobCentreX(i % 4), cy = kRowY[i / 4];
        knobs[(size_t) i].setBounds(cx - kKnobBox / 2, cy - kKnobBox / 2, kKnobBox, kKnobBox);
        names[(size_t) i].setBounds(cx - 70, cy + kNameDy, 140, 16);
        values[(size_t) i].setBounds(cx - 70, cy + kValueDy, 140, 15);
    }
    freeze.setBounds(kX0, kFreezeY, kX1 - kX0, kFreezeH);
}
