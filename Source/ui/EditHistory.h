#pragma once
#include "../PluginProcessor.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <utility>

// Message-thread only. Host-originated parameter notifications never create edits.
class EditHistory final
{
public:
    explicit EditHistory(SkellSeparatorAudioProcessor& p) : processor(p) {}
    struct Change { juce::String id; float before, after; };
    using Transaction = std::vector<Change>;
    void sync()
    {
        const auto revision = processor.stateRevision.load(std::memory_order_acquire);
        if (revision != seenRevision) { undoStack.clear(); redoStack.clear(); seenRevision = revision; }
    }
    void record(Transaction tx)
    {
        sync();
        tx.erase(std::remove_if(tx.begin(), tx.end(), [](const auto& c) {
            return std::abs(c.before-c.after) < 1.0e-6f;
        }), tx.end());
        if (tx.empty()) return;
        redoStack.clear();
        push(undoStack, std::move(tx));
    }
    void record(const juce::String& id, float before, float after)
    { record(Transaction{{id,before,after}}); }
    void set(const juce::String& id, float normalized)
    {
        sync();
        if (auto* p = processor.apvts.getParameter(id))
        {
            const float before = p->getValue();
            p->beginChangeGesture();
            p->setValueNotifyingHost(normalized);
            p->endChangeGesture();
            record(id,before,p->getValue());
        }
    }
    Transaction snapshot() const
    {
        Transaction result;
        for (const auto* id : { "ambienceGain","voiceGain","reverbGain",
            "ambienceSolo","voiceSolo","reverbSolo","ambienceMute","voiceMute","reverbMute",
            "channelMode","bypass","quality","engineMode","neuralStrength" })
            if (auto* p = processor.apvts.getParameter(id))
                result.push_back({id,p->getValue(),p->getValue()});
        return result;
    }
    void reset()
    {
        sync();
        auto tx = snapshot();
        processor.resetAllParameters();
        for (auto& c : tx) c.after = processor.apvts.getParameter(c.id)->getValue();
        record(std::move(tx));
    }
    bool canUndo() { sync(); return !undoStack.empty() && matches(undoStack.back(),true); }
    bool canRedo() { sync(); return !redoStack.empty() && matches(redoStack.back(),false); }
    void undo() { transfer(undoStack,redoStack,true); }
    void redo() { transfer(redoStack,undoStack,false); }
private:
    using Stack = std::vector<Transaction>;
    SkellSeparatorAudioProcessor& processor;
    std::uint64_t seenRevision = processor.stateRevision.load(std::memory_order_acquire);
    Stack undoStack, redoStack;
    static void push(Stack& stack, Transaction tx)
    { if (stack.size() >= 64) stack.erase(stack.begin()); stack.push_back(std::move(tx)); }
    bool matches(const Transaction& tx, bool after) const
    {
        for (const auto& c : tx)
        {
            auto* p = processor.apvts.getParameter(c.id);
            if (!p || std::abs(p->getValue()-(after?c.after:c.before)) > 1.0e-6f) return false;
        }
        return true;
    }
    void transfer(Stack& from, Stack& to, bool undoing)
    {
        sync();
        if (from.empty() || !matches(from.back(), undoing)) return;
        auto tx = std::move(from.back()); from.pop_back();
        for (const auto& c : tx)
        {
            auto* p = processor.apvts.getParameter(c.id);
            p->beginChangeGesture();
            p->setValueNotifyingHost(undoing?c.before:c.after);
            p->endChangeGesture();
        }
        push(to,std::move(tx));
    }
};
