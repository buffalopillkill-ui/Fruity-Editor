#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "TimelineView.h"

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
    void importFiles(const juce::Array<juce::File>& files);
    bool handleKey(const juce::KeyPress& k);
    void doSplit();
    void doDelete();
    void doCopy();
    void doPaste();
    void doFreeze();
    void doUndo();
    void doRedo();
    void startExport(const juce::File& audio, const juce::File& out);
    bool havePlayhead();
    static bool isVideoFile(const juce::File& f);

    FLVideoProcessor& proc;
    TimelineView timelineView { proc };

    juce::TextButton importBtn { "Import" }, splitBtn { "Split" }, deleteBtn { "Delete" },
                     copyBtn { "Copy" }, pasteBtn { "Paste" }, freezeBtn { "Freeze" },
                     undoBtn { "Undo" }, redoBtn { "Redo" }, exportBtn { "Export" },
                     zoomOutBtn { "-" }, zoomInBtn { "+" }, fitBtn { "Fit" };
    juce::ToggleButton rippleBtn { "Ripple delete" };
    juce::Slider offsetSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> offsetAttach;
    std::unique_ptr<juce::FileChooser> chooser, chooser2;
    bool lastExportBusy = false;

    juce::Rectangle<int> toolbarArea, statusArea, videoArea, labelArea;
    double tPic = -1.0;       // time used to pick the picture (FL time + sync offset)
    double clock = 0.0, lastTick = 0.0;
    bool wasPlaying = false;
    juce::String message;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FLVideoEditor)
};
