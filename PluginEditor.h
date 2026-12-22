#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class FLVideoEditor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    explicit FLVideoEditor(FLVideoProcessor&);
    ~FLVideoEditor() override { stopTimer(); }

    void paint(juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void load(const juce::File& f);
    static bool isVideoFile(const juce::File& f);

    FLVideoProcessor& proc;
    juce::TextButton openButton { "Open video..." };
    juce::Slider startSlider, offsetSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> startAttach, offsetAttach;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> topArea, videoArea, barArea, label1, label2;
    double tVideo = -1.0;
    double clock = 0.0, lastTick = 0.0;
    bool wasPlaying = false;
    juce::String message;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FLVideoEditor)
};
