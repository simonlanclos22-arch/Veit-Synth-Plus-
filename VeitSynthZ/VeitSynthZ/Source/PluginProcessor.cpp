// Veit SynthZ - plays your recorded tones (unaltered) from the keyboard. JUCE VST3 / Standalone.
#include <juce_audio_processors/juce_audio_processors.h>
#include "SamplerCore.h"
#include "SampleMap.h"
#include "Editor.h"
#include <BinaryData.h>

SynthZProcessor::SynthZProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", layout()) {
    for (int i = 0; i < kNumSamples; ++i) {
        int size = 0; const char* data = BinaryData::getNamedResource(kSamples[i].resource, size);
        if (data && veit::loadWav16((const unsigned char*)data, (size_t)size, samples[i])) {
            veit::normalize(samples[i]);
            samples[i].root = kSamples[i].root; samples[i].loopStart = kSamples[i].loopStart; samples[i].loopEnd = kSamples[i].loopEnd;
        }
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout SynthZProcessor::layout() {
    using namespace juce;
    StringArray names; for (auto& s : kSamples) names.add(s.name);
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterChoice>(ParameterID{"instrument", 1}, "Instrument", names, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"gain", 1},    "Gain (dB)",   NormalisableRange<float>(-24.f, 12.f), 0.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"tune", 1},    "Tune (cents)", NormalisableRange<float>(-100.f, 100.f), 0.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"attack", 1},  "Attack (ms)", NormalisableRange<float>(1.f, 2000.f, 0.f, 0.4f), 4.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"release", 1}, "Release (ms)", NormalisableRange<float>(5.f, 5000.f, 0.f, 0.4f), 150.f));
    l.add(std::make_unique<AudioParameterBool>(ParameterID{"loop", 1}, "Loop (hold long notes)", true));
    return l;
}

void SynthZProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd; buf.clear();
    veit::Params p; p.tuneCents = *apvts.getRawParameterValue("tune"); p.attackMs = *apvts.getRawParameterValue("attack");
    p.releaseMs = *apvts.getRawParameterValue("release"); p.loop = *apvts.getRawParameterValue("loop") > 0.5f;
    const float gain = juce::Decibels::decibelsToGain((float)*apvts.getRawParameterValue("gain"));
    const int instr = juce::jlimit(0, kNumSamples - 1, (int)*apvts.getRawParameterValue("instrument"));
    auto* L = buf.getWritePointer(0); auto* R = buf.getNumChannels() > 1 ? buf.getWritePointer(1) : nullptr;
    int pos = 0;
    auto render = [&](int end) {
        for (; pos < end; ++pos) { float l = 0, r = 0;
            for (auto& v : voices) if (v.active()) { float a, b; v.process(a, b); l += a; r += b; }
            if (R) { L[pos] = l * gain; R[pos] = r * gain; } else L[pos] = 0.5f * (l + r) * gain; }
    };
    for (auto meta : midi) {
        render(meta.samplePosition);
        auto m = meta.getMessage();
        if (m.isNoteOn()) {
            veit::Voice* pick = nullptr; for (auto& v : voices) if (!v.active()) { pick = &v; break; }
            if (!pick) pick = &voices[nextSteal++ % voices.size()];
            if (samples[instr].frames() > 0) { pick->noteOn(&samples[instr], m.getNoteNumber(), m.getFloatVelocity(), p); lastInstrument = instr; }
        } else if (m.isNoteOff()) { for (auto& v : voices) if (v.active() && v.note() == m.getNoteNumber()) v.noteOff(); }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& v : voices) v.noteOff();
    }
    render(buf.getNumSamples());
}

void SynthZProcessor::prepareToPlay(double sr, int) { for (auto& v : voices) v.prepare(sr); }
juce::AudioProcessorEditor* SynthZProcessor::createEditor() { return new SynthZEditor(*this); }
void SynthZProcessor::getStateInformation(juce::MemoryBlock& d) { if (auto x = apvts.copyState().createXml()) copyXmlToBinary(*x, d); }
void SynthZProcessor::setStateInformation(const void* d, int n) { if (auto x = getXmlFromBinary(d, n)) apvts.replaceState(juce::ValueTree::fromXml(*x)); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SynthZProcessor(); }
