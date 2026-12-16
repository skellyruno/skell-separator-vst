#pragma once
#include "../dsp/FileAuditionQueue.h"
#include "../dsp/PreviewResampler.h"
#include <JuceHeader.h>
#include <cmath>

// Decode and resample BOTH aligned A/B streams on the worker. Queue indices
// are in host-rate frames; the saved WAV remains at its original sample rate.
class FileAuditionWorker final : public juce::Thread
{
public:
    FileAuditionWorker(FileAuditionQueue& q,juce::File input,juce::File rendered)
        : juce::Thread("Separator audition reader"), queue(q), source(std::move(input)), output(std::move(rendered)) {}
    ~FileAuditionWorker() override { signalThreadShouldExit(); waitForThreadToExit(-1); }
    std::atomic<bool> failed{false};
    void run() override
    {
        try { decode(); } catch(...) { fail(); }
    }
private:
    FileAuditionQueue& queue;
    juce::File source,output;
    void fail() noexcept { queue.pause(); failed.store(true,std::memory_order_release); }
    void decode()
    {
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> dry(formats.createReaderFor(source)),wet(formats.createReaderFor(output));
        if(!dry||!wet||dry->lengthInSamples!=wet->lengthInSamples||dry->numChannels!=wet->numChannels
           ||dry->numChannels<1||dry->numChannels>2||!std::isfinite(dry->sampleRate)||!std::isfinite(wet->sampleRate)
           ||dry->sampleRate<8000||dry->sampleRate>192000||std::abs(dry->sampleRate-wet->sampleRate)>0.001)
        {fail();return;}
        const auto inputRate=static_cast<std::uint32_t>(juce::roundToInt(dry->sampleRate));
        const auto hostRate=queue.rate();
        const auto sourceLength=static_cast<std::int64_t>(dry->lengthInSamples);
        if(std::abs(dry->sampleRate-static_cast<double>(inputRate))>0.001||
           PreviewResampler::outputLength(sourceLength,inputRate,hostRate)!=queue.duration())
        {fail();return;}
        PreviewResampler resampler(inputRate,hostRate);
        const int channels=static_cast<int>(dry->numChannels);
        constexpr int block=512;
        const int margin=resampler.margin();
        const int maxSource=static_cast<int>(std::ceil(block*static_cast<double>(inputRate)/hostRate))+2*margin+4;
        juce::AudioBuffer<float> a(channels,maxSource),b(channels,maxSource);
        auto request=queue.request();
        auto gen=request.generation;
        auto position=request.index;
        while(!threadShouldExit()){
            const auto latest=queue.request();
            if(latest.generation!=gen){request=latest;gen=request.generation;position=request.index;}
            if(position>=queue.duration()){
                if(request.loop&&queue.duration()>0)position=0;
                else {wait(5);continue;}
            }
            const int n=static_cast<int>(std::min<std::int64_t>(std::min<std::int64_t>(block,queue.freeFrames()),queue.duration()-position));
            if(n<=0){wait(3);continue;}
            const auto begin=std::max<std::int64_t>(0,resampler.sourceIndex(position)-margin);
            const auto end=std::min<std::int64_t>(sourceLength,resampler.sourceIndex(position+n-1)+margin+1);
            const int count=static_cast<int>(end-begin);
            if(count<=0||count>maxSource||!dry->read(&a,0,count,begin,true,channels==2)||
               !wet->read(&b,0,count,begin,true,channels==2)){fail();return;}
            for(int i=0;i<n;++i){
                if(threadShouldExit()||gen!=queue.generation())break;
                FileAuditionQueue::Frame f; f.generation=gen; f.index=position;
                for(int ch=0;ch<2;++ch){
                    const int c=std::min(ch,channels-1);
                    const auto* ap=a.getReadPointer(c); const auto* bp=b.getReadPointer(c);
                    auto read=[&](const float* ptr,std::int64_t index){
                        const auto j=std::clamp<std::int64_t>(index,0,sourceLength-1)-begin;
                        if(j<0||j>=count)return 0.0f;
                        const float v=ptr[j]; return std::isfinite(v)?v:0.0f;
                    };
                    f.original[static_cast<size_t>(ch)]=resampler.sample(position,[&](auto ix){return read(ap,ix);});
                    f.processed[static_cast<size_t>(ch)]=resampler.sample(position,[&](auto ix){return read(bp,ix);});
                }
                if(!queue.push(f))break;
                ++position;
            }
        }
    }
};
