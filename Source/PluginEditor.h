#pragma once

#include "PluginProcessor.h"
#include "ui/BrowserPanel.h"
#include "ui/HeartButton.h"
#include "ui/KnobLookAndFeel.h"
#include "ui/Theme.h"

/** The whole plugin interface, laid out at a fixed 900 x 600; LuckyReverbEditor scales it to the window size. */
class LuckyReverbView final : public juce::Component,
                             private juce::ChangeListener,
                             private juce::Timer
{
public:
    static constexpr int baseWidth = 900;
    static constexpr int baseHeight = 600;

    explicit LuckyReverbView (LuckyReverbProcessor&);
    ~LuckyReverbView() override;

    /** Adds the Window size submenu to the ••• menu; set by the editor. */
    std::function<void (juce::PopupMenu&)> addWindowSizeMenu;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Tab switches between the sound map and the program list. */
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::Label label, minLabel, maxLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refreshItems();
    void requestRefresh();
    void chooseFolder();
    void showMenu();
    void stepProgram (int delta);
    void setView (lucky::BrowserPanel::View view);
    void showOutputMode (int mode);
    void applyAccent();
    void setupLabel (juce::Label& label, const juce::String& text);
    void setupKnob (Knob& knob, const juce::String& parameterId, const juce::String& name);
    void setupRangeLabels (Knob& knob, const juce::String& minText, const juce::String& maxText);
    const lucky::BrowserItem* selectedItem() const;
    bool showsMissingProgram() const;
    void updateProgramTooltip();

    LuckyReverbProcessor& audioProcessor;
    juce::SharedResourcePointer<lucky::LuckyLookAndFeel> lookAndFeel;
    lucky::KnobLookAndFeel knobLook;
    juce::TooltipWindow tooltips { this, 400 };
    lucky::BrowserPanel browser;
    juce::TextButton mapTab { "MAP" }, listTab { "LIST" };
    juce::TextButton previousButton { juce::String::fromUTF8 ("\xe2\x80\xb9") }, nextButton { juce::String::fromUTF8 ("\xe2\x80\xba") };
    juce::TextButton programButton, logoButton;
    lucky::HeartButton favouriteButton;
    juce::DrawableButton menuButton { "Menu", juce::DrawableButton::ImageFitted };
    Knob predelay, decay, lowCut, damping, width, mix;
    std::array<juce::TextButton, 3> modeButtons;
    std::array<juce::TextButton, 2> slotButtons;
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    int outputMode = -1;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<lucky::BrowserItem> items;
    juce::String shownSelection;
    float shownOriginalT60 = -1.0f;
    bool initialFocusGiven = false;
    bool shownMissing = false;
    bool itemsDirty = false;
    juce::uint32 lastRefreshMs = 0;
    juce::Colour accent { lucky::theme::accent };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LuckyReverbView)
};

/** Resizable host window: keeps a 3:2 aspect ratio and scales LuckyReverbView to fit, remembering the size globally. */
class LuckyReverbEditor final : public lucky::ScaledEditor
{
public:
    explicit LuckyReverbEditor (LuckyReverbProcessor&);

private:
    LuckyReverbView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LuckyReverbEditor)
};
