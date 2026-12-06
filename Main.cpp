#include <JuceHeader.h>

class UMEditor;

class UMProcessor : public juce::AudioProcessor
{
public:
    UMProcessor() : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    void prepareToPlay(double sr_, int) override
    {
        sr = sr_; juce::dsp::ProcessSpec spec { sr, 512, 2 };
        filter.prepare(spec); filter.setType(juce::dsp::StateVariableTPTFilterType::lowpass); filter.setResonance(0.2f);
        reverb.prepare(spec); juce::dsp::Reverb::Parameters rp; rp.roomSize = 0.6f; rp.damping = 0.6f; rp.wetLevel = 0; rp.dryLevel = 1; reverb.setParameters(rp);
        for (auto& v : voices) v = Voice{}; rng.setSeed(juce::Random::getSystemRandom().nextInt()); lastSeed = (int)rng.getSeed(); samplesToNextStep = 0; currentDegree = 0;
    }
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "UndergroundMelody"; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; } double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {} const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override; void setStateInformation(const void* d, int s) override;

    std::atomic<float> density{0.55f}, rootNote{45.f}, bpm{78.f}, detune{8.f}, cutoff{1800.f}, noiseLevel{0.04f}, reverbMix{0.35f}, volume{0.7f};
    std::atomic<int> scaleIndex{0}, lastSeed{0};
    void regenerate() { rng.setSeed(juce::Random::getSystemRandom().nextInt()); lastSeed = (int)rng.getSeed(); samplesToNextStep = 0; currentDegree = 0; for (auto& v : voices) v = Voice{}; }

private:
    struct Voice { bool active=false, releasing=false; int note=-1, ageSamples=0, releaseSamples=0; float phase1=0, phase2=0, phaseSub=0, phaseLfo=0, velocity=1, env=0; };
    static constexpr int numVoices = 12; Voice voices[numVoices];
    juce::dsp::StateVariableTPTFilter<float> filter; juce::dsp::Reverb reverb;
    double sr = 44100.0, samplesPerStep = 0.0, samplesToNextStep = 0.0; int currentDegree = 0; juce::Random rng;

    void startNote(int note, float vel, int dur) {
        for (auto& v : voices) if (!v.active) { v = Voice{}; v.active = true; v.note = note; v.velocity = vel; v.releaseSamples = dur; v.phaseLfo = rng.nextFloat() * juce::MathConstants<float>::twoPi; return; }
    }
    static const std::vector<std::vector<int>>& scales() {
        static const std::vector<std::vector<int>> s = { {0,3,5,7,10}, {0,2,3,5,7,8,11}, {0,1,3,5,7,8,10} }; return s;
    }
};

void UMProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) {
    juce::ScopedNoDenormals nd; buf.clear(); const int n = buf.getNumSamples(); samplesPerStep = sr * 60.0 / (double)bpm.load() / 4.0;
    int consumed = 0;
    while (consumed < n) {
        int untilNext = (int)std::ceil(samplesToNextStep);
        if (untilNext <= 0) {
            if (rng.nextFloat() < density.load()) {
                const auto& sc = scales()[(size_t)juce::jlimit(0,2,scaleIndex.load())];
                int step = rng.nextInt(5) - 2; currentDegree = juce::jlimit(0, (int)sc.size()-1, currentDegree + step);
                int oct = (rng.nextFloat() < 0.1f) ? (rng.nextBool() ? 12 : -12) : 0;
                int note = juce::jlimit(21, 100, (int)rootNote.load() + sc[(size_t)currentDegree] + oct);
                int dur = (int)(samplesPerStep * (rng.nextFloat() * 1.5f + 0.5f));
                startNote(note, 0.55f + rng.nextFloat() * 0.35f, dur);
            }
            samplesToNextStep += samplesPerStep * (1.0 + rng.nextDouble() * 0.04 - 0.02);
        }
        int chunk = juce::jmin(n - consumed, juce::jmax(1, untilNext)); samplesToNextStep -= chunk; consumed += chunk;
    }
    float* L = buf.getWritePointer(0); float* R = buf.getNumChannels() > 1 ? buf.getWritePointer(1) : L;
    const float dC = detune.load(), twoPi = juce::MathConstants<float>::twoPi, pi = juce::MathConstants<float>::pi;
    filter.setCutoffFrequency(juce::jlimit(200.f, 12000.f, cutoff.load()));
    for (int i = 0; i < n; ++i) {
        float mix = 0;
        for (auto& v : voices) {
            if (!v.active) continue; float f = 440.f * std::pow(2.f, (v.note - 69) / 12.f);
            v.phase1 += twoPi * f * std::pow(2.f, dC/1200.f) / (float)sr; v.phase2 += twoPi * f * std::pow(2.f, -dC/1200.f) / (float)sr;
            v.phaseSub += twoPi * (f*0.5f) / (float)sr; v.phaseLfo += twoPi * 0.3f / (float)sr;
            if (v.phase1 > twoPi) v.phase1 -= twoPi; if (v.phase2 > twoPi) v.phase2 -= twoPi; if (v.phaseSub > twoPi) v.phaseSub -= twoPi;
            float s = ((v.phase1/pi - 1) + (v.phase2/pi - 1)) * 0.35f * (1 + 0.003f * std::sin(v.phaseLfo)) + std::sin(v.phaseSub) * 0.5f;
            if (!v.releasing) { v.env = juce::jmin(1.f, v.env + 1.f/(0.01f*(float)sr)); if (++v.ageSamples >= v.releaseSamples) v.releasing = true; }
            else { v.env -= 1.f/(0.4f*(float)sr); if (v.env <= 0) { v.active = false; continue; } }
            mix += s * v.env * v.velocity;
        }
        mix = mix * 0.15f + (rng.nextFloat()*2-1) * noiseLevel.load(); L[i] = R[i] = filter.processSample(0, mix);
    }
    juce::AudioBuffer<float> wet(buf.getNumChannels(), n); wet.makeCopyOf(buf);
    juce::dsp::AudioBlock<float> wb(wet); juce::dsp::ProcessContextReplacing<float> wc(wb); reverb.process(wc);
    float w = reverbMix.load(); buf.applyGain(1.f - w);
    for (int ch = 0; ch < buf.getNumChannels(); ++ch) buf.addFrom(ch, 0, wet, ch, 0, n, w);
    buf.applyGain(volume.load());
}

void UMProcessor::getStateInformation(juce::MemoryBlock& d) {
    juce::ValueTree s("UM"); s.setProperty("density",(double)density,nullptr); s.setProperty("root",(double)rootNote,nullptr);
    s.setProperty("bpm",(double)bpm,nullptr); s.setProperty("detune",(double)detune,nullptr); s.setProperty("cutoff",(double)cutoff,nullptr);
    s.setProperty("noise",(double)noiseLevel,nullptr); s.setProperty("reverb",(double)reverbMix,nullptr); s.setProperty("vol",(double)volume,nullptr);
    s.setProperty("scale",scaleIndex.load(),nullptr); juce::MemoryOutputStream mos(d, false); s.writeToStream(mos);
}
void UMProcessor::setStateInformation(const void* d, int sz) {
    auto s = juce::ValueTree::readFromData(d, (size_t)sz); if (!s.isValid()) return;
    density=(float)(double)s.getProperty("density",0.55); rootNote=(float)(double)s.getProperty("root",45.0);
    bpm=(float)(double)s.getProperty("bpm",78.0); detune=(float)(double)s.getProperty("detune",8.0);
    cutoff=(float)(double)s.getProperty("cutoff",1800.0); noiseLevel=(float)(double)s.getProperty("noise",0.04);
    reverbMix=(float)(double)s.getProperty("reverb",0.35); volume=(float)(double)s.getProperty("vol",0.7); scaleIndex=(int)s.getProperty("scale",0);
}

class UMEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    UMEditor(UMProcessor& p) : AudioProcessorEditor(&p), proc(p) {
        auto addKnob = [&](juce::Slider& s, double mn, double mx, double st, double def, std::atomic<float>& target) {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            s.setRange(mn, mx, st); s.setValue(def); addAndMakeVisible(s); s.onValueChange = [&s, &target] { target = (float)s.getValue(); };
        };
        addKnob(densityS, 0, 1, 0.01, proc.density, proc.density); addKnob(rootS, 30, 60, 1, proc.rootNote, proc.rootNote);
        addKnob(bpmS, 60, 100, 1, proc.bpm, proc.bpm); addKnob(detuneS, 0, 30, 0.1, proc.detune, proc.detune);
        addKnob(cutoffS, 200, 8000, 1, proc.cutoff, proc.cutoff); addKnob(noiseS, 0, 0.15, 0.001, proc.noiseLevel, proc.noiseLevel);
        addKnob(reverbS, 0, 1, 0.01, proc.reverbMix, proc.reverbMix); addKnob(volS, 0, 1, 0.01, proc.volume, proc.volume);
        scaleBox.addItemList({"Minor Pentatonic","Harmonic Minor","Phrygian"}, 1); scaleBox.setSelectedId(proc.scaleIndex.load()+1);
        scaleBox.onChange = [this] { proc.scaleIndex = scaleBox.getSelectedId()-1; }; addAndMakeVisible(scaleBox);
        regenBtn.onClick = [this] { proc.regenerate(); }; addAndMakeVisible(regenBtn);
        seedLabel.setJustificationType(juce::Justification::centred); addAndMakeVisible(seedLabel); setSize(560, 420); startTimerHz(15);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff1a1612)); g.setColour(juce::Colour(0xffe8d6b0)); g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
        g.drawText("UNDERGROUND MELODY", getLocalBounds().removeFromTop(40), juce::Justification::centred, false);
        g.setFont(juce::FontOptions(11.0f)); g.setColour(juce::Colour(0xffa09070));
        g.drawText("dusty · detuned · minor", getLocalBounds().removeFromTop(60).withTrimmedTop(30), juce::Justification::centred, false);
    }
    void resized() override {
        auto r = getLocalBounds().withTrimmedTop(70).reduced(12); auto top = r.removeFromTop(60);
        regenBtn.setBounds(top.removeFromLeft(180).reduced(4)); scaleBox.setBounds(top.removeFromLeft(180).reduced(4)); seedLabel.setBounds(top.reduced(4));
        r.removeFromTop(10); juce::Slider* k[] = { &densityS,&rootS,&bpmS,&detuneS,&cutoffS,&noiseS,&reverbS,&volS };
        int cols = 4, kw = r.getWidth()/cols, kh = r.getHeight()/2;
        for (int i = 0; i < 8; ++i) k[i]->setBounds(r.getX()+(i%cols)*kw, r.getY()+(i/cols)*kh, kw, kh);
    }
private:
    void timerCallback() override { seedLabel.setText("seed " + juce::String(proc.lastSeed.load()), juce::dontSendNotification); }
    UMProcessor& proc; juce::Slider densityS, rootS, bpmS, detuneS, cutoffS, noiseS, reverbS, volS;
    juce::ComboBox scaleBox; juce::TextButton regenBtn { "NEW MELODY" }; juce::Label seedLabel;
};

juce::AudioProcessorEditor* UMProcessor::createEditor() { return new UMEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new UMProcessor(); }
