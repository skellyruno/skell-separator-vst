#pragma once
#include "Theme.h"

// Local style: main instrument geometry and existing menu behaviour are retained.
class WorkspaceButton : public juce::TextButton
{
public:
    explicit WorkspaceButton(const juce::String& label):juce::TextButton(label) {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    bool primary=false;
    void paintButton(juce::Graphics& g,bool over,bool down) override
    {
        const auto r=getLocalBounds().toFloat().reduced(.75f);
        const bool enabled=isEnabled(), selected=getToggleState();
        const bool filled=primary&&enabled;
        const auto top=filled?Theme::accent:juce::Colour(!enabled?0xff1b1e21:selected?0xff283628:0xff272b30);
        const auto bottom=filled?Theme::accent.darker(.12f):juce::Colour(!enabled?0xff17191c:selected?0xff18251b:0xff1a1d21);
        juce::ColourGradient surface(top.brighter(over&&enabled?.10f:0.f).darker(down?.18f:0.f),r.getX(),r.getY(),
                                     bottom,r.getX(),r.getBottom(),false);
        g.setGradientFill(surface);g.fillRoundedRectangle(r,5.f);
        g.setColour((selected||filled?Theme::accent:juce::Colours::white).withAlpha(enabled?(selected||filled?.76f:.11f):.045f));
        g.drawRoundedRectangle(r,5.f,1.f);
        if(hasKeyboardFocus(true)){g.setColour(Theme::accent.withAlpha(.7f));g.drawRoundedRectangle(r.reduced(2.f),3.f,1.f);}
        g.setColour(filled?Theme::onAccent:(!enabled?Theme::textDim.withAlpha(.78f):selected?Theme::accent:Theme::text));
        g.setFont(Theme::mono(juce::jmax(11.5f,getHeight()*.44f)));
        g.drawFittedText(getButtonText(),getLocalBounds().reduced(3),juce::Justification::centred,1,.85f);
    }
};
class WorkspaceStyle final : public juce::LookAndFeel_V4
{
public:
    juce::Font getComboBoxFont(juce::ComboBox& box) override {return Theme::mono(juce::jmax(11.5f,box.getHeight()*.44f));}
    void drawComboBox(juce::Graphics& g,int width,int height,bool down,int,int,int,int,juce::ComboBox& box) override
    {
        auto r=juce::Rectangle<float>(0,0,static_cast<float>(width),static_cast<float>(height)).reduced(.75f);
        g.setColour(juce::Colour(0xff1d2125).brighter(down?.09f:0.f));g.fillRoundedRectangle(r,5.f);
        g.setColour(juce::Colours::white.withAlpha(.13f));g.drawRoundedRectangle(r,5.f,1.f);
        const float x=r.getRight()-height*.45f,y=r.getCentreY();
        juce::Path p;p.startNewSubPath(x-4.f,y-2.f);p.lineTo(x,y+2.f);p.lineTo(x+4.f,y-2.f);
        g.setColour(Theme::accent.withAlpha(box.isEnabled()?1.f:.35f));g.strokePath(p,juce::PathStrokeType(1.6f));
    }
    void drawLinearSlider(juce::Graphics& g,int x,int y,int width,int height,float position,float,float,
                          juce::Slider::SliderStyle,juce::Slider& slider) override
    {
        const float mid=y+height*.5f;
        const float left=static_cast<float>(x),right=left+width;
        const float thickness=juce::jmax(3.f,height*.16f);
        g.setColour(juce::Colour(0xff454b50));g.fillRoundedRectangle(left,mid-thickness*.5f,width,thickness,thickness*.5f);
        const float p=juce::jlimit(left,right,position);
        const auto c=slider.isEnabled()?Theme::accent.withAlpha(.9f):Theme::textDim.withAlpha(.45f);
        g.setColour(c);g.fillRoundedRectangle(left,mid-thickness*.5f,p-left,thickness,thickness*.5f);
        const float radius=juce::jmax(4.f,height*.19f);g.fillEllipse(p-radius,mid-radius,2*radius,2*radius);
    }
    void drawLabel(juce::Graphics& g,juce::Label& label) override
    {
        if(label.isBeingEdited())return;
        g.setColour(label.findColour(juce::Label::textColourId));g.setFont(label.getFont());
        g.drawFittedText(label.getText(),label.getLocalBounds().reduced(5,0),juce::Justification::centredLeft,1,.8f);
    }
};
