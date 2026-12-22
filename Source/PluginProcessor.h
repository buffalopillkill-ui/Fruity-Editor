#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "VideoDecoder.h"

class FLVideoProcessor : public juce::AudioProcessor
{
public:
    FLVideoProcessor();
    ~FLVideoProcessor() override = default;

    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "FL Video Panel"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    bool loadVideo(const juce::File& f);
    juce::File getVideoFile() const { return videoFile; }

    juce::AudioProcessorValueTreeState apvts;
    VideoDecoder decoder;

    // Latest playhead info from FL Studio (written on the audio thread)
    std::atomic<double> hostSeconds { 0.0 };
    std::atomic<double> hostStamp { 0.0 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> hostValid { false };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::File videoFile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FLVideoProcessor)
};
