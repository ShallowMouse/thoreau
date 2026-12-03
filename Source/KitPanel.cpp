#include "KitPanel.h"

namespace thoreau
{

using namespace Pequod;

KitPanel::KitPanel (DrumEngine& e) : engine (e)
{
    kitBox.setTooltip ("The kit. Changing it resets each drum's sound knobs, level and pan to the kit's (patterns stay). "
                       "Your own kits are at the bottom: save the drums as they are now as one of yours");
    kitBox.onChange = [this]
    {
        const int id = kitBox.getSelectedId();
        auto& p = engine.project;
        if (id == 900) { refresh(); saveKitAs(); return; }
        if (id == 901)
        {
            // forget the kit of yours it's on
            for (auto& f : userKits)
                if (f.getFileNameWithoutExtension() == juce::File::createLegalFileName (p.userKitName)) f.deleteFile();
            if (onMessage) onMessage ("kit forgotten: " + p.userKitName);
            p.userKitName = {};
            refresh();
            return;
        }
        if (id >= 1000)
        {
            const auto f = userKits[id - 1000];
            juce::String err;
            if (auto xml = juce::XmlDocument::parse (f); xml != nullptr && p.loadUserKit (*xml, err))
            {
                engine.kitChanged();
                if (onMessage) onMessage (err.isNotEmpty() ? "!! " + err : "your kit: " + p.userKitName);
                refresh();
                if (onKitChanged) onKitChanged();
            }
            else if (onMessage) onMessage ("!! " + (err.isNotEmpty() ? err : f.getFileName() + " couldn't be read"));
            return;
        }
        const int k = id - 1;
        if (k < 0 || (k == p.kit.load() && p.userKitName.isEmpty())) return;
        p.setKit (k);
        engine.kitChanged();
        refresh();
        if (onKitChanged) onKitChanged();
    };
    addAndMakeVisible (kitBox);
    refresh();
}

void KitPanel::fillKitBox()
{
    kitBox.clear (juce::dontSendNotification);
    for (int i = 0; i < (int) kits().size(); ++i)
    {
        if (i == 1) kitBox.addSeparator();
        kitBox.addItem (kits()[(size_t) i].name, i + 1);
    }
    userKits = library.findChildFiles (juce::File::findFiles, false, "*.xml");
    userKits.sort();
    kitBox.addSeparator();
    if (! userKits.isEmpty())
    {
        kitBox.addSectionHeading ("YOUR KITS");
        for (int i = 0; i < userKits.size(); ++i)
        {
            auto name = userKits[i].getFileNameWithoutExtension();
            if (auto xml = juce::XmlDocument::parse (userKits[i])) name = xml->getStringAttribute ("name", name);
            kitBox.addItem (name, 1000 + i);
        }
        kitBox.addSeparator();
    }
    kitBox.addItem ("Save these drums as a kit of yours...", 900);
    if (engine.project.userKitName.isNotEmpty())
        kitBox.addItem ("Forget the kit \"" + engine.project.userKitName + "\"", 901);
}

void KitPanel::saveKitAs()
{
    auto* w = new juce::AlertWindow ("Save a kit of yours",
                                     "The drums as they are now (each one's kit, sound, sample and note) and the mix, as a kit you can load into any project.",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", engine.project.userKitName.isNotEmpty() ? engine.project.userKitName : kitAt (engine.project.kit).name + " (MINE)", "Name");
    w->addButton ("SAVE", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<KitPanel> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int r)
    {
        const auto name = w->getTextEditorContents ("name").trim().toUpperCase();
        if (safe == nullptr || r != 1 || name.isEmpty()) return;
        auto& p = safe->engine.project;
        safe->library.createDirectory();
        const auto f = safe->library.getChildFile (juce::File::createLegalFileName (name) + ".xml");
        if (p.userKitToXml (name)->writeTo (f))
        {
            p.userKitName = name;
            p.changed();
            if (safe->onMessage) safe->onMessage ("kit saved: " + name);
            if (safe->onEdited) safe->onEdited();
        }
        else if (safe->onMessage) safe->onMessage ("!! couldn't save " + f.getFullPathName());
        safe->refresh();
    }), true);
}

void KitPanel::refresh()
{
    fillKitBox();
    int id = engine.project.kit.load() + 1;
    for (int i = 0; i < userKits.size(); ++i)
        if (userKits[i].getFileNameWithoutExtension() == juce::File::createLegalFileName (engine.project.userKitName)) id = 1000 + i;
    kitBox.setSelectedId (id, juce::dontSendNotification);
    repaint();
}

void KitPanel::resized()
{
    auto r = getLocalBounds().reduced (24, 8);
    titleArea = r.removeFromTop (30);
    kitBox.setBounds (titleArea.withTrimmedLeft (50).reduced (0, 3));
    descArea = r.removeFromTop (44);
    outsArea = r;
}

void KitPanel::paint (juce::Graphics& g)
{
    drawModulePanel (g, getLocalBounds().toFloat(), true);
    g.setColour (Pequod::Colours::mustard);
    g.setFont (heading (16.0f));
    g.drawText ("KIT", titleArea.withWidth (46), juce::Justification::centredLeft);

    const auto& kit = kitAt (engine.project.kit);
    g.setColour (Pequod::Colours::textDim);
    g.setFont (body (11.5f));
    const auto& p = engine.project;
    g.drawFittedText (p.userKitName.isNotEmpty() ? "Yours: " + p.userKitName + ", on " + kit.name + ". " + kit.description : kit.description,
                      descArea, juce::Justification::topLeft, 3, 0.9f);

    // its outputs, as the real thing has them
    auto r = outsArea.reduced (0, 2);
    g.setFont (heading (10.5f));
    g.setColour (Pequod::Colours::text);
    g.drawText ("OUTPUTS", r.removeFromTop (16), juce::Justification::centredLeft);
    const bool mics = KitBus::hasMics (engine.project.kit.load());
    juce::StringArray outs;
    outs.add (mics ? "12 close mics" : "12 voice outs");
    if (mics) { outs.add ("overheads L/R"); outs.add ("room L/R"); }
    outs.add ("mix L/R");
    // a row of jacks, labelled
    const int n = outs.size();
    const float w = (float) r.getWidth() / (float) n;
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<float> ((float) r.getX() + w * (float) i, (float) r.getY(), w, (float) r.getHeight());
        const auto c = cell.removeFromTop (28.0f).getCentre();
        g.setColour (juce::Colour (0xff0b0b0b));
        g.fillEllipse (c.x - 9.0f, c.y - 9.0f, 18.0f, 18.0f);
        g.setColour (juce::Colour (0xff9a9a9a));
        g.drawEllipse (c.x - 9.0f, c.y - 9.0f, 18.0f, 18.0f, 2.0f);
        g.setColour (juce::Colour (0xff000000));
        g.fillEllipse (c.x - 4.0f, c.y - 4.0f, 8.0f, 8.0f);
        g.setColour (Pequod::Colours::textDim);
        g.setFont (body (10.5f));
        g.drawFittedText (outs[i], cell.toNearestInt(), juce::Justification::centredTop, 2, 0.85f);
    }
}

} // namespace thoreau
