#pragma once
#include "../dsp/FileAuditionQueue.h"
#include <JuceHeader.h>
#include <cmath>

// Decodes the two already time-aligned files on a worker. The audio thread
// only consumes fixed frames. No new audio device or host transport control.
class FileAuditionWorker final : public juce::Thread
{
public:
    FileAuditionWorker(FileAuditionQueue& q,juce::File input,juce::File rendered)
        : juce::Thread("Separator audition reader"), queue(q), source(std::move(input)), output(std::move(rendered)) {}
    ~FileAuditionWorker() override { signalThreadShouldExit(); waitForThreadToExit(-1); }
    std::atomic<bool> failed{false};
    void run() override
    {
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> dry(formats.createReaderFor(source)), wet(formats.createReaderFor(output));
        if(!dry||!wet||dry->lengthInSamples!=queue.duration()||wet->lengthInSamples!=queue.duration()
           ||std::abs(dry->sampleRate-queue.rate())>0.5||std::abs(wet->sampleRate-queue.rate())>0.5
           ||dry->numChannels!=wet->numChannels||dry->numChannels<1||dry->numChannels>2)
        { fail(); return; }
        const int channels=static_cast<int>(dry->numChannels);
        constexpr int block=512;
        juce::AudioBuffer<float> a(channels,block),b(channels,block);
        std::uint32_t token=queue.generation();
        std::int64_t position=queue.seekIndex();
        while(!threadShouldExit()) {
            const auto requested=queue.generation();
            if(requested!=token){token=requested;position=queue.seekIndex();}
            if(position>=queue.duration()){
                if(queue.isLooping()&&queue.duration()>0)position=0;
                else { wait(5); continue; }
            }
            const auto free=queue.freeFrames();
            if(free==0){wait(3);continue;}
            const int n=static_cast<int>(std::min<std::int64_t>(
                std::min<std::int64_t>(block,free),queue.duration()-position));
            if(n<=0){wait(3);continue;}
            if(!dry->read(&a,0,n,position,true,channels==2)||!wet->read(&b,0,n,position,true,channels==2))
            {fail();return;}
            for(int i=0;i<n;++i){
                if(threadShouldExit()||token!=queue.generation())break;
                FileAuditionQueue::Frame f;
                f.generation=token; f.index=position;
                for(int ch=0;ch<2;++ch){
                    const int c=std::min(ch,channels-1);
                    const float x=a.getSample(c,i),y=b.getSample(c,i);
                    f.original[static_cast<size_t>(ch)]=std::isfinite(x)?x:0.0f;
                    f.processed[static_cast<size_t>(ch)]=std::isfinite(y)?y:0.0f;
                }
                if(!queue.push(f))break;
                ++position;
            }
        }
    }
private:
    FileAuditionQueue& queue;
    juce::File source,output;
    void fail() noexcept { queue.pause(); failed.store(true,std::memory_order_release); }
};
