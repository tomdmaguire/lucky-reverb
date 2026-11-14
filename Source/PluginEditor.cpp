#include "PluginEditor.h"
#include "dsp/DecayShaper.h"

namespace
{
constexpr int topBarHeight = 48;
constexpr int stripHeight = 156;
constexpr int logoWidth = 196;
constexpr int tabWidth = 96;
constexpr int pillWidth = 340;
constexpr int iconWidth = 52;
constexpr int knobSize = 84;
constexpr juce::uint32 refreshIntervalMs = 250;

juce::String formatHz (double hertz)
{
    return hertz >= 1000.0 ? juce::String (hertz / 1000.0, hertz >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hertz)) + " Hz";
}

/** The program name in a catalogue id such as "Chambers/17 Sunset Chamber", without its category or number. */
juce::String programNameFromId (const juce::String& id)
{
    const auto name = id.fromLastOccurrenceOf ("/", false, false);
    const auto number = name.upToFirstOccurrenceOf (" ", false, false);
    return number.containsOnly ("0123456789") && number.isNotEmpty() ? name.fromFirstOccurrenceOf (" ", false, false) : name;
}

/** Stores where on the knob the reverb's current IR sits, so the knob can show the part still being rebuilt in grey. */
void showAppliedValue (juce::Slider& slider, float appliedValue)
{
    const auto proportion = appliedValue < 0.0f ? -1.0 : slider.valueToProportionOfLength (appliedValue);
    auto& properties = slider.getProperties();
    if (! juce::approximatelyEqual (static_cast<double> (properties.getWithDefault ("applied", -1.0)), proportion))
    {
        properties.set ("applied", proportion);
        slider.repaint();
    }
}
} // namespace

LuckySevenView::LuckySevenView (LuckySevenProcessor& p)
    : audioProcessor (p),
      browser ([this] (const juce::String& id) { audioProcessor.selectIr (id); },
               [this] (const juce::String& id) { audioProcessor.getCatalogue().toggleFavourite (id); },
               { [this] { audioProcessor.getCatalogue().downloadBricastiIrs(); },
                 [this] { audioProcessor.getCatalogue().getDownloader().cancel(); },
                 [this] { audioProcessor.getCatalogue().getRoot().startAsProcess(); },
                 [this] { chooseFolder(); },
                 [this] { audioProcessor.getCatalogue().rescan(); } })
{
    setLookAndFeel (&lookAndFeel.get());
    addAndMakeVisible (browser);
    browser.setLevelSource ([this] { return audioProcessor.takePeaks(); });

    std::set<int> savedFilter;
    for (const auto& token : juce::StringArray::fromTokens (
             audioProcessor.getParameters().state.getProperty (LuckySevenProcessor::mapFilterProperty).toString(), ",", ""))
        if (token.isNotEmpty())
            savedFilter.insert (token.getIntValue());
    browser.setMapFilter (savedFilter);
    browser.onMapFilterChanged ([this] (const std::set<int>& filter)
    {
        juce::StringArray tokens;
        for (const auto category : filter)
            tokens.add (juce::String (category));
        audioProcessor.getParameters().state.setProperty (LuckySevenProcessor::mapFilterProperty, tokens.joinIntoString (","), nullptr);
    });

    for (auto* tab : { &mapTab, &listTab })
    {
        tab->setClickingTogglesState (true);
        tab->setRadioGroupId (7001);
        addAndMakeVisible (*tab);
    }
    mapTab.onClick = [this] { if (mapTab.getToggleState()) setView (lucky::BrowserPanel::View::map); };
    listTab.setComponentID ("listTab");
    listTab.onClick = [this] { if (listTab.getToggleState()) setView (lucky::BrowserPanel::View::list); };
    mapTab.setTooltip ("Sound map (Tab switches views)");
    listTab.setTooltip ("Program list (Tab switches views)");
    setView (lucky::BrowserPanel::viewFromString (
        audioProcessor.getParameters().state.getProperty (LuckySevenProcessor::viewProperty, "map").toString()));

    previousButton.onClick = [this] { stepProgram (-1); };
    nextButton.onClick = [this] { stepProgram (1); };
    previousButton.setLookAndFeel (&knobLook);
    nextButton.setLookAndFeel (&knobLook);
    previousButton.setTooltip ("Previous program");
    nextButton.setTooltip ("Next program");
    addAndMakeVisible (previousButton);
    addAndMakeVisible (nextButton);

    programButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    programButton.onClick = [this]
    {
        setView (listTab.getToggleState() ? lucky::BrowserPanel::View::map : lucky::BrowserPanel::View::list);
    };
    addAndMakeVisible (programButton);

    logoButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    logoButton.setTooltip ("Back to the map");
    logoButton.onClick = [this] { setView (lucky::BrowserPanel::View::map); };
    addAndMakeVisible (logoButton);

    for (size_t i = 0; i < slotButtons.size(); ++i)
    {
        auto& button = slotButtons[i];
        button.setButtonText (i == 0 ? "A" : "B");
        button.getProperties().set ("small", true);
        button.setTooltip ("A/B: compare two complete settings. Each slot remembers the program and every control.");
        button.onClick = [this, i]
        {
            audioProcessor.switchToSlot (static_cast<int> (i));
            for (size_t k = 0; k < slotButtons.size(); ++k)
                slotButtons[k].setToggleState (static_cast<int> (k) == audioProcessor.getActiveSlot(), juce::dontSendNotification);
        };
        button.setToggleState (static_cast<int> (i) == audioProcessor.getActiveSlot(), juce::dontSendNotification);
        addAndMakeVisible (button);
    }

    favouriteButton.onClick = [this] { audioProcessor.getCatalogue().toggleFavourite (shownSelection); };
    addAndMakeVisible (favouriteButton);

    lucky::setUpMenuButton (menuButton, 16);
    menuButton.onClick = [this] { showMenu(); };
    menuButton.setTooltip ("IR folder options");
    addAndMakeVisible (menuButton);

    setupKnob (predelay, LuckySevenProcessor::predelayId, "PRE-DELAY");
    setupKnob (decay, LuckySevenProcessor::decayId, "DECAY");
    setupKnob (lowCut, LuckySevenProcessor::lowCutId, "LOW CUT");
    setupKnob (damping, LuckySevenProcessor::dampingId, "DAMPING");
    setupKnob (width, LuckySevenProcessor::widthId, "WIDTH");
    setupKnob (mix, LuckySevenProcessor::mixId, "MIX");
    setupRangeLabels (lowCut, "20 Hz", "1 kHz");
    setupRangeLabels (damping, "250 Hz", "20 kHz");

    lowCut.slider.textFromValueFunction = [] (double hertz) { return hertz <= lucky::ReverbEngine::minCutHz + 0.5 ? juce::String ("OFF") : formatHz (hertz); };
    damping.slider.textFromValueFunction = [] (double hertz) { return hertz >= lucky::dampingOffHz ? juce::String ("OFF") : formatHz (hertz); };
    lowCut.slider.getProperties().set ("cut", "low");
    damping.slider.getProperties().set ("cut", "high");
    lowCut.slider.setTooltip ("Low cut on the reverb only, 12 dB/oct");
    damping.slider.setTooltip ("Makes high frequencies above this die away faster: the start of the reverb darkens a little, the tail a lot");
    width.slider.textFromValueFunction = [] (double percent) { return percent < 0.5 ? juce::String ("MONO") : juce::String (juce::roundToInt (percent)) + "%"; };
    width.slider.setTooltip ("Stereo width of the reverb only, from mono to the IR's own width");

    predelay.slider.textFromValueFunction = [] (double ms) { return juce::String (juce::roundToInt (ms)) + " ms"; };
    mix.label.setVisible (false);
    for (size_t i = 0; i < modeButtons.size(); ++i)
    {
        auto& button = modeButtons[i];
        button.setButtonText (LuckySevenProcessor::outputModes[static_cast<int> (i)].toUpperCase());
        button.getProperties().set ("small", true);
        button.setClickingTogglesState (false);
        button.onClick = [this, i] { modeAttachment->setValueAsCompleteGesture (static_cast<float> (i)); };
        addAndMakeVisible (button);
    }
    modeButtons[0].setTooltip ("Mix: crossfade between dry and reverb");
    modeButtons[1].setTooltip ("Blend: dry stays at 0 dB, the knob sets the reverb level");
    modeButtons[2].setTooltip ("Send: 100% reverb, for return tracks");

    modeAttachment = std::make_unique<juce::ParameterAttachment> (
        *audioProcessor.getParameters().getParameter (LuckySevenProcessor::outputModeId),
        [this] (float value) { showOutputMode (juce::roundToInt (value)); });
    modeAttachment->sendInitialUpdate();
    decay.slider.textFromValueFunction = [this] (double percent)
    {
        const auto original = audioProcessor.getOriginalT60();
        return original > 0.0f ? lucky::theme::formatSeconds (original * static_cast<float> (percent) / 100.0f)
                               : juce::String (juce::roundToInt (percent)) + "%";
    };
    decay.slider.setTooltip ("Shortens the reverb tail; 100% is the original decay");

    audioProcessor.getCatalogue().addChangeListener (this);
    audioProcessor.getCatalogue().getDownloader().addChangeListener (this);
    audioProcessor.getCatalogue().rescan();
    refreshItems();

    for (auto* child : getChildren())
        if (child != &browser)
        {
            child->setWantsKeyboardFocus (false);
            child->setMouseClickGrabsKeyboardFocus (false);
        }

    setSize (baseWidth, baseHeight);
    startTimerHz (30);
}

LuckySevenView::~LuckySevenView()
{
    audioProcessor.getCatalogue().getDownloader().removeChangeListener (this);
    audioProcessor.getCatalogue().removeChangeListener (this);
    for (auto* knob : { &predelay, &decay, &lowCut, &damping, &width, &mix })
        knob->slider.setLookAndFeel (nullptr);
    previousButton.setLookAndFeel (nullptr);
    nextButton.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void LuckySevenView::setupLabel (juce::Label& label, const juce::String& text)
{
    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (lucky::theme::labelFont (11.0f));
    label.setColour (juce::Label::textColourId, lucky::theme::textDim);
    addAndMakeVisible (label);
}

void LuckySevenView::setupKnob (Knob& knob, const juce::String& parameterId, const juce::String& name)
{
    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.getParameters(), parameterId, knob.slider);
    setupLabel (knob.label, name);
    knob.slider.setLookAndFeel (&knobLook);
    addAndMakeVisible (knob.slider);
}

void LuckySevenView::setupRangeLabels (Knob& knob, const juce::String& minText, const juce::String& maxText)
{
    const auto style = [this] (juce::Label& label, const juce::String& text, juce::Justification justification)
    {
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (justification);
        label.setFont (lucky::theme::labelFont (10.0f));
        label.setColour (juce::Label::textColourId, lucky::theme::textDim.withAlpha (0.8f));
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    };

    style (knob.minLabel, minText, juce::Justification::centredRight);
    style (knob.maxLabel, maxText, juce::Justification::centredLeft);
}

bool LuckySevenView::showsMissingProgram() const
{
    return ! items.empty() && (selectedItem() == nullptr || audioProcessor.isSelectedIrMissing());
}

void LuckySevenView::updateProgramTooltip()
{
    programButton.setTooltip (showsMissingProgram() ? juce::String::fromUTF8 ("Add its folder from \xc2\xb7\xc2\xb7\xc2\xb7 \xe2\x86\x92 IR folders")
                              : listTab.getToggleState() ? "Back to the sound map" : "Show the program list");
}

void LuckySevenView::setView (lucky::BrowserPanel::View view)
{
    browser.setView (view);
    mapTab.setToggleState (view == lucky::BrowserPanel::View::map, juce::dontSendNotification);
    listTab.setToggleState (view == lucky::BrowserPanel::View::list, juce::dontSendNotification);
    updateProgramTooltip();
    audioProcessor.getParameters().state.setProperty (LuckySevenProcessor::viewProperty,
                                                      lucky::BrowserPanel::viewToString (view), nullptr);
}

bool LuckySevenView::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() != juce::KeyPress::tabKey)
        return false;

    setView (listTab.getToggleState() ? lucky::BrowserPanel::View::map : lucky::BrowserPanel::View::list);
    return true;
}

void LuckySevenView::showOutputMode (int mode)
{
    if (mode == outputMode)
        return;

    outputMode = mode;
    for (size_t i = 0; i < modeButtons.size(); ++i)
        modeButtons[i].setToggleState (static_cast<int> (i) == mode, juce::dontSendNotification);

    mix.attachment.reset();

    if (mode == 2)
    {
        mix.slider.setRange (0.0, 100.0);
        mix.slider.setValue (100.0, juce::dontSendNotification);
        mix.slider.textFromValueFunction = [] (double) { return juce::String ("100%"); };
    }
    else
    {
        const auto& parameterId = mode == 1 ? LuckySevenProcessor::blendId : LuckySevenProcessor::mixId;
        mix.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            audioProcessor.getParameters(), parameterId, mix.slider);

        if (mode == 1)
            mix.slider.textFromValueFunction = [] (double db)
            {
                return db <= LuckySevenProcessor::blendSilentDb ? juce::String ("-INF dB") : juce::String (db, 1) + " dB";
            };
        else
            mix.slider.textFromValueFunction = [] (double percent) { return juce::String (juce::roundToInt (percent)) + "%"; };
    }

    mix.slider.setEnabled (mode != 2);
    mix.slider.setTooltip (mode == 2 ? "Send mode: 100% reverb, set the level with the return fader" : juce::String());
    mix.slider.repaint();
}

void LuckySevenView::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &audioProcessor.getCatalogue().getDownloader())
    {
        browser.setDownloadStatus (audioProcessor.getCatalogue().getDownloader().getStatus());
        return;
    }

    requestRefresh();
}

void LuckySevenView::requestRefresh()
{
    if (juce::Time::getMillisecondCounter() - lastRefreshMs >= refreshIntervalMs)
        refreshItems();
    else
        itemsDirty = true;
}

void LuckySevenView::refreshItems()
{
    itemsDirty = false;
    lastRefreshMs = juce::Time::getMillisecondCounter();
    auto& catalogue = audioProcessor.getCatalogue();
    items.clear();
    for (auto& entry : catalogue.getEntries())
    {
        const auto profile = catalogue.getProfile (entry.id());
        const auto favourite = catalogue.isFavourite (entry.id());
        items.push_back ({ std::move (entry), profile, favourite });
    }

    browser.setFolder (catalogue.getRoot());
    browser.setDownloadStatus (catalogue.getDownloader().getStatus());
    browser.setItems (items);
    shownSelection = audioProcessor.getSelectedIrId();
    browser.setSelectedId (shownSelection);
    applyAccent();
    repaint();
}

const lucky::BrowserItem* LuckySevenView::selectedItem() const
{
    for (const auto& item : items)
        if (item.entry.id() == shownSelection)
            return &item;
    return nullptr;
}

void LuckySevenView::applyAccent()
{
    const auto* item = selectedItem();
    favouriteButton.setToggleState (item != nullptr && item->favourite, juce::dontSendNotification);
    favouriteButton.setTooltip (item != nullptr && item->favourite ? "Remove from favourites" : "Add to favourites");
    accent = item != nullptr ? lucky::theme::categoryColour (item->entry.categoryIndex) : lucky::theme::accent;

    for (auto* component : std::initializer_list<juce::Component*> { &predelay.slider, &decay.slider, &lowCut.slider, &damping.slider,
                                                                     &width.slider, &mix.slider, &mapTab, &listTab })
    {
        component->setColour (juce::Slider::rotarySliderFillColourId, accent);
        component->repaint();
    }

    for (auto& button : modeButtons)
    {
        button.setColour (juce::Slider::rotarySliderFillColourId, accent);
        button.repaint();
    }

    favouriteButton.setColour (juce::Slider::rotarySliderFillColourId, accent);
    for (auto& button : slotButtons)
    {
        button.setColour (juce::Slider::rotarySliderFillColourId, accent);
        button.repaint();
    }
    favouriteButton.repaint();
}

void LuckySevenView::stepProgram (int delta)
{
    if (items.empty())
        return;

    auto ordered = items;
    std::sort (ordered.begin(), ordered.end(), lucky::alphabeticalOrder);

    const auto current = std::find_if (ordered.begin(), ordered.end(), [this] (const auto& item) { return item.entry.id() == shownSelection; });
    const auto index = current == ordered.end() ? 0 : static_cast<int> (std::distance (ordered.begin(), current));
    const auto count = static_cast<int> (ordered.size());
    audioProcessor.selectIr (ordered[static_cast<size_t> ((index + delta + count) % count)].entry.id());
}

void LuckySevenView::timerCallback()
{
    if (itemsDirty && juce::Time::getMillisecondCounter() - lastRefreshMs >= refreshIntervalMs)
        refreshItems();

    if (! initialFocusGiven && isShowing())
    {
        initialFocusGiven = true;
        browser.focusCurrentView();
    }

    browser.setDecayRatio (static_cast<float> (decay.slider.getValue() / 100.0));
    showAppliedValue (decay.slider, audioProcessor.getAppliedDecayPercent());
    showAppliedValue (damping.slider, audioProcessor.getAppliedDampingHz());

    if (const auto original = audioProcessor.getOriginalT60(); ! juce::approximatelyEqual (original, shownOriginalT60))
    {
        shownOriginalT60 = original;
        decay.slider.repaint();
    }

    for (size_t k = 0; k < slotButtons.size(); ++k)
        if (slotButtons[k].getToggleState() != (static_cast<int> (k) == audioProcessor.getActiveSlot()))
            slotButtons[k].setToggleState (static_cast<int> (k) == audioProcessor.getActiveSlot(), juce::dontSendNotification);

    if (const auto missing = showsMissingProgram(); missing != shownMissing)
    {
        shownMissing = missing;
        updateProgramTooltip();
        repaint (getLocalBounds().removeFromTop (topBarHeight));
    }

    if (const auto selected = audioProcessor.getSelectedIrId(); selected != shownSelection)
    {
        shownSelection = selected;
        browser.setSelectedId (selected);
        applyAccent();
        repaint (getLocalBounds().removeFromTop (topBarHeight));
    }
}

void LuckySevenView::showMenu()
{
    auto& catalogue = audioProcessor.getCatalogue();
    const auto root = catalogue.getRoot();

    juce::PopupMenu folders;
    folders.addItem ("Add a folder...", [this] { chooseFolder(); });
    folders.addItem ("Rescan all folders", [&catalogue] { catalogue.rescan(); });
    folders.addSeparator();

    juce::PopupMenu mainFolder;
    mainFolder.addItem ("Show in Finder", root.exists(), false, [root] { root.revealToUser(); });
    folders.addSubMenu (root.getFullPathName() + " (main)", mainFolder);

    for (const auto& extra : catalogue.getExtraRoots())
    {
        juce::PopupMenu actions;
        actions.addItem ("Show in Finder", extra.exists(), false, [extra] { extra.revealToUser(); });
        actions.addItem ("Remove from Lucky Seven", [&catalogue, extra] { catalogue.removeRoot (extra); });
        folders.addSubMenu (extra.getFullPathName() + (extra.isDirectory() ? juce::String() : " (missing)"), actions);
    }

    juce::PopupMenu menu;
    menu.addSectionHeader (juce::String ("Lucky Seven v") + JucePlugin_VersionString);
    menu.addSubMenu ("IR folders", folders);
    menu.addItem ("Download Bricasti IRs (" + juce::String (lucky::IrDownloader::bricastiArchiveMegabytes) + " MB)",
                  ! catalogue.getDownloader().isBusy(), false, [&catalogue] { catalogue.downloadBricastiIrs(); });
    menu.addSeparator();
    if (addWindowSizeMenu != nullptr)
        addWindowSizeMenu (menu);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuButton));
}

void LuckySevenView::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Add an IR folder", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   juce::String(), true, true);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fileChooser)
                          {
                              const auto folder = fileChooser.getResult();
                              if (folder == juce::File())
                                  return;

                              audioProcessor.getCatalogue().addRoot (folder);
                              audioProcessor.selectIr (audioProcessor.getSelectedIrId());
                          });
}

void LuckySevenView::paint (juce::Graphics& g)
{
    using namespace lucky;
    g.fillAll (theme::background);

    auto topBar = getLocalBounds().removeFromTop (topBarHeight);
    g.setColour (theme::topBar);
    g.fillRect (topBar);

    auto logo = topBar.removeFromLeft (logoWidth).reduced (16, 0).toFloat();
    segment::paint (g, logo.removeFromLeft (26.0f).withSizeKeepingCentre (26.0f, 26.0f), segment::top | segment::topRight | segment::bottomRight, accent);
    g.setColour (theme::text);
    g.setFont (theme::labelFont (15.0f).withStyle ("Bold"));
    g.drawText ("LUCKY SEVEN", logo.withTrimmedLeft (10.0f), juce::Justification::centredLeft);

    g.setColour (theme::background);
    for (const auto x : { logoWidth, getWidth() - iconWidth - tabWidth * 2 - 1, getWidth() - iconWidth })
        g.fillRect (x, 0, 1, topBarHeight);

    const auto pill = previousButton.getBounds().getUnion (nextButton.getBounds()).toFloat();
    g.setColour (theme::background);
    g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);

    if (showsMissingProgram())
    {
        g.setColour (theme::textDim);
        g.setFont (theme::labelFont (13.0f));
        g.drawText ("Missing: " + programNameFromId (shownSelection), pill.withTrimmedLeft (46.0f).withTrimmedRight (62.0f), juce::Justification::centredLeft);
    }
    else if (const auto* item = selectedItem())
    {
        const auto textArea = pill.withTrimmedLeft (32.0f).withTrimmedRight (62.0f);
        g.setColour (accent);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ textArea.getX() + 4.0f, textArea.getCentreY() }));
        g.setColour (theme::textDim);
        g.setFont (theme::labelFont (10.0f));
        const auto category = item->entry.category.toUpperCase();
        const auto categoryWidth = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), category) + 10.0f;
        g.drawText (category, textArea.withTrimmedLeft (14.0f).withWidth (categoryWidth), juce::Justification::centredLeft);
        g.setColour (theme::text);
        g.setFont (theme::labelFont (13.0f));
        g.drawText (item->entry.name, textArea.withTrimmedLeft (14.0f + categoryWidth), juce::Justification::centredLeft);
    }

    auto stripBounds = getLocalBounds().removeFromBottom (stripHeight);
    g.setColour (theme::strip);
    g.fillRect (stripBounds);
    g.setColour (theme::outline);
    g.fillRect (stripBounds.removeFromTop (1));
}

void LuckySevenView::resized()
{
    auto bounds = getLocalBounds();

    auto topBar = bounds.removeFromTop (topBarHeight);
    logoButton.setBounds (topBar.removeFromLeft (logoWidth));
    topBar.removeFromLeft (1);
    menuButton.setBounds (topBar.removeFromRight (iconWidth));
    listTab.setBounds (topBar.removeFromRight (tabWidth));
    mapTab.setBounds (topBar.removeFromRight (tabWidth));
    topBar.removeFromRight (1);

    auto pill = topBar.withSizeKeepingCentre (pillWidth, 30);
    pill.setX (topBar.getX() + 16);
    previousButton.setBounds (pill.removeFromLeft (30));
    nextButton.setBounds (pill.removeFromRight (30));
    favouriteButton.setBounds (pill.removeFromRight (28));
    programButton.setBounds (pill);

    auto slotArea = juce::Rectangle<int> (previousButton.getX() + pillWidth, 0, mapTab.getX() - (previousButton.getX() + pillWidth), topBarHeight)
                        .withSizeKeepingCentre (64, 24);
    for (auto& button : slotButtons)
        button.setBounds (slotArea.removeFromLeft (32));

    auto strip = bounds.removeFromBottom (stripHeight).reduced (24, 12);
    const auto knobSlot = strip.getWidth() / 6;
    for (auto* knob : { &predelay, &decay, &width, &lowCut, &damping, &mix })
    {
        auto slot = strip.removeFromLeft (knobSlot);
        knob->label.setBounds (slot.removeFromTop (18));
        const auto knobBounds = slot.withSizeKeepingCentre (knobSize, knobSize);
        knob->slider.setBounds (knobBounds);

        if (knob == &mix)
        {
            auto modeRow = knob->label.getBounds().withSizeKeepingCentre (150, 18);
            for (auto& button : modeButtons)
                button.setBounds (modeRow.removeFromLeft (50));
        }

        const auto rangeRow = juce::Rectangle<int> (knobBounds.getX() - 44, knobBounds.getBottom() - 12, knobBounds.getWidth() + 88, 14);
        knob->minLabel.setBounds (rangeRow.withWidth (50));
        knob->maxLabel.setBounds (rangeRow.withTrimmedLeft (rangeRow.getWidth() - 50));
    }

    browser.setBounds (bounds);
}

LuckySevenEditor::LuckySevenEditor (LuckySevenProcessor& p)
    : ScaledEditor (p, LuckySevenView::baseWidth, LuckySevenView::baseHeight), view (p)
{
    view.addWindowSizeMenu = [this] (juce::PopupMenu& menu) { ScaledEditor::addWindowSizeMenu (menu); };
    setView (view);
}
