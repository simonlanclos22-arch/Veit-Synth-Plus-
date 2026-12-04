// Veit SynthZ UI: 8 instrument pads, waveform of the selected tone, 4 knobs + loop switch.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include "SamplerCore.h"
#include "SampleMap.h"

class SynthZProcessor : public juce::AudioProcessor {
public:
    SynthZProcessor();
    const juce::String getName() const override { return "Veit SynthZ"; }
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    std::array<veit::Sample, kNumSamples> samples;
    std::atomic<int> lastInstrument { 0 };
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    std::array<veit::Voice, 12> voices; size_t nextSteal = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthZProcessor)
};

class SynthZEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit SynthZEditor(SynthZProcessor& p) : AudioProcessorEditor(p), proc(p), apvts(p.apvts) {
        setSize(760, 530);
        for (int i = 0; i < kNumSamples; ++i) {
            pads[i].setButtonText(juce::String(i + 1) + "  " + kSamples[i].name);
            pads[i].onClick = [this, i] { if (auto* q = apvts.getParameter("instrument")) q->setValueNotifyingHost(q->convertTo0to1((float)i)); };
            addAndMakeVisible(pads[i]);
        }
        const char* ids[] = { "gain", "tune", "attack", "release" }; const char* lb[] = { "Gain", "Tune", "Attack", "Release" };
        for (int k = 0; k < 4; ++k) {
            auto& s = knobs[k]; s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 90, 18);
            s.setColour(juce::Slider::rotarySliderFillColourId, accent); s.setColour(juce::Slider::thumbColourId, juce::Colours::white);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            addAndMakeVisible(s); att[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, ids[k], s);
            lbl[k].setText(lb[k], juce::dontSendNotification); lbl[k].setJustificationType(juce::Justification::centred);
            lbl[k].setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(.6f)); addAndMakeVisible(lbl[k]);
        }
        loop.setButtonText("Loop long notes"); loop.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
        loop.setColour(juce::ToggleButton::tickColourId, accent); addAndMakeVisible(loop);
        loopAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, "loop", loop);
        startTimerHz(20);
    }
    ~SynthZEditor() override { stopTimer(); }

    void paint(juce::Graphics& g) override {
        g.fillAll(bg); g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(30.f, juce::Font::bold));
        g.drawText("Veit SynthZ", 24, 14, 400, 38, juce::Justification::left);
        g.setFont(juce::FontOptions(13.f)); g.setColour(juce::Colours::white.withAlpha(.5f));
        g.drawText("your voice tones, played from the keyboard", 26, 50, 500, 18, juce::Justification::left);
        auto r = wave.toFloat(); g.setColour(panel); g.fillRoundedRectangle(r, 10.f);
        const auto& s = proc.samples[(size_t)instr]; const int N = s.frames();
        if (N > 0) {
            juce::Path pth; const int W = (int)r.getWidth() - 20; const float mid = r.getCentreY(), amp = r.getHeight() * 0.42f;
            for (int x = 0; x < W; ++x) {
                int a = (int)((int64_t)x * N / W), b = std::max(a + 1, (int)((int64_t)(x + 1) * N / W)); float mn = 0, mx = 0;
                for (int i = a; i < b && i < N; ++i) { mn = std::min(mn, s.L[(size_t)i]); mx = std::max(mx, s.L[(size_t)i]); }
                pth.addLineSegment({ r.getX() + 10 + x, mid - mx * amp, r.getX() + 10 + x, mid - mn * amp - 1 }, 1.f);
            }
            g.setColour(accent); g.fillPath(pth); g.strokePath(pth, juce::PathStrokeType(1.f));
            if (s.loopEnd > s.loopStart) {
                g.setColour(juce::Colours::white.withAlpha(.12f));
                float x0 = r.getX() + 10 + (float)W * s.loopStart / N, x1 = r.getX() + 10 + (float)W * s.loopEnd / N;
                g.fillRect(x0, r.getY() + 4, x1 - x0, r.getHeight() - 8);
            }
        }
        g.setColour(juce::Colours::white.withAlpha(.5f)); g.setFont(juce::FontOptions(12.f));
        g.drawText(juce::String(kSamples[instr].name) + "  (shaded = part that loops while a key is held)", r.reduced(12, 6), juce::Justification::topLeft);
    }
    void resized() override {
        auto a = getLocalBounds().reduced(24); a.removeFromTop(56); wave = a.removeFromTop(130); a.removeFromTop(14);
        auto row = a.removeFromTop(144); int pw = row.getWidth() / 4;
        for (int i = 0; i < kNumSamples; ++i) pads[i].setBounds(juce::Rectangle<int>((i % 4) * pw, row.getY() + (i / 4) * 48, pw, 48).reduced(4));
        a.removeFromTop(10); loop.setBounds(a.removeFromBottom(24).removeFromLeft(200)); a.removeFromBottom(4);
        int kw = a.getWidth() / 4;
        for (int k = 0; k < 4; ++k) { auto c = a.removeFromLeft(kw); lbl[k].setBounds(c.removeFromTop(18)); knobs[k].setBounds(c.reduced(6)); }
    }
private:
    void timerCallback() override {
        int i = juce::jlimit(0, kNumSamples - 1, (int)*apvts.getRawParameterValue("instrument"));
        if (i != instr) { instr = i; repaint(wave); }
        for (int k = 0; k < kNumSamples; ++k) { bool on = k == instr;
            pads[k].setColour(juce::TextButton::buttonColourId, on ? accent : panel);
            pads[k].setColour(juce::TextButton::textColourOffId, on ? juce::Colours::black : juce::Colours::white); }
    }
    SynthZProcessor& proc; juce::AudioProcessorValueTreeState& apvts;
    const juce::Colour bg{0xff14121c}, panel{0xff23202f}, accent{0xffb48cff};
    juce::TextButton pads[kNumSamples]; juce::Slider knobs[4]; juce::Label lbl[4]; juce::ToggleButton loop;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att[4];
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAtt;
    juce::Rectangle<int> wave; int instr = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthZEditor)
};
