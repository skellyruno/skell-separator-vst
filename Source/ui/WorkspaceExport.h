#pragma once
#include "WorkspaceRender.h"

// Explicit export copies an immutable rendered WAV byte for byte. The
// destination is never overwritten, and no partial WAV is published.
class WorkspaceExport final : public juce::Thread
{
public:
    WorkspaceExport(juce::File from,juce::File to)
        : juce::Thread("Separator export"), source(std::move(from)), output(std::move(to)) {}
    ~WorkspaceExport() override { signalThreadShouldExit(); waitForThreadToExit(-1); }
    const juce::File source,output;
    std::atomic<float> progress{0};
    std::atomic<bool> done{false};
    juce::String error;
    void run() override
    {
        try { copy(); }
        catch(const std::exception& e){error=juce::String(e.what());}
        catch(...){error="Unexpected export failure.";}
        done.store(true,std::memory_order_release);
    }
private:
    void copy()
    {
        if(source==output||output.exists()){error="Choose a new WAV path; existing files are protected.";return;}
        const auto length=source.getSize();
        if(length<=0){error="Preview WAV is missing.";return;}
        const auto modified=source.getLastModificationTime();
        juce::FileInputStream input(source);
        if(!input.openedOk()){error="Cannot read preview WAV.";return;}
        juce::TemporaryFile temporary(output);
        {
            juce::FileOutputStream stream(temporary.getFile());
            if(!stream.openedOk()){error="Cannot create temporary export.";return;}
            std::array<char,65536> block{};
            juce::int64 copied=0;
            while(copied<length){
                if(threadShouldExit()){error="Cancelled.";return;}
                const int count=input.read(block.data(),static_cast<int>(std::min<juce::int64>(block.size(),length-copied)));
                if(count<=0||!stream.write(block.data(),static_cast<size_t>(count)))
                {error="Export copy failed.";return;}
                copied+=count;
                progress.store(static_cast<float>(static_cast<double>(copied)/static_cast<double>(length)),std::memory_order_relaxed);
            }
            stream.flush();
            if(stream.getStatus().failed()){error="Export flush failed.";return;}
        }
        if(threadShouldExit()){error="Cancelled.";return;}
        if(source.getSize()!=length||source.getLastModificationTime()!=modified||
           temporary.getFile().getSize()!=length||!publishWorkspaceWav(temporary.getFile(),output))
        {error="Could not publish the complete new WAV. Choose a new path on a hard-link capable volume.";return;}
        progress.store(1.0f,std::memory_order_relaxed);
    }
};
