#include "PluginEditor.h"

FLVideoEditor::FLVideoEditor(FLVideoProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    setSize(1100, 760);
    setResizable(true, true);
    setResizeLimits(900, 560, 2400, 1400);

    for (auto* b : { &importBtn, &splitBtn, &deleteBtn, &copyBtn, &pasteBtn, &freezeBtn,
                     &undoBtn, &redoBtn, &zoomOutBtn, &zoomInBtn, &fitBtn })
    {
        b->setWantsKeyboardFocus(false);
        b->setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    rippleBtn.setWantsKeyboardFocus(false);
    rippleBtn.setMouseClickGrabsKeyboardFocus(false);
    addAndMakeVisible(rippleBtn);
    addAndMakeVisible(timelineView);

    offsetSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    offsetSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 90, 22);
    offsetSlider.setTextValueSuffix(" ms");
    addAndMakeVisible(offsetSlider);
    offsetAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, "offset", offsetSlider);

    importBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser>("Choose video(s)", juce::File(),
                                                      "*.mp4;*.mov;*.avi;*.mkv;*.m4v;*.webm");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::canSelectMultipleItems,
                             [this](const juce::FileChooser& fc) { importFiles(fc.getResults()); });
    };
    splitBtn.onClick = [this] { doSplit(); };
    deleteBtn.onClick = [this] { doDelete(); };
    copyBtn.onClick = [this] { doCopy(); };
    pasteBtn.onClick = [this] { doPaste(); };
    freezeBtn.onClick = [this] { doFreeze(); };
    undoBtn.onClick = [this] { doUndo(); };
    redoBtn.onClick = [this] { doRedo(); };
    zoomOutBtn.onClick = [this]
    {
        timelineView.zoomBy(0.7, timelineView.playhead >= 0.0 ? timelineView.playhead : timelineView.getViewStart());
    };
    zoomInBtn.onClick = [this]
    {
        timelineView.zoomBy(1.4, timelineView.playhead >= 0.0 ? timelineView.playhead : timelineView.getViewStart());
    };
    fitBtn.onClick = [this] { timelineView.fitAll(); };
    timelineView.onKey = [this](const juce::KeyPress& k) { return handleKey(k); };

    startTimerHz(60);
}

bool FLVideoEditor::isVideoFile(const juce::File& f)
{
    return f.hasFileExtension("mp4;mov;avi;mkv;m4v;webm");
}

bool FLVideoEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (auto& f : files) if (isVideoFile(juce::File(f))) return true;
    return false;
}

void FLVideoEditor::filesDropped(const juce::StringArray& files, int, int)
{
    juce::Array<juce::File> list;
    for (auto& f : files) list.add(juce::File(f));
    importFiles(list);
}

void FLVideoEditor::importFiles(const juce::Array<juce::File>& files)
{
    message = {};
    for (auto& f : files)
    {
        if (!f.existsAsFile()) continue;
        if (!proc.importVideo(f, timelineView.playhead >= 0.0 ? timelineView.playhead : 0.0))
            message = "Couldn't open " + f.getFileName();
    }
    timelineView.repaint();
}

bool FLVideoEditor::havePlayhead()
{
    if (timelineView.playhead >= 0.0) return true;
    message = "Waiting for the FL Studio playhead - press play once.";
    return false;
}

void FLVideoEditor::doSplit()
{
    if (!havePlayhead()) return;
    message = proc.timeline.splitAt(timelineView.playhead) ? juce::String()
                                                            : juce::String("Put the playhead inside a clip to split it.");
    timelineView.repaint();
}
void FLVideoEditor::doDelete() { proc.timeline.deleteSelected(rippleBtn.getToggleState()); timelineView.repaint(); }
void FLVideoEditor::doCopy()   { proc.timeline.copySelected(); }
void FLVideoEditor::doPaste()  { if (havePlayhead()) { proc.timeline.paste(timelineView.playhead); message = {}; } timelineView.repaint(); }
void FLVideoEditor::doUndo()   { proc.timeline.undo(); timelineView.repaint(); }
void FLVideoEditor::doRedo()   { proc.timeline.redo(); timelineView.repaint(); }

void FLVideoEditor::doFreeze()
{
    if (havePlayhead())
    {
        message = proc.timeline.insertFreeze(timelineView.playhead, 2.0) ? juce::String()
                                                                          : juce::String("Put the playhead inside a clip to freeze a frame.");
    }
    timelineView.repaint();
}

bool FLVideoEditor::handleKey(const juce::KeyPress& k)
{
    using KP = juce::KeyPress;
    using MF = juce::ModifierKeys;
    if (k == KP('s', MF::noModifiers, 0)) { doSplit(); return true; }
    if (k == KP('f', MF::noModifiers, 0)) { doFreeze(); return true; }
    if (k == KP::deleteKey || k == KP::backspaceKey) { doDelete(); return true; }
    if (k == KP('c', MF::commandModifier, 0)) { doCopy(); return true; }
    if (k == KP('v', MF::commandModifier, 0)) { doPaste(); return true; }
    if (k == KP('z', MF::commandModifier, 0)) { doUndo(); return true; }
    if (k == KP('y', MF::commandModifier, 0) || k == KP('z', MF::commandModifier | MF::shiftModifier, 0)) { doRedo(); return true; }
    return false;
}

void FLVideoEditor::resized()
{
    auto r = getLocalBounds().reduced(10);
    toolbarArea = r.removeFromTop(32);
    auto t = toolbarArea;
    auto place = [&t](juce::Component& c, int w) { c.setBounds(t.removeFromLeft(w)); t.removeFromLeft(6); };
    place(importBtn, 80); place(splitBtn, 66); place(deleteBtn, 66); place(rippleBtn, 120);
    place(copyBtn, 60); place(pasteBtn, 60); place(freezeBtn, 70);
    place(undoBtn, 60); place(redoBtn, 60);
    place(zoomOutBtn, 36); place(zoomInBtn, 36); place(fitBtn, 46);

    r.removeFromTop(4);
    statusArea = r.removeFromTop(22);

    auto bottom = r.removeFromBottom(30);
    labelArea = bottom.removeFromLeft(150);
    offsetSlider.setBounds(bottom);
    r.removeFromBottom(6);
    timelineView.setBounds(r.removeFromBottom(150));
    r.removeFromBottom(6);
    videoArea = r;
}

void FLVideoEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit(0.0, 0.1, (now - lastTick) / 1000.0);
    lastTick = now;

    if (!proc.hostValid.load())
    {
        tPic = -1.0;
        timelineView.playhead = -1.0;
    }
    else
    {
        const bool playing = proc.hostPlaying.load();
        const double age = juce::jlimit(0.0, 0.1, (now - proc.hostStamp.load()) / 1000.0);
        const double hostNow = proc.hostSeconds.load() + (playing ? age : 0.0);

        // own smooth clock while playing, gently pulled toward FL's reported position
        if (!playing || !wasPlaying || std::abs(hostNow - clock) > 0.15)
            clock = hostNow;
        else
        {
            clock += dt;
            clock += (hostNow - clock) * 0.1;
        }
        wasPlaying = playing;

        timelineView.playhead = clock;
        tPic = clock + (double) *proc.apvts.getRawParameterValue("offset") / 1000.0;
        if (playing) timelineView.follow(clock);
    }

    if (const Clip* c = proc.timeline.clipAt(tPic))
        if (auto* d = proc.getDecoder(c->file))
            if (tPic >= 0.0) d->setTarget(c->sourceTimeAt(tPic));

    timelineView.repaint();
    repaint(videoArea.getUnion(statusArea));
}

void FLVideoEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1b1b22));

    // status line
    g.setColour(juce::Colours::lightgrey);
    g.setFont(juce::Font(juce::FontOptions(14.0f)));
    juce::String host = proc.hostValid.load()
        ? (proc.hostPlaying.load() ? "FL: playing " : "FL: stopped ") + fmtTime(proc.hostSeconds.load())
        : juce::String("Waiting for FL Studio... press play");
    g.drawText(message.isNotEmpty() ? message : juce::String("S = split   F = freeze   Del = delete   Ctrl+C / V = copy / paste   Ctrl+Z = undo   Wheel = zoom"),
               statusArea.withTrimmedRight(230), juce::Justification::centredLeft, true);
    g.drawText(host, statusArea.removeFromRight(230), juce::Justification::centredRight, true);

    // preview
    g.setColour(juce::Colours::black);
    g.fillRect(videoArea);
    g.setColour(juce::Colours::grey);
    if (proc.timeline.clips.empty())
    {
        g.drawText("Click Import or drop a video file here", videoArea, juce::Justification::centred);
    }
    else if (const Clip* c = proc.timeline.clipAt(tPic); c != nullptr && tPic >= 0.0)
    {
        if (auto* d = proc.getDecoder(c->file))
        {
            const auto img = d->getFrame();
            if (img.isValid())
            {
                g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
                g.drawImage(img, videoArea.toFloat(), juce::RectanglePlacement::centred);
            }
        }
        else
            g.drawText("Missing file: " + juce::File(c->file).getFileName(), videoArea, juce::Justification::centred);
    }
    else
    {
        g.drawText("No clip at the playhead", videoArea, juce::Justification::centred);
    }

    g.setColour(juce::Colours::lightgrey);
    g.drawText("Sync offset (picture)", labelArea, juce::Justification::centredLeft);
}
