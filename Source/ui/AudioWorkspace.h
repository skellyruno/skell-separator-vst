#pragma once
#include "WorkspaceRender.h"
#include "WorkspaceExport.h"
#include "FileAuditionWorker.h"
#include "Theme.h"
#include <deque>

// Optional panel. All data comes from real processor samples or completed file jobs.
class AudioWorkspace final : public juce::Component, public juce::FileDragAndDropTarget,
                             private juce::Timer
{
public:
    AudioWorkspace(SkellSeparatorAudioProcessor& p, EditHistory& h, std::function<void()> close)
        : processor(p),history(h),onClose(std::move(close))
    {
        for(juce::Component* b:std::array<juce::Component*,8>{&monitor,&file,&browse,&render,&save,&cancel,&drag,&back})
            addAndMakeVisible(*b);
        addAndMakeVisible(target);
        for(juce::Component* c:std::array<juce::Component*,5>{&play,&stop,&loop,&ab,&seek})addAndMakeVisible(*c);
        for(juce::TextButton* b:std::array<juce::TextButton*,12>{&monitor,&file,&browse,&render,&save,&cancel,&drag,&back,&play,&stop,&loop,&ab}){
            b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff27272c));
            b->setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff3a4053));
            b->setColour(juce::TextButton::textColourOffId,Theme::text);
            b->setColour(juce::TextButton::textColourOnId,juce::Colours::white);
        }
        target.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff27272c));
        target.setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff494950));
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
        target.addItem("Voice",3); target.addItem("Reverb",4); target.setSelectedId(1);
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
    bool renderFileForScreenshot(const juce::File& input) {
        setFileMode(true); setSource(input); target.setSelectedId(3); startRender();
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
    ~AudioWorkspace() override
    {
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
        auto area=getLocalBounds().reduced(16);
        auto top=area.removeFromTop(34);
        monitor.setBounds(top.removeFromLeft(92)); file.setBounds(top.removeFromLeft(92));
        back.setBounds(top.removeFromRight(82));
        area.removeFromTop(8);
        auto bottom=area.removeFromBottom(35);
        browse.setBounds(bottom.removeFromLeft(88)); bottom.removeFromLeft(6);
        target.setBounds(bottom.removeFromLeft(154)); bottom.removeFromLeft(6);
        render.setBounds(bottom.removeFromLeft(90)); bottom.removeFromLeft(6);
        save.setBounds(bottom.removeFromLeft(90)); bottom.removeFromLeft(6);
        cancel.setBounds(bottom.removeFromLeft(74));
        drag.setBounds(bottom.removeFromRight(105));
        area.removeFromBottom(5);
        auto transport=area.removeFromBottom(35);
        play.setBounds(transport.removeFromLeft(64)); transport.removeFromLeft(6);
        stop.setBounds(transport.removeFromLeft(64)); transport.removeFromLeft(6);
        loop.setBounds(transport.removeFromLeft(64)); transport.removeFromLeft(6);
        ab.setBounds(transport.removeFromLeft(110)); transport.removeFromLeft(8);
        seek.setBounds(transport);
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(Theme::background);
        auto area=getLocalBounds().reduced(16);
        auto title=area.removeFromTop(34);
        g.setColour(Theme::textDim); g.setFont(Theme::mono(13.0f));
        g.drawText("AUDIO WORKSPACE",title.withTrimmedLeft(190).withTrimmedRight(90),juce::Justification::centred);
        area.removeFromTop(11); area.removeFromBottom(fileMode?84:0);
        g.setColour(Theme::text); g.setFont(Theme::mono(13.0f));
        auto info=area.removeFromTop(30);
        juce::String label;
        if (!fileMode) label="LIVE MONITOR  /  latency-aligned stereo envelope";
        else if (source==juce::File{}) label="Drop a mono/stereo audio file here, or choose Browse.";
        else if (renderBusy()) label="Rendering "+source.getFileName()+"  "+juce::String(job->progress.load()*100.0f,0)+"%";
        else if (exportBusy()) label="Saving WAV  "+juce::String(exportJob->progress.load()*100.0f,0)+"%";
        else if (job && job->error.isNotEmpty()) label=job->error;
        else if (viewReady) {
            label=viewStale?"Settings or source changed — render again":("Preview ready: "+source.getFileName());
            if(exportJob&&exportJob->done.load(std::memory_order_acquire))
                label=exportJob->error.isEmpty()?("Saved: "+exportJob->output.getFileName()):exportJob->error;
            if(!viewStale&&!viewPreview)label+="  /  audition requires an active supported host rate";
            else if(auditionWorker&&auditionWorker->failed.load(std::memory_order_acquire))label+="  /  audition decode failed";
            else if(processor.fileAudition.isPlaying())label+="  /  audition via DAW output";
        }
        else label=source.getFileName()+"  /  render using current controls";
        g.drawFittedText(label,info,juce::Justification::centredLeft,2);
        const auto first=area.removeFromTop(area.getHeight()/2);
        float scale=1.0f;
        if (!fileMode) for (const auto& b:live)
            scale=std::max({scale,std::abs(b.inputMin),std::abs(b.inputMax),std::abs(b.outputMin),std::abs(b.outputMax)});
        else if (viewReady) scale=fileScale;
        drawWave(g,first,"INPUT",false,scale);
        drawWave(g,area,"PROCESSED",true,scale);
    }
    bool isInterestedInFileDrag(const juce::StringArray& names) override { return fileMode&&!busy()&&names.size()==1; }
    void filesDropped(const juce::StringArray& names,int,int) override
    { if(isInterestedInFileDrag(names)) setSource(juce::File(names[0])); }
private:
    SkellSeparatorAudioProcessor& processor; EditHistory& history;
    std::function<void()> onClose;
    class DragButton final : public juce::TextButton {
    public:
        DragButton() : juce::TextButton("Drag WAV") {}
        std::function<void()> onDrag;
        void mouseDown(const juce::MouseEvent& e) override { started=false; juce::TextButton::mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!started && isEnabled() && e.getDistanceFromDragStart()>=5) {
                started=true; if(onDrag)onDrag();
            }
        }
    private: bool started=false;
    };
    juce::TextButton monitor{"Monitor"}, file{"File"}, browse{"Browse"}, render{"Render"},
        save{"Save WAV"}, cancel{"Cancel"}, back{"Back"};
    DragButton drag;
    juce::TextButton play{"Play"},stop{"Stop"},loop{"Loop"},ab{"Processed"};
    juce::Slider seek;
    std::unique_ptr<FileAuditionWorker> auditionWorker;
    juce::ComboBox target;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<WorkspaceRender> job;
    std::unique_ptr<WorkspaceExport> exportJob;
    juce::File source;
    bool fileMode=false;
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
        if(!v)processor.fileAudition.pause();
        for(juce::Component* c:std::array<juce::Component*,5>{&play,&stop,&loop,&ab,&seek})c->setVisible(v);
        for(auto* c:{static_cast<juce::Component*>(&browse),static_cast<juce::Component*>(&target),
                    static_cast<juce::Component*>(&render),static_cast<juce::Component*>(&save),
                    static_cast<juce::Component*>(&cancel),static_cast<juce::Component*>(&drag)})
            c->setVisible(v);
        monitor.setToggleState(!v,juce::dontSendNotification); file.setToggleState(v,juce::dontSendNotification);
        repaint();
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
        if(fileMode)refreshFileView();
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
        r.reduce(0,3); g.setColour(juce::Colour(0xff111216));g.fillRoundedRectangle(r.toFloat(),6.0f);
        auto label=r.removeFromTop(20); g.setColour(Theme::textDim);g.setFont(Theme::mono(11.0f));
        g.drawText(name,label.reduced(8,0),juce::Justification::centredLeft);
        auto plot=r.reduced(8,5).toFloat(); const float mid=plot.getCentreY(),amp=plot.getHeight()*0.47f/scale;
        g.setColour(Theme::textDim.withAlpha(0.25f));g.drawHorizontalLine(juce::roundToInt(mid),plot.getX(),plot.getRight());
        g.setColour(out?juce::Colour(0xff52b3c1):juce::Colour(0xff9698a0));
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
        if(fileMode&&viewReady){
            g.setColour(Theme::textDim);g.setFont(Theme::mono(11.0f));
            g.drawText(juce::String(static_cast<double>(job->lengthFrames)/job->sampleRate,2)+" s",label.reduced(8,0),juce::Justification::centredRight);
            const auto length=processor.fileAudition.duration();
            if(length>0){
                const float x=plot.getX()+plot.getWidth()*static_cast<float>(static_cast<double>(processor.fileAudition.currentPosition())/static_cast<double>(length));
                g.setColour(juce::Colours::white.withAlpha(.65f));g.drawVerticalLine(juce::roundToInt(x),plot.getY(),plot.getBottom());
            }
        }
    }
};
