#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "ui/LookAndFeel.h"
#include "ui/StemColumn.h"
#include "ui/HeaderBar.h"
#include "ui/AudioWorkspace.h"
#include <SkellCore/GuidedTour.h>

class SkellSeparatorAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                 private juce::Timer
{
public:
    explicit SkellSeparatorAudioProcessorEditor(SkellSeparatorAudioProcessor&);
    ~SkellSeparatorAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    // Reuse the actual editor timer update during headless screenshot tests.
    // No fake controls, message-loop blocking, or DSP processing required.
    void refreshForScreenshot() { timerCallback(); }
    void dismissTourForScreenshot() { guidedTour.dismiss(); if(workspace) workspace->setVisible(false); }
    void showWorkspaceForScreenshot(bool fileView) { showWorkspace(); workspace->selectViewForScreenshot(fileView); }
    void refreshWorkspaceForScreenshot() { if(workspace) workspace->refreshForScreenshot(); }
    bool renderWorkspaceForScreenshot(const juce::File& input,int targetId=3) { showWorkspace(); return workspace->renderFileForScreenshot(input,targetId); }
    bool validateWorkspaceCacheForScreenshot() { return workspace&&workspace->validateFileWaveCacheForScreenshot(); }
    bool validateWorkspaceControlsForScreenshot() { return workspace&&workspace->validateStemControlsForScreenshot(); }
    bool validateWorkspaceLayoutForScreenshot() const { return !workspace||!workspace->isVisible()||workspace->validateLayoutForScreenshot(); }
    bool replayTourForScreenshot() { showGuidedTour(false); return guidedTour.isShowing(); }
private:
    void timerCallback() override;
    void showMenu();
    void showWorkspace();
    void showGuidedTour(bool firstRun);
    void chooseQuality(int index);
    void applyScale(int percent);
    SkellSeparatorAudioProcessor& processor;
    SeparatorLookAndFeel style;
    juce::ComponentBoundsConstrainer constrainer;
    EditHistory history;
    HeaderBar header;
    StemColumn ambience, voice, reverb;
    std::unique_ptr<AudioWorkspace> workspace;
    float visualActivity = 0.0f;
    juce::uint32 lastBlockSeen = 0;
    int ticksWithoutAudio = 100;
    skellcore::ui::GuidedTourController guidedTour{*this,"skell-separator-vst",1};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkellSeparatorAudioProcessorEditor)
};
