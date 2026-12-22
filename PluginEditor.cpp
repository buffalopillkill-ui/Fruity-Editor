#include "PluginEditor.h"

static juce::String fmtTime(double s)
{
    const bool neg = s < 0.0;
    s = std::abs(s);
    const int m = (int) (s / 60.0);
    const double sec = s - m * 60.0;
    return (neg ? "-" : "") + juce::String::formatted("%d:%05.2f", m, sec);
}

FLVideoEditor::FLVideoEditor(FLVideoProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    setSize(960, 620);
    setResizable(true, true);
    setResizeLimits(640, 440, 2200, 1400);

    addAndMakeVisible(openButton);
    for (auto* s : { &startSlider, &offsetSlider })
    {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 90, 22);
        addAndMakeVisible(*s);
    }
    startSlider.setTextValueSuffix(" s");
    offsetSlider.setTextValueSuffix(" ms");

    startAttach  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, "start", startSlider);
    offsetAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, "offset", offsetSlider);

    openButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser>("Choose a video", juce::File(),
                                                      "*.mp4;*.mov;*.avi;*.mkv;*.m4v;*.webm");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 const auto f = fc.getResult();
                                 if (f.existsAsFile()) load(f);
                             });
    };

    startTimerHz(60);
}

bool FLVideoEditor::isVideoFile(const juce::File& f)
{
    return f.hasFileExtension("mp4;mov;avi;mkv;m4v;webm");
}

bool FLVideoEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1 && isVideoFile(juce::File(files[0]));
}

void FLVideoEditor::filesDropped(const juce::StringArray& files, int, int)
{
    if (files.size() > 0) load(juce::File(files[0]));
}

void FLVideoEditor::load(const juce::File& f)
{
    message = proc.loadVideo(f) ? juce::String() : juce::String("Couldn't open that video file.");
    repaint();
}

void FLVideoEditor::resized()
{
    auto r = getLocalBounds().reduced(12);
    topArea = r.removeFromTop(34);
    openButton.setBounds(topArea.removeFromLeft(130));
    topArea = topArea.reduced(12, 0);

    auto bottom = r.removeFromBottom(66);
    auto row1 = bottom.removeFromTop(30);
    bottom.removeFromTop(6);
    auto row2 = bottom;
    label1 = row1.removeFromLeft(170);
    startSlider.setBounds(row1);
    label2 = row2.removeFromLeft(170);
    offsetSlider.setBounds(row2);

    r.removeFromBottom(8);
    barArea = r.removeFromBottom(26);
    r.removeFromBottom(8);
    r.removeFromTop(8);
    videoArea = r;
}

void FLVideoEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit(0.0, 0.1, (now - lastTick) / 1000.0);
    lastTick = now;

    if (!proc.hostValid.load())
    {
        tVideo = -1.0;
    }
    else
    {
        const bool playing = proc.hostPlaying.load();
        const double age = juce::jlimit(0.0, 0.1, (now - proc.hostStamp.load()) / 1000.0);
        const double hostNow = proc.hostSeconds.load() + (playing ? age : 0.0);

        // While playing, run our own smooth clock and only nudge it toward FL's position.
        // (FL reports the playhead in small jumps; following them directly made frames stutter.)
        if (!playing || !wasPlaying || std::abs(hostNow - clock) > 0.15)
            clock = hostNow;
        else
        {
            clock += dt;
            clock += (hostNow - clock) * 0.1;
        }
        wasPlaying = playing;

        const double start  = (double) *proc.apvts.getRawParameterValue("start");
        const double offset = (double) *proc.apvts.getRawParameterValue("offset");
        tVideo = clock - start + offset / 1000.0;
    }

    if (proc.decoder.isOpen())
        proc.decoder.setTarget((tVideo >= 0.0 && tVideo <= proc.decoder.getDuration()) ? tVideo : -1.0);
    repaint();
}

void FLVideoEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1b1b22));

    // top status line
    g.setColour(juce::Colours::lightgrey);
    g.setFont(juce::Font(juce::FontOptions(15.0f)));
    juce::String hostText = proc.hostValid.load()
        ? (proc.hostPlaying.load() ? "FL: playing " : "FL: stopped ") + fmtTime(proc.hostSeconds.load())
        : juce::String("Waiting for FL Studio... press play");
    const juce::String name = proc.getVideoFile().existsAsFile() ? proc.getVideoFile().getFileName()
                                                                 : juce::String("No video loaded");
    g.drawText(name, topArea.withTrimmedRight(260), juce::Justification::centredLeft, true);
    g.drawText(hostText, topArea.removeFromRight(260), juce::Justification::centredRight, true);

    // video
    g.setColour(juce::Colours::black);
    g.fillRect(videoArea);
    g.setColour(juce::Colours::grey);
    auto& dec = proc.decoder;
    if (!dec.isOpen())
    {
        g.drawText(message.isNotEmpty() ? message : "Click \"Open video...\" or drop a video file here",
                   videoArea, juce::Justification::centred);
    }
    else if (tVideo >= 0.0 && tVideo <= dec.getDuration())
    {
        const auto img = dec.getFrame();
        if (img.isValid())
        {
            g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
            g.drawImage(img, videoArea.toFloat(), juce::RectanglePlacement::centred);
        }
    }
    else
    {
        g.drawText("No video at this point of the FL timeline", videoArea, juce::Justification::centred);
    }

    // position bar
    g.setColour(juce::Colour(0xff2a2a33));
    g.fillRoundedRectangle(barArea.toFloat(), 5.0f);
    if (dec.isOpen() && dec.getDuration() > 0.0)
    {
        const double frac = juce::jlimit(0.0, 1.0, tVideo / dec.getDuration());
        g.setColour(juce::Colour(0xff2e7d32));
        g.fillRoundedRectangle(barArea.toFloat().withWidth((float) (barArea.getWidth() * frac)), 5.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(14.0f)));
        g.drawText(fmtTime(juce::jmax(0.0, tVideo)) + " / " + fmtTime(dec.getDuration()),
                   barArea, juce::Justification::centred);
    }

    g.setColour(juce::Colours::lightgrey);
    g.setFont(juce::Font(juce::FontOptions(15.0f)));
    g.drawText("Video starts at (FL time)", label1, juce::Justification::centredLeft);
    g.drawText("Sync offset", label2, juce::Justification::centredLeft);
}
