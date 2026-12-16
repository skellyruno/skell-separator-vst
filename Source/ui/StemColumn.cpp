#include "StemColumn.h"

StemColumn::StemColumn(SkellSeparatorAudioProcessor& p, EditHistory& history, int index,
                       juce::String title, const juce::String& stemId, float def, bool compact)
    : processor(p), stem(index), compactLayout(compact), heading(std::move(title)), gain(def), meter(p.spectra, index)
{
    addAndMakeVisible(gain);
    addAndMakeVisible(solo);
    addAndMakeVisible(mute);
    addAndMakeVisible(meter);
    meter.setVisible(!compactLayout);
    if(compactLayout){
        solo.setWideLabel(true);mute.setWideLabel(true);
        gain.setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffe5e8e9));
    }
    gain.setName(heading + " gain");
    gain.setTitle(heading + " gain");
    const auto gainId = stemId + "Gain";
    auto* param = p.apvts.getParameter(gainId);
    gainAttachment = std::make_unique<juce::ParameterAttachment>(*param,
        [this](float value) { gain.setValue(value, juce::dontSendNotification); });
    gainAttachment->sendInitialUpdate();
    gain.onDragStart = [this, param, &p] {
        dragging = true;
        dragRevision = p.stateRevision.load(std::memory_order_acquire);
        dragBefore = dragAfter = param->getValue();
        gainAttachment->beginGesture();
    };
    gain.onValueChange = [this, param, gainId, &history] {
        const auto value = static_cast<float>(gain.getValue());
        if (dragging)
        {
            gainAttachment->setValueAsPartOfGesture(value);
            dragAfter = param->getValue();
        }
        else history.set(gainId, param->convertTo0to1(value));
    };
    gain.onDragEnd = [this, param, gainId, &history, &p] {
        if (!dragging) return;
        dragging = false;
        gainAttachment->endGesture();
        if (dragRevision == p.stateRevision.load(std::memory_order_acquire)
            && std::abs(param->getValue()-dragAfter) < 1.0e-6f)
            history.record(gainId,dragBefore,dragAfter);
    };
    auto bind = [&p, &history](RoundIconButton& button, const juce::String& id) {
        auto* buttonPtr = &button;
        auto attachment = std::make_unique<juce::ParameterAttachment>(*p.apvts.getParameter(id),
            [buttonPtr](float v) { buttonPtr->setToggleState(v > 0.5f, juce::dontSendNotification); });
        attachment->sendInitialUpdate();
        button.onClick = [buttonPtr, id, &history] {
            history.set(id, buttonPtr->getToggleState() ? 1.0f : 0.0f);
        };
        return attachment;
    };
    soloAttachment = bind(solo, stemId + "Solo");
    muteAttachment = bind(mute, stemId + "Mute");
    // Compact cards paint the solo outline from the shared attachment state.
    if(compactLayout) {
        solo.onStateChange=[this]{repaint();};
        mute.onStateChange=[this]{repaint();};
    }
    gain.setTooltip("Drag to adjust " + heading + " level; double-click to reset to 0 dB; right-click to type.");
    solo.setTooltip("Isolate " + heading + " (solo)");
    mute.setTooltip("Silence " + heading + " (mute)");
}

void StemColumn::paint(juce::Graphics& g)
{
    if(compactLayout)
    {
        const auto r=getLocalBounds().toFloat().reduced(0.6f);
        const float unit=getHeight()/100.0f;
        juce::ColourGradient surface(juce::Colour(0xff24262a),r.getX(),r.getY(),
                                    juce::Colour(0xff181a1d),r.getX(),r.getBottom(),false);
        g.setGradientFill(surface);g.fillRoundedRectangle(r,7.0f*unit);
        g.setColour(workspaceTarget||solo.getToggleState()?Theme::accent.withAlpha(.65f):juce::Colours::white.withAlpha(.13f));
        g.drawRoundedRectangle(r,7.0f*unit,1.0f);
        if(workspaceTarget){
            g.setColour(Theme::accent);g.fillRoundedRectangle(r.withWidth(2.5f*unit).reduced(0,8.f*unit),1.f);
        }
        auto textArea=r.withTrimmedLeft(static_cast<float>(gain.getRight())+9.0f*unit).reduced(3.0f*unit,0);
        g.setColour(workspaceTarget?Theme::accent:Theme::text);
        g.setFont(Theme::display(juce::jmax(12.5f,17.0f*unit)));
        g.drawFittedText(heading,textArea.removeFromTop(30.0f*unit).toNearestInt(),
                         juce::Justification::bottomLeft,1);
        g.setColour(Theme::textDim);g.setFont(Theme::mono(juce::jmax(10.5f,13.0f*unit)));
        const auto detail=mute.getToggleState()?"MUTED IN MIX":solo.getToggleState()?"SOLO IN MIX":
            stem==0?"RESIDUAL":stem==1?"VOCAL ESTIMATE":"REVERB ESTIMATE";
        g.drawFittedText(detail,textArea.removeFromTop(20.0f*unit).toNearestInt(),juce::Justification::centredLeft,1);
        return;
    }
    g.addTransform(juce::AffineTransform::scale(getWidth() / Theme::columnW,
                                                 getHeight() / Theme::columnH));
    const auto panel = juce::Rectangle<float>(7.5f, 1.0f, 295.0f, 469.0f);
    juce::ColourGradient surface(juce::Colour(0xff202025), 140.0f, 0.0f,
                                 juce::Colour(0xff16171b), 140.0f, 467.0f, false);
    g.setGradientFill(surface);
    g.fillRoundedRectangle(panel, 11.0f);
    g.setColour(juce::Colours::white.withAlpha(0.067f));
    g.drawRoundedRectangle(panel.reduced(0.5f), 10.5f, 1.0f);
    if (panelSolo && panelAudible && !panelBypassed)
    {
        g.setColour(Theme::accent.withAlpha(0.47f));
        g.drawRoundedRectangle(panel.reduced(1.5f), 10.0f, 1.5f);
    }
    g.setColour(panelActive && panelAudible && !panelBypassed
                ? Theme::text : Theme::text.withAlpha(0.79f));
    g.setFont(Theme::mono(23.0f));
    g.drawText(heading, 10, 3, 280, 45, juce::Justification::centred, false);
    g.setColour(juce::Colours::white.withAlpha(0.047f));
    g.drawLine(24.0f, 54.5f, 254.0f, 54.5f, 1.0f);
    const auto detail = panelBypassed ? "LATENCY-ALIGNED BYPASS"
                        : !panelAudible ? "NOT IN OUTPUT MIX"
                        : stem == 0 ? "AMBIENCE / RESIDUAL"
                        : stem == 1 ? "VOICE / ESTIMATE" : "REVERB / ESTIMATE";
    // Make secondary labels readable at the default 75%-scale editor size.
    g.setColour(Theme::textDim.withAlpha(panelAudible && !panelBypassed ? 0.96f : 0.88f));
    g.setFont(Theme::mono(14.0f));
    g.drawText(detail, 24, 453, 262, 16, juce::Justification::centred, false);
}

void StemColumn::resized()
{
    if(compactLayout)
    {
        if(getWidth()<=0||getHeight()<=0)return;
        const float u=getHeight()/100.0f;
        const int kh=juce::jmax(1,getHeight()-juce::roundToInt(4*u));
        const int kw=juce::roundToInt(kh*260.0f/331.0f);
        gain.setBounds(juce::roundToInt(7*u),juce::roundToInt(2*u),kw,kh);
        gain.setTextBoxStyle(juce::Slider::TextBoxBelow,false,kw,juce::jmax(14,juce::roundToInt(19*u)));
        const int height=juce::roundToInt(34*u);
        const int x=gain.getRight()+juce::roundToInt(10*u),y=juce::roundToInt(58*u);
        const int gap=juce::jmax(4,juce::roundToInt(6*u));
        const int width=juce::jmax(1,(getWidth()-x-gap-juce::roundToInt(9*u))/2);
        solo.setBounds(x,y,width,height);mute.setBounds(x+width+gap,y,width,height);
        meter.setBounds(0,0,1,1);
        return;
    }
    const float sx = getWidth() / Theme::columnW;
    const float sy = getHeight() / Theme::columnH;
    auto place = [sx, sy](juce::Component& c, float x, float y, float w, float h)
    {
        c.setBounds(juce::roundToInt(x * sx), juce::roundToInt(y * sy),
                    juce::roundToInt(w * sx), juce::roundToInt(h * sy));
    };
    place(gain, 25, 69, 260, 331);
    // Keep button outlines inside the panel at minimum editor size.
    place(solo, 259, 42, 38, 38);
    place(mute, 259, 87, 38, 38);
    place(meter, 71, 410, 168, 40);
}

void StemColumn::refresh(bool active, bool bypassed)
{
    const bool anySolo = processor.apvts.getRawParameterValue("ambienceSolo")->load() > 0.5f
                      || processor.apvts.getRawParameterValue("voiceSolo")->load() > 0.5f
                      || processor.apvts.getRawParameterValue("reverbSolo")->load() > 0.5f;
    const bool audible = !mute.getToggleState() && (!anySolo || solo.getToggleState());
    const bool soloed = solo.getToggleState();
    if (panelAudible != audible || panelActive != active || panelSolo != soloed || panelBypassed != bypassed)
    {
        panelAudible = audible;
        panelActive = active;
        panelSolo = soloed;
        panelBypassed = bypassed;
        repaint();
    }
    const float amount = static_cast<float>(gain.getValue());
    const float gainMultiplier = amount <= -39.95f ? 0.0f
                                : juce::Decibels::decibelsToGain(amount);
    const float lvl = processor.spectra.getLevel(stem) * gainMultiplier;
    gain.setSignalLevel(audible ? juce::jmin(1.0f, lvl) : 0.0f);
    gain.setActive(active && audible && !bypassed);
    gain.setMuted(!audible || bypassed);
    meter.refresh(bypassed || !active, !audible, gainMultiplier);
}
