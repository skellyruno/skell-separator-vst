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
        for(juce::Component* c:std::array<juce::Component*,5>{&play,&stop,&loop,&ab,&seek})addAndMakeVisible(*c);
        for(auto* stem:{&ambienceControl,&voiceControl,&reverbControl})addAndMakeVisible(*stem);
        render.primary=true;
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
        target.setLookAndFeel(nullptr); seek.setLookAndFeel(nullptr);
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
        back.setBounds(top.removeFromRight(px(92)));
        auto actions=l.actions;
        button(actions,browse,98);button(actions,target,172);button(actions,render,104);
        button(actions,save,104);button(actions,cancel,84);
        drag.setBounds(actions.removeFromRight(px(124)));
        auto transport=l.transport;
        button(transport,play,72);button(transport,stop,64);button(transport,loop,64);
        button(transport,ab,112);seek.setBounds(transport.reduced(px(4),0));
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
        auto title=l.top.withTrimmedLeft(px(212)).withTrimmedRight(px(104));
        g.setColour(Theme::text);g.setFont(Theme::display(static_cast<float>(px(16))));
        g.drawText("AUDIO WORKSPACE",title,juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(.08f));
        g.drawHorizontalLine(l.top.getBottom()+px(5),static_cast<float>(l.top.getX()),static_cast<float>(l.top.getRight()));
        g.setColour(Theme::text);g.setFont(Theme::mono(static_cast<float>(px(13))));
        auto info=l.info;
        if(fileMode){
            auto railLabel=info.removeFromRight(l.rail.getWidth());
            g.setColour(Theme::accent.withAlpha(.9f));g.setFont(Theme::mono(static_cast<float>(px(12))));
            g.drawText("STEM CONTROLS  /  LINKED",railLabel,juce::Justification::centredLeft);
            info.removeFromRight(px(10));
        }
        g.setColour(Theme::text);g.setFont(Theme::mono(static_cast<float>(px(13))));
        juce::String label;
        if (!fileMode) label="LIVE MONITOR  /  latency-aligned input and output";
        else if (source==juce::File{}) label="DROP AUDIO HERE  /  or Browse";
        else if (renderBusy()) label="Rendering "+source.getFileName()+"  "+juce::String(job->progress.load()*100.0f,0)+"%";
        else if (exportBusy()) label="Saving WAV  "+juce::String(exportJob->progress.load()*100.0f,0)+"%";
        else if (job && job->error.isNotEmpty()) label=job->error;
        else if (viewReady) {
            label=viewStale?"CHANGES DETECTED  /  Render again":("READY  /  "+source.getFileName());
            if(!viewStale&&exportJob&&exportJob->done.load(std::memory_order_acquire))
                label=exportJob->error.isEmpty()?("Saved: "+exportJob->output.getFileName()):exportJob->error;
            if(!viewStale&&!viewPreview)label+="  /  audition requires an active supported host rate";
            else if(auditionWorker&&auditionWorker->failed.load(std::memory_order_acquire))label+="  /  audition decode failed";
            else if(processor.fileAudition.isPlaying())label+="  /  audition via DAW output";
        }
        else label=source.getFileName()+"  /  render using current controls";
        g.drawFittedText(label,info,juce::Justification::centredLeft,1,.85f);
        if(fileMode){
            g.setColour(Theme::textDim);g.setFont(Theme::mono(static_cast<float>(px(11))));
            g.drawFittedText("Render to apply changes  /  S & M affect Mix",l.hint,
                juce::Justification::centredLeft,1);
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
    void filesDropped(const juce::StringArray& names,int,int) override
    { if(isInterestedInFileDrag(names)) setSource(juce::File(names[0])); }
private:
    SkellSeparatorAudioProcessor& processor; EditHistory& history;
    std::function<void()> onClose;
    class DragButton final : public WorkspaceButton {
    public:
        DragButton() : WorkspaceButton("Drag WAV") {}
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
        save{"Save WAV"}, cancel{"Cancel"}, back{"Back"};
    DragButton drag;
    WorkspaceButton play{"Play"},stop{"Stop"},loop{"Loop"},ab{"Processed"};
    juce::Slider seek;
    std::unique_ptr<FileAuditionWorker> auditionWorker;
    juce::ComboBox target;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<WorkspaceRender> job;
    std::unique_ptr<WorkspaceExport> exportJob;
    juce::File source;
    bool fileMode=false;
    int px(int size) const noexcept {return juce::jmax(1,juce::roundToInt(size*getWidth()/Theme::designW));}
    struct Layout {juce::Rectangle<int> top,info,waves,rail,hint,transport,actions;};
    Layout layout() const
    {
        Layout l;auto r=getLocalBounds().reduced(px(16));
        l.top=r.removeFromTop(px(36));r.removeFromTop(px(9));
        l.info=r.removeFromTop(px(26));r.removeFromTop(px(4));
        l.actions=r.removeFromBottom(px(34));r.removeFromBottom(px(5));
        l.transport=r.removeFromBottom(px(34));r.removeFromBottom(px(5));
        l.hint=r.removeFromBottom(px(18));r.removeFromBottom(px(3));
        if(fileMode){l.rail=r.removeFromRight(px(264));r.removeFromRight(px(12));}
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
        fileMode=v; processor.waveformMonitor.enable(isVisible()&&!v); live.clear();
        for(auto* stem:{&ambienceControl,&voiceControl,&reverbControl})stem->setVisible(v);
        if(!v)processor.fileAudition.pause();
        for(juce::Component* c:std::array<juce::Component*,5>{&play,&stop,&loop,&ab,&seek})c->setVisible(v);
        for(auto* c:{static_cast<juce::Component*>(&browse),static_cast<juce::Component*>(&target),
                    static_cast<juce::Component*>(&render),static_cast<juce::Component*>(&save),
                    static_cast<juce::Component*>(&cancel),static_cast<juce::Component*>(&drag)})
            c->setVisible(v);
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
        }
        browse.setEnabled(!working); target.setEnabled(!working);
        render.setEnabled(fileMode&&!working&&source.existsAsFile()); cancel.setEnabled(working);
        save.setEnabled(fileMode&&!working&&viewReady&&!viewStale);
        drag.setEnabled(fileMode&&!working&&viewReady&&!viewStale);
        const bool previewReady=fileMode&&viewPreview;
        if(!previewReady||processor.fileAudition.rate()!=processor.auditionHostRate.load(std::memory_order_acquire))
            processor.fileAudition.pause();
        play.setEnabled(previewReady); stop.setEnabled(previewReady); loop.setEnabled(previewReady);
        ab.setEnabled(previewReady); seek.setEnabled(previewReady);
        play.setButtonText(processor.fileAudition.isPlaying()?"Pause":"Play");
        ab.setButtonText(ab.getToggleState()?"Processed":"Original");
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
        g.setColour(juce::Colours::white.withAlpha(.075f));g.drawRoundedRectangle(panel.reduced(.5f),px(7),1.f);
        auto label=r.removeFromTop(px(24));g.setColour(out?Theme::accent:Theme::textDim);
        g.setFont(Theme::mono(static_cast<float>(px(12))));
        g.drawText(name,label.reduced(px(10),0),juce::Justification::centredLeft);
        auto plot=r.reduced(px(10),px(6)).toFloat(); const float mid=plot.getCentreY(),amp=plot.getHeight()*0.46f/scale;
        for(int i=1;i<8;++i){
            const float x=plot.getX()+plot.getWidth()*i/8.0f;
            g.setColour(juce::Colours::white.withAlpha(i%2==0?.065f:.027f));g.drawVerticalLine(juce::roundToInt(x),plot.getY(),plot.getBottom());
        }
        g.setColour(Theme::textDim.withAlpha(0.25f));g.drawHorizontalLine(juce::roundToInt(mid),plot.getX(),plot.getRight());
        g.setColour(out?Theme::accent.withAlpha(.86f):juce::Colour(0xff9fa5ac));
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
        if(fileMode&&!viewReady){
            g.setColour(Theme::textDim.withAlpha(.8f));g.setFont(Theme::mono(static_cast<float>(px(13))));
            g.drawText(source==juce::File{}?"No audio loaded":"Render to update waveform",plot.toNearestInt(),juce::Justification::centred);
        }
        if(fileMode&&viewReady){
            g.setColour(Theme::textDim);g.setFont(Theme::mono(static_cast<float>(px(11))));
            g.drawText(juce::String(static_cast<double>(job->lengthFrames)/job->sampleRate,2)+" s",label.reduced(8,0),juce::Justification::centredRight);
            const auto length=processor.fileAudition.duration();
            if(length>0){
                const float x=plot.getX()+plot.getWidth()*static_cast<float>(static_cast<double>(processor.fileAudition.currentPosition())/static_cast<double>(length));
                g.setColour(Theme::accent.withAlpha(.8f));g.drawVerticalLine(juce::roundToInt(x),plot.getY(),plot.getBottom());
            }
        }
    }
};
