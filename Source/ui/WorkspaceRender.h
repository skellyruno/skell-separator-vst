#pragma once
#include "../PluginProcessor.h"
#include "EditHistory.h"
#include <array>
#include <cmath>
#include <limits>
#include <exception>
#include <filesystem>

// Publish a complete file in the destination directory, without overwriting
// an existing file or racing another writer. Unsupported volumes fail closed.
inline bool publishWorkspaceWav(const juce::File& temporary,const juce::File& output)
{
    std::error_code ec;
#if JUCE_WINDOWS
    std::filesystem::create_hard_link(
        std::filesystem::path(temporary.getFullPathName().toWideCharPointer()),
        std::filesystem::path(output.getFullPathName().toWideCharPointer()),ec);
#else
    std::filesystem::create_hard_link(
        std::filesystem::u8path(temporary.getFullPathName().toStdString()),
        std::filesystem::u8path(output.getFullPathName().toStdString()),ec);
#endif
    return !ec;
}

// One independent shipping DSP instance per file job; no host audio mutation.
// Worker owns all decoding, rendering, temporary-file IO and finalization.
class WorkspaceRender final : public juce::Thread
{
public:
    static constexpr int bins=512;
    struct Bin {
        float lo=0, hi=0;
        void add(float v) noexcept { if (std::isfinite(v)) { lo=std::min(lo,v); hi=std::max(hi,v); } }
    };
    WorkspaceRender(juce::File source,juce::File destination,EditHistory::Transaction settings,int target)
        : juce::Thread("Separator file render"), input(std::move(source)), output(std::move(destination)),
          snapshot(std::move(settings)), stem(target) {}
    ~WorkspaceRender() override
    {
        signalThreadShouldExit(); waitForThreadToExit(-1);
        // Only the unique directory this job created may be removed. Dragged
        // audio can be referenced directly by the DAW and is retained.
        if(ownsDirectory&&!retained) { output.deleteFile(); output.getParentDirectory().deleteFile(); }
    }
    void retainForDAW() noexcept { retained=true; }
    const juce::File input,output;
    const EditHistory::Transaction snapshot;
    const int stem; // 0 = current mix, 1..3 = isolated stem at its selected gain
    std::array<Bin,bins> original{}, processed{};
    std::atomic<float> progress{0};
    std::atomic<bool> done{false};
    juce::String error;
    std::int64_t lengthFrames=0;
    double sampleRate=0.0;
    juce::int64 sourceBytes=0;
    juce::Time sourceModified;
    void run() override
    {
        try { render(); }
        catch (const std::exception& e) { error=juce::String(e.what()); }
        catch (...) { error="Unexpected render failure."; }
        done.store(true,std::memory_order_release);
    }
private:
    bool ownsDirectory=false,retained=false;
    void render()
    {
        if (input==output || output.exists()) { error="Cache path already exists."; return; }
        const auto folder=output.getParentDirectory();
        if(folder.exists()||folder.createDirectory().failed())
        {error="Cannot create unique local render directory.";return;}
        ownsDirectory=true;
#if ! JUCE_WINDOWS
        std::error_code permissionsError;
        std::filesystem::permissions(std::filesystem::u8path(folder.getFullPathName().toStdString()),
            std::filesystem::perms::owner_all,std::filesystem::perm_options::replace,permissionsError);
        if(permissionsError){error="Cannot protect the local render directory.";return;}
#endif
        sourceBytes=input.getSize(); sourceModified=input.getLastModificationTime();
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(input));
        if (!reader || reader->numChannels<1 || reader->numChannels>2 || reader->lengthInSamples<=0
            || !std::isfinite(reader->sampleRate) || reader->sampleRate<8000 || reader->sampleRate>192000)
        { error="Unsupported or invalid mono/stereo audio file."; return; }
        const auto length=reader->lengthInSamples;
        const auto rate=reader->sampleRate;
        lengthFrames=length; sampleRate=rate;
        const int channels=static_cast<int>(reader->numChannels);
        // Limit classical RIFF size and processing time without allocating the entire recording.
        if (length>static_cast<juce::int64>(rate*3600.0) || length>4000000000LL/(4*channels))
        { error="File exceeds the one-hour or WAV size limit."; return; }
        auto processor=std::make_unique<SkellSeparatorAudioProcessor>();
        auto layout=processor->getBusesLayout();
        const auto channelSet=channels==1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        layout.inputBuses.set(0,channelSet); layout.outputBuses.set(0,channelSet);
        if (!processor->setBusesLayout(layout)) { error="Unsupported channel layout."; return; }
        for (const auto& c : snapshot)
            if (auto* p=processor->apvts.getParameter(c.id)) p->setValueNotifyingHost(c.before);
        if (stem!=0) {
            const char* ids[]{"ambience","voice","reverb"};
            for (int i=0;i<3;++i) {
                processor->apvts.getParameter(juce::String(ids[i])+"Solo")->setValueNotifyingHost(i==stem-1?1.0f:0.0f);
                processor->apvts.getParameter(juce::String(ids[i])+"Mute")->setValueNotifyingHost(0.0f);
            }
            processor->apvts.getParameter("bypass")->setValueNotifyingHost(0.0f);
        }
        constexpr int blockSize=1024;
        processor->setNonRealtime(true);
        processor->setRateAndBufferSizeDetails(rate,blockSize);
        processor->prepareToPlay(rate,blockSize);
        struct Release { SkellSeparatorAudioProcessor& p; ~Release(){p.releaseResources();} } release{*processor};
        if (processor->apvts.getRawParameterValue("engineMode")->load()>0.5f && !processor->hasNeuralBackend())
        { error="Studio / Neural unavailable for this file rate. Choose Live mode."; return; }
        const auto latency=processor->getLatencySamples();
        juce::TemporaryFile temporary(output);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream=temporary.getFile().createOutputStream();
        auto writer=wav.createWriterFor(stream,juce::AudioFormatWriterOptions{}
            .withSampleRate(rate).withNumChannels(channels).withBitsPerSample(32)
            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (!writer) { error="Unable to create output WAV."; return; }
        juce::AudioBuffer<float> block(channels,blockSize);
        juce::MidiBuffer midi;
        const auto total=length+latency;
        for (juce::int64 offset=0;offset<total;) {
            if (threadShouldExit()) { error="Cancelled."; return; }
            const int n=static_cast<int>(std::min<juce::int64>(blockSize,total-offset));
            block.setSize(channels,n,false,false,true); block.clear();
            const int valid=static_cast<int>(std::min<juce::int64>(n,std::max<juce::int64>(0,length-offset)));
            if (valid>0 && !reader->read(&block,0,valid,offset,true,channels==2))
            { error="Audio decode failed."; return; }
            for (int i=0;i<valid;++i) {
                auto& bin=original[static_cast<size_t>((offset+i)*bins/length)];
                for(int c=0;c<channels;++c) bin.add(block.getSample(c,i));
            }
            midi.clear(); processor->processBlock(block,midi);
            const int first=static_cast<int>(std::max<juce::int64>(0,latency-offset));
            const int count=std::max(0,n-first);
            if (count>0) {
                for(int i=first;i<n;++i) {
                    auto& bin=processed[static_cast<size_t>((offset+i-latency)*bins/length)];
                    for(int c=0;c<channels;++c) bin.add(block.getSample(c,i));
                }
                if(!writer->writeFromAudioSampleBuffer(block,first,count)) { error="WAV write failed."; return; }
            }
            offset+=n;
            progress.store(static_cast<float>(static_cast<double>(offset)/static_cast<double>(total)),std::memory_order_relaxed);
        }
        if (!writer->flush()) { error="WAV flush failed."; return; }
        writer.reset();
        if (threadShouldExit()) { error="Cancelled."; return; }
        if(input.getSize()!=sourceBytes||input.getLastModificationTime()!=sourceModified)
        {error="Source file changed during render.";return;}
        if(!publishWorkspaceWav(temporary.getFile(),output))
        {error="Could not publish the local preview WAV.";return;}
        progress.store(1.0f,std::memory_order_relaxed);
    }
};
