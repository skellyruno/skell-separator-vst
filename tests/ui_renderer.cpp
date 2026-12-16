// Captures the *actual* JUCE processor/editor using SkellCore's shared
// screenshot harness. No fake design components or manually drawn mockups.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <SkellCore/HeadlessUIRenderer.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdio>

static void setParameter(juce::AudioProcessorValueTreeState& state,
                         const juce::String& name, float value) {
    if (auto* p = state.getParameter(name)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(value));
        p->endChangeGesture();
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    auto output = juce::File::getCurrentWorkingDirectory().getChildFile(
        argc >= 3 && juce::String(argv[1]) == "--output"
            ? juce::String::fromUTF8(argv[2]) : "ui-screenshots");
    // Original procedural fixture only. It is rendered by the actual file worker.
    const auto fixture=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("separator-ui-"+juce::Uuid().toString()+".wav");
    struct RemoveFixture { juce::File file; ~RemoveFixture(){ file.deleteFile(); } } removeFixture{fixture};
    {
        juce::AudioBuffer<float> signal(2,48000*3);
        for(int i=0;i<signal.getNumSamples();++i){
            const double t=static_cast<double>(i)/48000.0;
            const double env=std::pow(std::max(0.0,std::sin(2.0*3.14159265358979*1.25*t)),1.5);
            for(int ch=0;ch<2;++ch)signal.setSample(ch,i,static_cast<float>(0.21*env*std::sin(2.0*3.14159265358979*220.0*t)+0.08*std::sin(2.0*3.14159265358979*(ch==0?143.0:167.0)*t)));
        }
        juce::WavAudioFormat fmt;std::unique_ptr<juce::OutputStream> stream=fixture.createOutputStream();
        auto writer=fmt.createWriterFor(stream,juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(2).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if(!writer||!writer->writeFromAudioSampleBuffer(signal,0,signal.getNumSamples())||!writer->flush())return 1;
    }
    SkellSeparatorAudioProcessor processor;
    processor.prepareToPlay(48000., 256);
    int failures = 0;
    {
        SkellSeparatorAudioProcessorEditor editor(processor);
        skellcore::ui::headless::Options options;
        options.project = "Skell Separator actual JUCE PluginEditor 1.13";
        options.minimumColours = 12;
        options.scenes = {
            {"compact-classical", 785, 448, 0, 0, false},
            {"compact-bypass", 785, 448, 0, 1, false},
            {"compact-voice-solo", 785, 448, 0, 2, false},
            {"compact-neural", 785, 448, 0, 3, false},
            {"standard-classical", 1047, 597, 0, 0, false},
            {"large-classical", 1571, 896, 0, 0, false},
            {"compact-guided-tour", 785, 448, 0, 4, false},
            {"large-guided-tour", 1571, 896, 0, 4, false},
            {"standard-active", 1047, 597, 0, 5, false},
            {"standard-workspace-monitor", 1047, 597, 0, 6, false},
            {"compact-workspace-monitor", 785, 448, 0, 6, false},
            {"compact-workspace-file", 785, 448, 0, 7, false},
            {"standard-workspace-rendered", 1047, 597, 0, 8, false},
            {"compact-workspace-rendered", 785, 448, 0, 8, false},
            {"large-workspace-rendered", 1571, 896, 0, 8, false},
            {"standard-workspace-mix-adjusted", 1047, 597, 0, 9, false},
            {"compact-workspace-stale", 785, 448, 0, 10, false}
        };
        options.configure = [&](const skellcore::ui::headless::Scene& scene) {
            editor.dismissTourForScreenshot();
            processor.usePreset(0);
            setParameter(processor.apvts, "bypass", scene.mode == 1 ? 1.0f : 0.0f);
            setParameter(processor.apvts, "voiceSolo", scene.mode == 2 ? 1.0f : 0.0f);
            setParameter(processor.apvts, "engineMode", scene.mode == 3 ? 1.0f : 0.0f);
            if (scene.mode == 6 || scene.mode == 7) editor.showWorkspaceForScreenshot(scene.mode == 7);
            if(scene.mode==8){
                if(!editor.renderWorkspaceForScreenshot(fixture)||!editor.validateWorkspaceCacheForScreenshot()||!editor.validateWorkspaceControlsForScreenshot()){
                    std::fprintf(stderr,"Workspace fixture render, parameter/undo, or static waveform cache failed\n");++failures;
                }else std::printf("Static waveform cache and linked stem gain/undo/stale-render checks passed\n");
            }
            if(scene.mode==9){
                setParameter(processor.apvts,"ambienceGain",-12.0f);
                setParameter(processor.apvts,"voiceGain",3.0f);
                setParameter(processor.apvts,"reverbGain",-6.0f);
                setParameter(processor.apvts,"reverbMute",1.0f);
                if(!editor.renderWorkspaceForScreenshot(fixture,1)||!editor.validateWorkspaceCacheForScreenshot()){
                    std::fprintf(stderr,"Adjusted Mix workspace render failed\n");++failures;
                }
            }
            if(scene.mode==10){
                if(!editor.renderWorkspaceForScreenshot(fixture,3))++failures;
                setParameter(processor.apvts,"voiceGain",-9.0f);
                editor.refreshWorkspaceForScreenshot();
            }
            if (scene.mode == 5 || scene.mode == 6) {
                juce::AudioBuffer<float> samples(2,256);
                juce::MidiBuffer midi;
                for(int block=0;block<80;++block) {
                    for(int ch=0;ch<2;++ch) for(int i=0;i<256;++i)
                        samples.setSample(ch,i,0.25f*std::sin(0.057595865f*static_cast<float>(block*256+i)));
                    processor.processBlock(samples,midi);
                    editor.refreshForScreenshot();
                }
                editor.refreshWorkspaceForScreenshot();
            }
            // Update the actual editor state synchronously on the JUCE GUI
            // thread. Modal message-pumping APIs are unavailable to plugins.
            editor.refreshForScreenshot();
            if (scene.mode == 4 && !editor.replayTourForScreenshot()) {
                std::fprintf(stderr, "Separator tour failed to show in actual editor\\n");
                ++failures;
            }
        };
        options.inspect = [&] {
            juce::StringArray errors;
            const auto box = editor.getLocalBounds();
            int headers = 0, stemColumns = 0;
            for (int i = 0; i < editor.getNumChildComponents(); ++i) {
                auto* child = editor.getChildComponent(i);
                headers += dynamic_cast<HeaderBar*>(child) != nullptr;
                stemColumns += dynamic_cast<StemColumn*>(child) != nullptr;
                // JUCE itself adds a resize-corner child for setResizable(true,true).
                if (child->isVisible() && !box.contains(child->getBounds()))
                    errors.add("child outside editor canvas");
                if (child->getWidth() <= 0 || child->getHeight() <= 0)
                    errors.add("zero-sized UI child");
            }
            if(!editor.validateWorkspaceLayoutForScreenshot())errors.add("workspace children overlap or exceed bounds");
            if (headers != 1 || stemColumns != 3)
                errors.add("expected one real header and exactly three real stem panels");
            return errors;
        };
        options.mustDiffer = {
            {"compact-classical", "compact-bypass"},
            {"compact-classical", "compact-voice-solo"},
            {"compact-classical", "compact-neural"},
            {"compact-classical", "compact-guided-tour"},
            {"large-classical", "large-guided-tour"},
            {"standard-classical", "standard-active"},
            {"standard-classical", "standard-workspace-monitor"},
            {"compact-classical", "compact-workspace-file"},
            {"compact-workspace-file", "compact-workspace-rendered"},
            {"standard-workspace-rendered", "standard-workspace-mix-adjusted"},
            {"compact-workspace-rendered", "compact-workspace-stale"}
        };
        const auto result = skellcore::ui::headless::render(editor, output, options);
        for (const auto& error : result.errors) {
            std::fprintf(stderr, "Skell Separator UI: %s\n", error.toRawUTF8());
            ++failures;
        }
        if (result.captured != static_cast<int>(options.scenes.size()))
            ++failures;
        std::printf("Skell Separator actual-editor screenshots: %d, failures: %d\n",
                    result.captured, failures);
    }
    processor.releaseResources();
    return failures == 0 ? 0 : 1;
}
