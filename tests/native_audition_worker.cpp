#include "../Source/ui/FileAuditionWorker.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

using Clock=std::chrono::steady_clock;
static void writeWav(const juce::File& path,const juce::AudioBuffer<float>& buffer,unsigned rate){
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream=path.createOutputStream();
    auto writer=format.createWriterFor(stream,juce::AudioFormatWriterOptions{}.withSampleRate(rate)
        .withNumChannels(buffer.getNumChannels()).withBitsPerSample(32)
        .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    assert(writer&&writer->writeFromAudioSampleBuffer(buffer,0,buffer.getNumSamples())&&writer->flush());
}
static void run(unsigned inputRate,unsigned hostRate,int channels){
    const auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("skell-native-audition-"+juce::Uuid().toString());
    assert(folder.createDirectory().wasOk());
    struct Cleanup {juce::File folder;~Cleanup(){folder.deleteRecursively();}} cleanup{folder};
    const auto source=folder.getChildFile("dry.wav"), output=folder.getChildFile("wet.wav");
    constexpr int frames=1103;
    juce::AudioBuffer<float> dry(channels,frames),wet(channels,frames);
    for(int c=0;c<channels;++c)for(int i=0;i<frames;++i){
        const auto x=static_cast<float>(0.22*std::sin(2*3.141592653589793*733*i/inputRate)+0.1*std::cos(2*3.141592653589793*(c+1)*137*i/inputRate));
        dry.setSample(c,i,x);wet.setSample(c,i,0.53f*x);
    }
    writeWav(source,dry,inputRate);writeWav(output,wet,inputRate);
    FileAuditionQueue queue;
    const auto length=PreviewResampler::outputLength(frames,inputRate,hostRate);
    queue.configure(length,hostRate);queue.setLoop(true);
    FileAuditionWorker worker(queue,source,output);assert(worker.startThread());
    PreviewResampler ref(inputRate,hostRate);
    float maxError=0;
    auto compare=[&](const FileAuditionQueue::Frame& f,std::int64_t ix){
        assert(f.index==ix);
        for(int c=0;c<2;++c){
            const int channel=std::min(c,channels-1);
            auto read=[&](const juce::AudioBuffer<float>& b,std::int64_t n){return b.getSample(channel,static_cast<int>(std::clamp<std::int64_t>(n,0,frames-1)));};
            const float a=ref.sample(ix,[&](auto n){return read(dry,n);});
            const float b=ref.sample(ix,[&](auto n){return read(wet,n);});
            maxError=std::max({maxError,std::abs(f.original[c]-a),std::abs(f.processed[c]-b)});
        }
    };
    auto take=[&](std::int64_t start,std::int64_t count,bool loop){
        const auto token=queue.generation(); const auto deadline=Clock::now()+std::chrono::seconds(10);
        for(std::int64_t i=0;i<count;){
            assert(!worker.failed.load(std::memory_order_acquire));
            assert(Clock::now()<deadline);
            queue.discardStale(token);FileAuditionQueue::Frame frame{};
            if(queue.consume(frame,token)){compare(frame,loop?(start+i)%length:start+i);++i;}
            else std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    };
    queue.play();take(0,length+21,true);
    assert(queue.currentPosition()==21);
    // Decoder is permitted to prefetch more than one wrap. Change loop while playing.
    queue.setLoop(false);take(21,length-21,false);assert(!queue.isPlaying()&&queue.currentPosition()==length);
    queue.setLoop(true);queue.seek(length-3);queue.play();take(length-3,31,true);
    // Repeated commands while worker is filling; final command must recover.
    for(int i=0;i<300;++i){queue.seek(i%length);queue.setLoop(i%2==0);}
    queue.pause();queue.setLoop(false);queue.seek(length/2);queue.play();take(length/2,length-length/2,false);
    assert(!queue.isPlaying()&&queue.currentPosition()==length);
    assert(maxError<1.0e-6f);
    worker.signalThreadShouldExit();assert(worker.waitForThreadToExit(5000));
    std::cout<<inputRate<<" -> "<<hostRate<<" Hz, "<<channels<<" ch, "<<length<<" frames, max A/B error "<<maxError<<", loop/seek/EOF/close passed\n";
}
int main(){
    run(48000,48000,2);run(44100,48000,1);run(48000,44100,2);run(96000,48000,2);
    FileAuditionQueue queue;queue.configure(100,48000);queue.play();
    FileAuditionWorker bad(queue,juce::File{},juce::File{});assert(bad.startThread());assert(bad.waitForThreadToExit(5000));assert(bad.failed.load()&&!queue.isPlaying());
    std::cout<<"Invalid file rejected and playback stopped\n";
}
