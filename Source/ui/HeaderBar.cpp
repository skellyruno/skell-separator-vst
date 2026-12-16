#include "HeaderBar.h"

EngineBadge::EngineBadge() : juce::Button("Processing engine")
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Switch Live / Studio. Experimental Neural requires a 48 kHz host sample rate.");
}

void EngineBadge::updateState(bool selected, bool available, bool bypassed, bool offline)
{
    if (selected != neuralSelected || available != modelAvailable || bypassed != isBypassed || offline != offlineMode)
    {
        neuralSelected = selected;
        modelAvailable = available;
        isBypassed = bypassed;
        offlineMode = offline;
        setTooltip(neuralSelected ? (modelAvailable ? (offlineMode
            ? "Neural experimental | deterministic offline render | fixed 2880 samples"
            : "Neural experimental | asynchronous live inference | fixed 2880 samples")
            : "Neural model unavailable: 48 kHz host rate required")
            : "Classical separation | click to switch to experimental neural");
        repaint();
    }
}

void EngineBadge::paintButton(juce::Graphics& g, bool hover, bool down)
{
    g.addTransform(juce::AffineTransform::scale(getWidth() / 218.0f, getHeight() / 26.0f));
    const bool lit = neuralSelected && modelAvailable && !isBypassed;
    const auto surface = juce::Rectangle<float>(1, 1, 216, 24);
    g.setColour(juce::Colour(0xff0f1013).withAlpha(0.95f));
    g.fillRoundedRectangle(surface.translated(0, 1), 5.0f);
    g.setColour(juce::Colour(0xff222329).brighter(hover ? 0.12f : 0.0f)
                .darker(down ? 0.10f : 0.0f));
    g.fillRoundedRectangle(surface, 5.0f);
    g.setColour(lit ? Theme::accent.withAlpha(0.63f)
                    : juce::Colours::white.withAlpha(hover ? 0.19f : 0.10f));
    g.drawRoundedRectangle(surface.reduced(0.5f), 4.7f, 1.0f);
    g.setColour(lit ? Theme::accent : juce::Colour(0xff494b54));
    g.fillRoundedRectangle(5.0f, 4.0f, 51.0f, 18.0f, 3.4f);
    g.setColour(lit ? juce::Colours::white : Theme::text);
    g.setFont(Theme::mono(10.5f));
    g.drawText(neuralSelected ? "STUDIO" : "LIVE", 5, 4, 51, 18,
               juce::Justification::centred, false);
    g.setColour(!neuralSelected || modelAvailable ? Theme::text : Theme::textDim);
    g.setFont(Theme::mono(10.2f));
    const char* status = neuralSelected ? (modelAvailable ? "NEURAL (EXP.)" : "NEURAL UNAVAILABLE")
                                        : "LOW LATENCY";
    g.drawText(status, 63, 2, 150, 22, juce::Justification::centredLeft, false);
}

HeaderBar::HeaderBar(SkellSeparatorAudioProcessor& p, EditHistory& edits) : processor(p), history(edits)
{
    mode.setTooltip("Switch between mono sum and stereo processing");
    bypass.setTooltip("Use the unprocessed, latency-aligned input");
    addAndMakeVisible(mode);
    addAndMakeVisible(engine);
    addAndMakeVisible(bypass);
    addAndMakeVisible(previous);
    addAndMakeVisible(next);
    addAndMakeVisible(menu);
    bypass.setClickingTogglesState(true);
    bypassAttachment = std::make_unique<juce::ParameterAttachment>(
        *p.apvts.getParameter("bypass"), [this](float v) { bypass.setToggleState(v > 0.5f, juce::dontSendNotification); });
    bypassAttachment->sendInitialUpdate();
    bypass.onClick = [this] { history.set("bypass", bypass.getToggleState() ? 1.0f : 0.0f); };

    mode.onClick = [this]
    {
        if (auto* param = processor.apvts.getParameter("channelMode"))
        {
            history.set("channelMode", param->getValue() > 0.5f ? 0.0f : 1.0f);
        }
    };
    engine.onClick = [this]
    {
        const bool selected = processor.apvts.getRawParameterValue("engineMode")->load() > 0.5f;
        // Allow exiting Neural after reopening at an unsupported sample rate.
        if (!selected && !processor.hasNeuralBackend()) return;
        if (auto* param = processor.apvts.getParameter("engineMode"))
        {
            history.set("engineMode", param->convertTo0to1(selected ? 0.0f : 1.0f));
        }
    };
    previous.onClick = [this] { history.undo(); };
    next.onClick = [this] { history.redo(); };
    previous.setEnabled(false);
    next.setEnabled(false);
    menu.onClick = [this] { if (onMenu) onMenu(); };
}

void HeaderBar::paint(juce::Graphics& g)
{
    g.addTransform(juce::AffineTransform::scale(getWidth() / Theme::designW,
                                                 getHeight() / 107.0f));
    g.setColour(Theme::text);
    g.setFont(Theme::display(53.0f));
    g.drawText("SKELL", 39, 28, 165, 64, juce::Justification::centredLeft, false);
    g.setColour(Theme::text.withAlpha(0.86f));
    g.setFont(Theme::mono(20.0f));
    g.drawText("STEM SEPARATOR", 208, 38, 220, 31, juce::Justification::centredLeft, false);
    g.setColour(Theme::textDim.withAlpha(0.55f));
    g.drawLine(432.0f, 42.0f, 432.0f, 92.0f, 1.2f);
    // Status is diagnostic, never a limiter. Two-line space preserves the arrows.
    const auto colour = overloadVisible ? juce::Colour(0xffef6b69)
        : bypassActive ? Theme::textDim : processingActive ? juce::Colour(0xff78c9a2) : Theme::textDim;
    g.setColour(colour.withAlpha(overloadVisible || processingActive ? 0.95f : 0.5f));
    g.fillEllipse(937.0f, 49.0f, 10.0f, 10.0f);
    g.setFont(Theme::mono(11.8f));
    g.drawText(overloadVisible ? "OVERLOAD" : bypassActive ? "BYPASSED" : processingActive ? "ACTIVE" : "IDLE",
               815, 82, 152, 17, juce::Justification::centredRight, false);
}

void HeaderBar::resized()
{
    const auto sx = getWidth() / Theme::designW;
    const auto sy = getHeight() / 107.0f;
    auto place = [sx, sy](juce::Component& c, float x, float y, float w, float h)
    {
        c.setBounds(juce::roundToInt(x * sx), juce::roundToInt(y * sy),
                    juce::roundToInt(w * sx), juce::roundToInt(h * sy));
    };
    place(mode, 497, 36, 120, 42);
    place(engine, 207, 71, 218, 25);
    place(bypass, 650, 36, 120, 42);
    place(previous, 815, 39, 38, 38);
    place(next, 874, 39, 38, 38);
    place(menu, 973, 39, 46, 38);
}

void HeaderBar::refresh(bool active)
{
    const auto over = processor.overZeroBlocks.load(std::memory_order_relaxed);
    if (over > lastOverZeroBlocks) overloadHold = 45;
    else if (over < lastOverZeroBlocks) overloadHold = 0;
    else if (overloadHold > 0) --overloadHold;
    lastOverZeroBlocks = over;
    const bool visible = overloadHold > 0;
    if (overloadVisible != visible) { overloadVisible = visible; repaint(); }
    const bool modelActive = processor.isNeuralRunning();
    if (modelActive != lastModelActive) { lastModelActive = modelActive; repaint(); }
    const auto isStereo = processor.apvts.getRawParameterValue("channelMode")->load() > 0.5f;
    const auto isBypassed = processor.apvts.getRawParameterValue("bypass")->load() > 0.5f
                         || processor.hostBypassActive.load(std::memory_order_relaxed);
    if (processingActive != active || bypassActive != isBypassed)
    { processingActive = active; bypassActive = isBypassed; repaint(); }
    previous.setEnabled(history.canUndo());
    next.setEnabled(history.canRedo());
    const bool selected = processor.apvts.getRawParameterValue("engineMode")->load() > 0.5f;
    // Disable only entering unavailable Neural, never leaving it.
    engine.setEnabled(processor.hasNeuralBackend() || selected);
    engine.updateState(selected, processor.hasNeuralBackend(), isBypassed,
                       processor.isOfflineNeural());
    mode.setCaption(isStereo ? "Stereo" : "Mono");
    mode.setAccentEnabled(isStereo && active && !isBypassed);
    bypass.setOutlineEnabled(isBypassed);
}
