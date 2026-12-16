#pragma once
#include "WorkspaceRender.h"
#include "WorkspaceExport.h"
#include "FileAuditionWorker.h"
#include "Theme.h"
#include "StemColumn.h"
#include "WorkspaceStyle.h"
#include <deque>

// Optional panel. All data comes from real processor samples or completed file jobs.
class AudioWorkspace final : public juce::Component, public juce::FileDragAndDropTarget,
                             private juce::Timer
{
public:
    AudioWorkspace(SkellSeparatorAudioProcessor& p, EditHistory& h, std::function<void()> close)
        : processor(p),history(h),onClose(std::move(close)),
          ambienceControl(p,h,0,"Ambience","ambience",0.0f,true),
          voiceControl(p,h,1,"Voice","voice",0.0f,true),
          reverbControl(p,h,2,"Voice Reverb","reverb",0.0f,true)
    {
        for(juce::Component* b:std::array<juce::Component*,8>{&monitor,&file,&browse,&render,&save,&cancel,&drag,&back})
            addAndMakeVisible(*b);
        addAndMakeVisible(target);
        addAndMakeVisible(outputLabel);
        outputLabel.setLookAndFeel(&workspaceStyle);
        outputLabel.setText("OUTPUT",juce::dontSendNotification);
        outputLabel.setJustificationType(juce::Justification::centredLeft);
        outputLabel.setColour(juce::Label::textColourId,Theme::text);
        for(juce::Component* c:std::array<juce::Component*,5>{&play,&stop,&loop,&ab,&seek})addAndMakeVisible(*c);
        for(auto* stem:{&ambienceControl,&voiceControl,&reverbControl})addAndMakeVisible(*stem);
        render.primary=true;
        back.setTooltip("Return to the main separation mixer");
        ab.setTooltip("A/B comparison: audition original or processed audio");
        target.setTitle("Render output target");
        target.setLookAndFeel(&workspaceStyle);
        seek.setLookAndFeel(&workspaceStyle);
        target.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff1e2124));
        target.setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff3a4140));
        target.setColour(juce::ComboBox::textColourId,Theme::text);
        target.setColour(juce::ComboBox::arrowColourId,Theme::accent);
        seek.setColour(juce::Slider::trackColourId,Theme::accent);
        seek.setColour(juce::Slider::thumbColourId,Theme::accent);
        seek.setColour(juce::Slider::backgroundColourId,juce::Colour(0xff313639));
        target.setTooltip("Choose the current mix or one isolated stem");
        seek.setSliderStyle(juce::Slider::LinearHorizontal);
        seek.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
        seek.setRange(0.0,1.0,0.0001);
        seek.setTooltip("Seek in the original and processed file together");
        loop.setClickingTogglesState(true); ab.setClickingTogglesState(true);
        ab.setToggleState(true,juce::dontSendNotification);
        play.setTooltip("Audition through the DAW audio engine. Never plays into offline bounces.");
        play.onClick=[this]{
            if(processor.fileAudition.isPlaying()){processor.fileAudition.pause();return;}
            if(!prepareAudition())return;
            if(processor.fileAudition.currentPosition()>=processor.fileAudition.duration())processor.fileAudition.seek(0);
            processor.fileAudition.play();
        };
        stop.onClick=[this]{processor.fileAudition.pause();processor.fileAudition.seek(0);};
        loop.onClick=[this]{processor.fileAudition.setLoop(loop.getToggleState());};
        ab.onClick=[this]{processor.fileAudition.setProcessed(ab.getToggleState());};
        seek.onValueChange=[this]{if(prepareAudition())processor.fileAudition.seek(static_cast<std::int64_t>(seek.getValue()*static_cast<double>(processor.fileAudition.duration())));};
        target.addItem("Mix",1); target.addItem("Ambience",2);
        target.addItem("Voice",3); target.addItem("Voice Reverb",4); target.setSelectedId(1);
        monitor.onClick=[this]{setFileMode(false);};
        file.onClick=[this]{setFileMode(true);};
        browse.onClick=[this]{chooseInput();};
        render.onClick=[this]{startRender();};
        save.onClick=[this]{chooseOutput();};
        cancel.onClick=[this]{
            if(renderBusy())job->signalThreadShouldExit();
            if(exportBusy())exportJob->signalThreadShouldExit();
        };
        drag.setTooltip("Drag the rendered WAV into the DAW. Dragged files are retained locally.");
        drag.onDrag=[this]{
            if(!ready()||stale()||busy())return;
            juce::File path=job->output;
            if(exportJob&&exportJob->done.load(std::memory_order_acquire)&&
               exportJob->error.isEmpty()&&exportJob->output.existsAsFile())path=exportJob->output;
            else job->retainForDAW();
            juce::DragAndDropContainer::performExternalDragDropOfFiles(
                juce::StringArray{path.getFullPathName()},false,&drag);
        };
        back.onClick=[this]{onClose();};
        setFileMode(false);
        startTimerHz(20);
    }
    void selectViewForScreenshot(bool useFile) { setFileMode(useFile); timerCallback(); }
    void refreshForScreenshot() { timerCallback(); }
    bool renderFileForScreenshot(const juce::File& input,int targetId=3) {
        setFileMode(true); setSource(input); target.setSelectedId(targetId); startRender();
        if(!job||!job->waitForThreadToExit(15000))return false;
        timerCallback(); return ready();
    }
    bool validateFileWaveCacheForScreenshot()
    {
        if(!fileMode||!viewReady)return false;
        fileWaveValid.fill(false);
        const auto before=filePathBuilds;
        const auto first=createComponentSnapshot(getLocalBounds(),true,1.0f);
        if(!first.isValid()||filePathBuilds!=before+2)return false;
        const auto warm=filePathBuilds;
        const auto second=createComponentSnapshot(getLocalBounds(),true,1.0f);
        return second.isValid()&&filePathBuilds==warm;
    }
    bool validateStemControlsForScreenshot()
    {
        if(!fileMode||!viewReady||viewStale)return false;
        // All three controls write the same APVTS parameters and history used
        // on the main screen; a change invalidates the previous render.
        const std::array<StemColumn*,3> controls{&ambienceControl,&voiceControl,&reverbControl};
        const std::array<const char*,3> ids{"ambienceGain","voiceGain","reverbGain"};
        const std::array<const char*,3> soloIds{"ambienceSolo","voiceSolo","reverbSolo"};
        const std::array<const char*,3> muteIds{"ambienceMute","voiceMute","reverbMute"};
        for(std::size_t i=0;i<controls.size();++i){
            auto& gain=controls[i]->gainForQualification();
            if(gain.getTextFromValue(0.0)!="0.0 dB"||gain.getTextFromValue(-40.0)!="-inf dB"||
               gain.getValueFromText("-inf dB")!=-40.0)return false;
            auto* param=processor.apvts.getParameter(ids[i]);
            const auto previous=param->getValue();
            gain.setValue(-7.5,juce::sendNotificationSync);
            timerCallback();
            if(std::abs(param->convertFrom0to1(param->getValue())+7.5f)>0.001f||!viewStale||save.isEnabled()||drag.isEnabled())return false;
            history.undo();timerCallback();
            if(std::abs(param->getValue()-previous)>1e-6f||viewStale)return false;
            history.redo();timerCallback();if(!viewStale)return false;
            history.undo();timerCallback();if(viewStale)return false;
            const std::array<juce::Button*,2> buttons{&controls[i]->soloForQualification(),&controls[i]->muteForQualification()};
            const std::array<const char*,2> buttonIds{soloIds[i],muteIds[i]};
            for(std::size_t j=0;j<buttons.size();++j){
                auto* toggle=processor.apvts.getParameter(buttonIds[j]);const auto prior=toggle->getValue();
                buttons[j]->setToggleState(prior<0.5f,juce::sendNotificationSync);
                timerCallback();
                if(toggle->getValue()==prior||!viewStale||save.isEnabled()||drag.isEnabled())return false;
                history.undo();timerCallback();
                if(toggle->getValue()!=prior||viewStale)return false;
            }
        }
        return true;
    }
    bool validateLayoutForScreenshot() const
    {
        std::vector<const juce::Component*> visible;
        for(auto* c:getChildren())if(c->isVisible())visible.push_back(c);
        for(std::size_t i=0;i<visible.size();++i){
            const auto b=visible[i]->getBounds();
            if(b.isEmpty()||!getLocalBounds().contains(b))return false;
            for(std::size_t j=i+1;j<visible.size();++j)if(b.intersects(visible[j]->getBounds()))return false;
        }
        return !fileMode||(ambienceControl.isVisible()&&voiceControl.isVisible()&&reverbControl.isVisible());
    }
    ~AudioWorkspace() override
    {
        target.setLookAndFeel(nullptr); seek.setLookAndFeel(nullptr); outputLabel.setLookAndFeel(nullptr);
        stopTimer(); processor.waveformMonitor.enable(false);
        closeAudition(); chooser.reset(); exportJob.reset(); job.reset();
    }
    void visibilityChanged() override
    {
        processor.waveformMonitor.enable(isVisible()&&!fileMode);
        if(!isVisible())processor.fileAudition.pause();
        live.clear();
    }
    void resized() override
    {
        const auto l=layout();
        auto top=l.top;
        const auto button=[this](juce::Rectangle<int>& row,juce::Component& c,int width){
            c.setBounds(row.removeFromLeft(px(width))); row.removeFromLeft(px(6));
        };
        button(top,monitor,96);button(top,file,96);
        back.setBounds(top.removeFromRight(px(128)));
        auto actions=l.actions;
        // Group import / rendering and export, with meaningful separation.
        auto exports=actions.removeFromRight(px(288));
        save.setBounds(exports.removeFromLeft(px(132)));exports.removeFromLeft(px(8));
        drag.setBounds(exports);
        actions.removeFromRight(px(16));
        button(actions,browse,114);
        auto renderGroup=actions.removeFromRight(px(238));
        render.setBounds(renderGroup.removeFromLeft(px(134)));renderGroup.removeFromLeft(px(8));
        cancel.setBounds(renderGroup);
        actions.removeFromRight(px(8));
        outputLabel.setBounds(actions.removeFromLeft(px(82)));
        outputLabel.setFont(Theme::mono(juce::jmax(11.f,static_cast<float>(px(13)))));
        target.setBounds(actions);
        auto transport=l.transport;
        button(transport,play,78);button(transport,stop,72);button(transport,loop,76);
        button(transport,ab,146);
        transport.removeFromRight(px(160));seek.setBounds(transport.reduced(px(5),0));
        if(fileMode&&!l.rail.isEmpty()){
            auto rail=l.rail;
            const int gap=px(7);
            const int height=juce::jmax(1,(rail.getHeight()-2*gap)/3);
            ambienceControl.setBounds(rail.removeFromTop(height));rail.removeFromTop(gap);
            voiceControl.setBounds(rail.removeFromTop(height));rail.removeFromTop(gap);
            reverbControl.setBounds(rail);
        }
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(Theme::background);
        const auto l=layout();
        auto title=l.top.reduced(px(212),0);
        g.setColour(Theme::text);g.setFont(Theme::display(static_cast<float>(px(18))));
        g.drawText("AUDIO WORKSPACE",title,juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(.08f));
        g.drawHorizontalLine(l.top.getBottom()+px(5),static_cast<float>(l.top.getX()),static_cast<float>(l.top.getRight()));
        g.setColour(Theme::text);g.setFont(Theme::mono(static_cast<float>(px(13))));
        auto info=l.info;
        if(fileMode){
            auto railLabel=info.removeFromRight(l.rail.getWidth());
            g.setColour(Theme::text);g.setFont(Theme::display(juce::jmax(11.f,static_cast<float>(px(14)))));
            g.drawText("LINKED STEM CONTROLS",railLabel,juce::Justification::centredLeft);
            info.removeFromRight(px(10));
        }
        const auto font=Theme::mono(juce::jmax(11.f,static_cast<float>(px(14))));
        g.setFont(font);
        juce::String status,detail;
        bool attention=false,success=false;
        float progress=-1.f;
        if(!fileMode){
            status="MONITOR"; detail=live.empty()?"Waiting for incoming audio":"Latency-aligned input and output";
            success=!live.empty();
        }else if(source==juce::File{}){
            status="NO FILE";detail="Import a mono or stereo recording";
        }else if(renderBusy()||exportBusy()){
            status=renderBusy()?"RENDERING":"SAVING";
            progress=juce::jlimit(0.f,1.f,renderBusy()?job->progress.load():exportJob->progress.load());
            detail=source.getFileName()+"  /  "+juce::String(progress*100.f,0)+"%";
        }else if(job&&job->error.isNotEmpty()){
            status="RENDER FAILED";detail=job->error;attention=true;
        }else if(viewReady&&viewStale){
            status="RENDER NEEDED";detail=source.getFileName();attention=true;
        }else if(viewReady){
            status="READY";success=true;detail=source.getFileName();
            if(exportJob&&exportJob->done.load(std::memory_order_acquire)){
                if(exportJob->error.isEmpty()){status="SAVED";detail=exportJob->output.getFileName();}
                else {status="SAVE FAILED";detail=exportJob->error;attention=true;success=false;}
            }
            if(!viewPreview)detail+="  /  Host audio required";
            else if(auditionWorker&&auditionWorker->failed.load(std::memory_order_acquire)){status="PREVIEW FAILED";attention=true;success=false;}
            else if(processor.fileAudition.isPlaying())status="PLAYING";
        }else {status="RENDER NEEDED";detail=source.getFileName();attention=true;}
        const auto chip=info.removeFromLeft(px(150)).reduced(0,px(2)).toFloat();
        const auto ink=attention?Theme::text:success?Theme::accent:Theme::textDim;
        g.setColour(ink.withAlpha(.09f));g.fillRoundedRectangle(chip,px(5));
        g.setColour(ink.withAlpha(.38f));g.drawRoundedRectangle(chip.reduced(.5f),px(5),1.f);
        g.setColour(ink);g.setFont(Theme::display(juce::jmax(10.5f,static_cast<float>(px(12)))));
        g.drawFittedText(status,chip.toNearestInt().reduced(4,0),juce::Justification::centred,1,.85f);
        info.removeFromLeft(px(9));
        g.setColour(Theme::text);g.setFont(font);
        g.drawFittedText(detail,info,juce::Justification::centredLeft,1,.9f);
        if(progress>=0.f){
            const auto bar=info.toFloat().withTop(static_cast<float>(info.getBottom()-px(2)));
            g.setColour(Theme::accent.withAlpha(.2f));g.fillRect(bar);
            g.setColour(Theme::accent);g.fillRect(bar.withWidth(bar.getWidth()*progress));
        }
        if(fileMode){
            g.setColour(Theme::textDim);g.setFont(Theme::mono(juce::jmax(11.f,static_cast<float>(px(13)))));
            const auto hint=viewStale&&viewReady?"Settings changed - render again before audition or export"
                :target.getSelectedId()==1?"Mix output: Solo and Mute included":"Isolated output: Solo and Mute apply to Mix only";
            auto h=l.hint;
            auto targetLabel=h.removeFromRight(px(270));
            g.drawFittedText(hint,h,juce::Justification::centredLeft,1,.85f);
            if(viewReady&&!viewStale)
                g.drawText(juce::String(job->sampleRate/1000.0,1)+" kHz  /  "+clockText(static_cast<double>(job->lengthFrames)/job->sampleRate),
                           targetLabel,juce::Justification::centredRight);
            const auto elapsed=processor.fileAudition.rate()>0?static_cast<double>(processor.fileAudition.currentPosition())/processor.fileAudition.rate():0.;
            const auto duration=viewReady?static_cast<double>(job->lengthFrames)/job->sampleRate:0.;
            g.setColour(viewReady&&!viewStale?Theme::text:Theme::textDim);
            g.drawText(viewReady?clockText(elapsed)+" / "+clockText(duration):"--:-- / --:--",
                l.transport.withTrimmedLeft(l.transport.getWidth()-px(154)),juce::Justification::centredRight);
        }
        auto area=l.waves;
        const auto first=area.removeFromTop(area.getHeight()/2);
        float scale=1.0f;
        if (!fileMode) for (const auto& b:live)
            scale=std::max({scale,std::abs(b.inputMin),std::abs(b.inputMax),std::abs(b.outputMin),std::abs(b.outputMax)});
        else if (viewReady) scale=fileScale;
        drawWave(g,first,"ORIGINAL INPUT",false,scale);
        drawWave(g,area,"PROCESSED OUTPUT",true,scale);
    }
    bool isInterestedInFileDrag(const juce::StringArray& names) override { return fileMode&&!busy()&&names.size()==1; }
    void fileDragEnter(const juce::StringArray& names,int,int) override
    { dropHover=isInterestedInFileDrag(names); repaint(); }
    void fileDragExit(const juce::StringArray&) override {dropHover=false;repaint();}
    void filesDropped(const juce::StringArray& names,int,int) override
    { dropHover=false;if(isInterestedInFileDrag(names)) setSource(juce::File(names[0]));repaint(); }
private:
    SkellSeparatorAudioProcessor& processor; EditHistory& history;
    std::function<void()> onClose;
    class DragButton final : public WorkspaceButton {
    public:
        DragButton() : WorkspaceButton("Drag to DAW") {}
        std::function<void()> onDrag;
        void mouseDown(const juce::MouseEvent& e) override { started=false; juce::TextButton::mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!started && isEnabled() && e.getDistanceFromDragStart()>=5) {
                started=true; if(onDrag)onDrag();
            }
        }
    private: bool started=false;
    };
    WorkspaceStyle workspaceStyle;
    StemColumn ambienceControl,voiceControl,reverbControl;
    WorkspaceButton monitor{"Monitor"}, file{"File"}, browse{"Browse"}, render{"Render"},
        save{"Save WAV"}, cancel{"Cancel"}, back{"Back to mixer"};
    DragButton drag;
    WorkspaceButton play{"Play"},stop{"Stop"},loop{"Loop"},ab{"A/B: Processed"};
    juce::Slider seek;
    std::unique_ptr<FileAuditionWorker> auditionWorker;
    juce::ComboBox target;
    juce::Label outputLabel;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<WorkspaceRender> job;
    std::unique_ptr<WorkspaceExport> exportJob;
    juce::File source;
    bool fileMode=false,dropHover=false;
    static juce::String clockText(double seconds)
    {
        const int s=static_cast<int>(std::max(0.,seconds));
        return juce::String(s/60).paddedLeft('0',2)+":"+juce::String(s%60).paddedLeft('0',2);
    }
    int px(int size) const noexcept {return juce::jmax(1,juce::roundToInt(size*getWidth()/Theme::designW));}
    struct Layout {juce::Rectangle<int> top,info,waves,rail,hint,transport,actions;};
    Layout layout() const
    {
        Layout l;auto r=getLocalBounds().reduced(px(16));
        l.top=r.removeFromTop(px(36));r.removeFromTop(px(9));
        l.info=r.removeFromTop(px(28));r.removeFromTop(px(4));
        l.actions=r.removeFromBottom(px(38));r.removeFromBottom(px(5));
        l.transport=r.removeFromBottom(px(36));r.removeFromBottom(px(4));
        l.hint=r.removeFromBottom(px(19));r.removeFromBottom(px(3));
        if(fileMode){l.rail=r.removeFromRight(px(286));r.removeFromRight(px(12));}
        else {l.rail={};r=getLocalBounds().reduced(px(16));r.removeFromTop(px(75));}
        l.waves=r;
        return l;
    }
    // Message-thread view cache. Completed render envelopes are immutable;
    // drawing must not repeatedly stat audio files or rebuild static paths.
    bool viewReady=false,viewStale=true,viewPreview=false;
    float fileScale=1.0f;
    std::array<juce::Path,2> fileWavePaths;
    std::array<juce::Rectangle<float>,2> fileWavePlots{};
    std::array<bool,2> fileWaveValid{};
    std::uint64_t filePathBuilds=0;
    std::deque<WaveformMonitor::Envelope> live;
    void invalidateFileView() noexcept
    {
        viewReady=false; viewStale=true; viewPreview=false;
        fileScale=1.0f; fileWaveValid.fill(false);
    }
    void refreshFileView()
    {
        const bool nowReady=ready();
        if(nowReady&&!viewReady){
            fileScale=1.0f;
            for(std::size_t i=0;i<job->original.size();++i)
                fileScale=std::max({fileScale,std::abs(job->original[i].lo),std::abs(job->original[i].hi),
                    std::abs(job->processed[i].lo),std::abs(job->processed[i].hi)});
            fileWaveValid.fill(false);
        }
        viewReady=nowReady;
        viewStale=!viewReady||stale();
        viewPreview=viewReady&&!viewStale&&hasPreviewRate();
    }
    bool renderBusy() const { return job&&!job->done.load(std::memory_order_acquire); }
    bool exportBusy() const { return exportJob&&!exportJob->done.load(std::memory_order_acquire); }
    bool busy() const { return renderBusy()||exportBusy(); }
    bool ready() const { return job&&job->done.load(std::memory_order_acquire)&&job->error.isEmpty()&&job->output.existsAsFile(); }
    bool stale() const
    {
        if(!job||job->input!=source||job->stem!=target.getSelectedId()-1||
           !job->done.load(std::memory_order_acquire)||job->input.getSize()!=job->sourceBytes||
           job->input.getLastModificationTime()!=job->sourceModified) return true;
        for(const auto& c:job->snapshot)
            if(auto* p=processor.apvts.getParameter(c.id); !p||std::abs(p->getValue()-c.before)>1.0e-6f) return true;
        return false;
    }
    void setFileMode(bool v)
    {
        fileMode=v;dropHover=false;processor.waveformMonitor.enable(isVisible()&&!v); live.clear();
        for(auto* stem:{&ambienceControl,&voiceControl,&reverbControl})stem->setVisible(v);
        if(!v)processor.fileAudition.pause();
        for(juce::Component* c:std::array<juce::Component*,5>{&play,&stop,&loop,&ab,&seek})c->setVisible(v);
        for(auto* c:{static_cast<juce::Component*>(&browse),static_cast<juce::Component*>(&target),
                    static_cast<juce::Component*>(&render),static_cast<juce::Component*>(&save),
                    static_cast<juce::Component*>(&cancel),static_cast<juce::Component*>(&drag)})
            c->setVisible(v);
        outputLabel.setVisible(v);
        monitor.setToggleState(!v,juce::dontSendNotification); file.setToggleState(v,juce::dontSendNotification);
        resized();repaint();
    }
    bool hasPreviewRate() const
    {
        return PreviewResampler::outputLength(job->lengthFrames,
            static_cast<std::uint32_t>(juce::roundToInt(job->sampleRate)),
            processor.auditionHostRate.load(std::memory_order_acquire))>0;
    }
    bool canPreview() const { return ready()&&!stale()&&hasPreviewRate(); }
    bool prepareAudition()
    {
        if(!canPreview())return false;
        const auto rate=processor.auditionHostRate.load(std::memory_order_acquire);
        if(auditionWorker&&processor.fileAudition.rate()==rate)
            return !auditionWorker->failed.load(std::memory_order_acquire);
        closeAudition();
        processor.fileAudition.configure(PreviewResampler::outputLength(job->lengthFrames,
            static_cast<std::uint32_t>(juce::roundToInt(job->sampleRate)),rate),rate);
        processor.fileAudition.setLoop(loop.getToggleState());
        processor.fileAudition.setProcessed(ab.getToggleState());
        auditionWorker=std::make_unique<FileAuditionWorker>(processor.fileAudition,job->input,job->output);
        if(!auditionWorker->startThread()){auditionWorker.reset();return false;}
        return true;
    }
    void closeAudition()
    {
        processor.fileAudition.pause();
        auditionWorker.reset();
        processor.fileAudition.configure(0,0);
    }
    void setSource(juce::File f) {
        if(!busy()&&f.existsAsFile()){invalidateFileView();closeAudition();exportJob.reset();job.reset();source=std::move(f);repaint();}
    }
    void chooseInput()
    {
        if(busy()||chooser)return;
        chooser=std::make_unique<juce::FileChooser>("Select audio",juce::File{},"*.wav;*.aif;*.aiff;*.flac;*.mp3");
        juce::Component::SafePointer<AudioWorkspace> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& c){
                if(!safe)return;
                const auto f=c.getResult();
                if(f.existsAsFile())safe->setSource(f);
                juce::MessageManager::callAsync([safe]{if(safe)safe->chooser.reset();});
            });
    }
    void startRender()
    {
        if(busy()||chooser||!source.existsAsFile())return;
        invalidateFileView(); closeAudition(); exportJob.reset(); job.reset();
        const auto root=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Skell Audio").getChildFile("Separator").getChildFile("Rendered");
        const auto path=root.getChildFile(juce::Uuid().toString()).getChildFile(
            source.getFileNameWithoutExtension()+"-skell.wav");
        job=std::make_unique<WorkspaceRender>(source,path,history.snapshot(),target.getSelectedId()-1);
        if(!job->startThread()){job->error="Unable to start render worker.";job->done.store(true,std::memory_order_release);}
    }
    void chooseOutput()
    {
        if(busy()||chooser||!ready()||stale())return;
        chooser=std::make_unique<juce::FileChooser>("Save new 32-bit float WAV",
            source.getSiblingFile(source.getFileNameWithoutExtension()+"-skell.wav"),"*.wav");
        juce::Component::SafePointer<AudioWorkspace> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& c){
                if(!safe)return;
                auto dest=c.getResult();
                if(dest!=juce::File{}&&safe->ready()&&!safe->stale()&&!safe->busy()){
                    dest=dest.withFileExtension(".wav");
                    safe->exportJob=std::make_unique<WorkspaceExport>(safe->job->output,dest);
                    if(!safe->exportJob->startThread()){
                        safe->exportJob->error="Unable to start export worker.";
                        safe->exportJob->done.store(true,std::memory_order_release);
                    }
                }
                juce::MessageManager::callAsync([safe]{if(safe)safe->chooser.reset();});
            });
    }
    void timerCallback() override
    {
        if(!isVisible())return;
        if(!fileMode){
            WaveformMonitor::Envelope b; const auto generation=processor.waveformMonitor.generation();
            while(processor.waveformMonitor.pop(b)){
                if(b.generation!=generation)continue;
                if(!live.empty()&&b.sequence!=live.back().sequence+1u)live.clear();
                live.push_back(b); if(live.size()>512)live.pop_front();
            }
        }
        const bool working=busy();
        if(fileMode){
            refreshFileView();
            for(auto* stem:{&ambienceControl,&voiceControl,&reverbControl})stem->setCircular(processor.getKnobCircular());
            ambienceControl.setWorkspaceTarget(target.getSelectedId()==2);
            voiceControl.setWorkspaceTarget(target.getSelectedId()==3);
            reverbControl.setWorkspaceTarget(target.getSelectedId()==4);
        }
        browse.setEnabled(!working); target.setEnabled(!working);
        render.setEnabled(fileMode&&!working&&source.existsAsFile()); cancel.setEnabled(working);
        browse.primary=source==juce::File{}&&!working;
        render.primary=source!=juce::File{}&&(!viewReady||viewStale);
        save.primary=viewReady&&!viewStale;
        save.setEnabled(fileMode&&!working&&viewReady&&!viewStale);
        drag.setEnabled(fileMode&&!working&&viewReady&&!viewStale);
        const bool previewReady=fileMode&&viewPreview;
        if(!previewReady||processor.fileAudition.rate()!=processor.auditionHostRate.load(std::memory_order_acquire))
            processor.fileAudition.pause();
        play.setEnabled(previewReady); stop.setEnabled(previewReady); loop.setEnabled(previewReady);
        ab.setEnabled(previewReady); seek.setEnabled(previewReady);
        play.setButtonText(processor.fileAudition.isPlaying()?"Pause":"Play");
        ab.setButtonText(ab.getToggleState()?"A/B: Processed":"A/B: Original");
        if(!seek.isMouseButtonDown()){
            const auto length=processor.fileAudition.duration();
            seek.setValue(length>0?static_cast<double>(processor.fileAudition.currentPosition())/static_cast<double>(length):0.0,juce::dontSendNotification);
        }
        repaint();
    }
    void drawWave(juce::Graphics& g,juce::Rectangle<int> r,const juce::String& name,bool out,float scale)
    {
        r.reduce(0,px(3));
        const auto panel=r.toFloat();
        g.setColour(juce::Colour(0xff101215));g.fillRoundedRectangle(panel,px(7));
        g.setColour((dropHover?Theme::accent:juce::Colours::white).withAlpha(dropHover?.65f:.12f));
        g.drawRoundedRectangle(panel.reduced(.5f),px(7),1.f);
        auto label=r.removeFromTop(px(25));
        const bool previous=out&&fileMode&&viewReady&&viewStale;
        g.setColour(out&&!previous?Theme::accent:Theme::text);
        g.setFont(Theme::display(juce::jmax(11.f,static_cast<float>(px(13)))));
        auto heading=label.reduced(px(10),0);
        if(fileMode&&viewReady&&!viewStale&&viewPreview&&ab.getToggleState()==out){
            auto marker=heading.removeFromRight(px(120)).reduced(0,px(3)).toFloat();
            g.setColour(Theme::accent.withAlpha(.10f));g.fillRoundedRectangle(marker,px(4));
            g.setColour(Theme::accent);g.setFont(Theme::mono(juce::jmax(10.f,static_cast<float>(px(11)))));
            g.drawText("A/B SELECTED",marker.toNearestInt(),juce::Justification::centred);
            heading.removeFromRight(px(6));
        }
        g.setColour(out&&!previous?Theme::accent:Theme::text);
        g.setFont(Theme::display(juce::jmax(11.f,static_cast<float>(px(13)))));
        g.drawText(previous?"PREVIOUS RENDER":name,heading,juce::Justification::centredLeft);
        auto footer=r.removeFromBottom(px(18));
        auto axis=r.removeFromLeft(px(47));
        auto plot=r.withTrimmedRight(px(12)).reduced(0,px(3)).toFloat();
        const float mid=plot.getCentreY(),amp=plot.getHeight()*0.43f/scale;
        const bool hasData=fileMode?viewReady:!live.empty();
        if(hasData){
            g.setFont(Theme::mono(juce::jmax(10.5f,static_cast<float>(px(12)))));
            for(int sign:{1,0,-1}){
                const float y=mid-sign*scale*amp;
                const auto val=sign==0?juce::String("0"):juce::String(sign*scale,scale>=10.f?0:1);
                g.setColour(Theme::text.withAlpha(.85f));g.drawText(val,axis.getX(),juce::roundToInt(y)-px(8),axis.getWidth()-px(6),px(16),juce::Justification::centredRight);
                g.setColour(juce::Colours::white.withAlpha(sign==0?.15f:.045f));
                g.drawHorizontalLine(juce::roundToInt(y),plot.getX(),plot.getRight());
            }
            for(int i=0;i<=4;++i){
                const float x=plot.getX()+plot.getWidth()*i/4.f;
                g.setColour(juce::Colours::white.withAlpha(.085f));g.drawVerticalLine(juce::roundToInt(x),plot.getY(),plot.getBottom());
                if(out){
                    const auto rate=processor.auditionHostRate.load(std::memory_order_relaxed);
                    const double duration=fileMode?static_cast<double>(job->lengthFrames)/job->sampleRate
                        :rate>0?512.*WaveformMonitor::bucketSamples/rate:0.;
                    if(duration>0.){
                        const double secs=i==4&&!fileMode?0.:fileMode?duration*i/4.:-duration*(4-i)/4.;
                        const auto text=juce::String(secs,duration<10.?2:0)+"s";
                        const int width=px(58);
                        const int left=i==0?juce::roundToInt(x):i==4?juce::roundToInt(x)-width:juce::roundToInt(x)-width/2;
                        g.setColour(Theme::text.withAlpha(.85f));
                        g.drawText(text,left,footer.getY(),width,footer.getHeight(),
                                   i==0?juce::Justification::centredLeft:i==4?juce::Justification::centredRight:juce::Justification::centred);
                    }
                }
            }
            if(!out){
                g.setColour(Theme::text.withAlpha(.80f));
                g.drawText("Linear amplitude / shared time scale",footer.reduced(px(12),0),juce::Justification::centredRight);
            }
        }
        if(!fileMode&&!live.empty()&&live.size()<512){
            const float missing=plot.getWidth()*static_cast<float>(512-live.size())/511.f;
            auto waiting=plot.withWidth(missing);
            g.setColour(juce::Colours::black.withAlpha(.22f));g.fillRect(waiting);
            if(!out&&waiting.getWidth()>px(128)){
                g.setColour(Theme::textDim);g.setFont(Theme::mono(juce::jmax(10.f,static_cast<float>(px(12)))));
                const auto note=waiting.withSizeKeepingCentre(static_cast<float>(px(145)),static_cast<float>(px(20)));
                g.setColour(juce::Colour(0xff101215));g.fillRoundedRectangle(note,px(4));
                g.setColour(Theme::textDim);g.drawText("Collecting history",note.toNearestInt(),juce::Justification::centred);
            }
        }
        g.setColour(out?Theme::accent.withAlpha(previous?.30f:.86f):juce::Colour(0xffaeb4bc));
        const int count=fileMode?(viewReady?WorkspaceRender::bins:0):static_cast<int>(live.size());
        auto point=[&](int i,bool high){
            float lo,hi;
            if(fileMode){const auto ix=static_cast<std::size_t>(i);const auto& b=out?job->processed[ix]:job->original[ix];lo=b.lo;hi=b.hi;}
            else {const auto& b=live[static_cast<size_t>(i)];lo=out?b.outputMin:b.inputMin;hi=out?b.outputMax:b.inputMax;}
            const float x=plot.getX()+plot.getWidth()*static_cast<float>(i+(fileMode?0:512-count))/511.0f;
            return juce::Point<float>{x,mid-(high?hi:lo)*amp};
        };
        if(count>1){
            auto makePath=[&](juce::Path& wave){
                wave.clear(); wave.startNewSubPath(point(0,true));
                for(int i=1;i<count;++i)wave.lineTo(point(i,true));
                for(int i=count-1;i>=0;--i)wave.lineTo(point(i,false));
                wave.closeSubPath();
            };
            if(fileMode){
                const std::size_t ix=out?1u:0u;
                if(!fileWaveValid[ix]||fileWavePlots[ix]!=plot){
                    makePath(fileWavePaths[ix]); fileWavePlots[ix]=plot; fileWaveValid[ix]=true; ++filePathBuilds;
                }
                g.fillPath(fileWavePaths[ix]);
            }else{juce::Path wave;makePath(wave);g.fillPath(wave);}
        }
        if(!hasData){
            auto empty=plot.toNearestInt().reduced(px(12),0);
            if(fileMode&&!out&&source==juce::File{}){
                g.setColour(Theme::accent.withAlpha(dropHover?.7f:.26f));
                g.drawRoundedRectangle(empty.toFloat().reduced(px(6)),px(7),1.f);
            }
            g.setColour(Theme::text);g.setFont(Theme::display(juce::jmax(12.f,static_cast<float>(px(16)))));
            g.drawFittedText(!fileMode?"Waiting for audio":source==juce::File{}?(out?"Processed audio appears here":"Drop audio here or Browse"):"Render to view audio",
                empty,juce::Justification::centred,1,.85f);
        }
        if(fileMode&&viewReady){
            const auto length=processor.fileAudition.duration();
            if(length>0&&!viewStale){
                const float x=plot.getX()+plot.getWidth()*static_cast<float>(static_cast<double>(processor.fileAudition.currentPosition())/static_cast<double>(length));
                g.setColour(Theme::accent.withAlpha(.8f));g.drawVerticalLine(juce::roundToInt(x),plot.getY(),plot.getBottom());
            }
        }
    }
};
