#pragma once
#include "Theme.h"
#include "TickKnob.h"
#include "StemMeter.h"
#include "RoundIconButton.h"
#include "../PluginProcessor.h"
#include "EditHistory.h"
#include <memory>

class StemColumn final : public juce::Component
{
public:
    StemColumn(SkellSeparatorAudioProcessor&, EditHistory&, int stemIndex,
               juce::String title, const juce::String& stemId, float defaultDb, bool compact = false);
    ~StemColumn() override { if (dragging && gainAttachment) gainAttachment->endGesture(); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh(bool active, bool bypassed);
    void setCircular(bool circular) { gain.setCircular(circular); }
    void setWorkspaceTarget(bool v) { if(workspaceTarget!=v){workspaceTarget=v;repaint();} }
    // Native UI qualification exercises the same callbacks as normal edits.
    juce::Slider& gainForQualification() noexcept { return gain; }
    juce::Button& soloForQualification() noexcept { return solo; }
    juce::Button& muteForQualification() noexcept { return mute; }
private:
    SkellSeparatorAudioProcessor& processor;
    int stem;
    bool compactLayout;
    bool workspaceTarget=false;
    bool panelAudible = true, panelActive = false, panelSolo = false, panelBypassed = false;
    juce::String heading;
    TickKnob gain;
    RoundIconButton solo { RoundIconButton::Kind::solo };
    RoundIconButton mute { RoundIconButton::Kind::mute };
    StemMeter meter;
    bool dragging = false;
    float dragBefore = 0.0f, dragAfter = 0.0f;
    std::uint64_t dragRevision = 0;
    std::unique_ptr<juce::ParameterAttachment> gainAttachment, soloAttachment, muteAttachment;
};
