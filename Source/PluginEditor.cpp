#include "PluginEditor.h"

FLVideoEditor::FLVideoEditor(FLVideoProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    setSize(1100, 760);
    setResizable(true, true);
    setResizeLimits(900, 560, 2400, 1400);

    for (auto* b : { &importBtn, &splitBtn, &deleteBtn, &copyBtn, &pasteBtn, &freezeBtn,
                     &undoBtn, &redoBtn, &exportBtn, &zoomOutBtn, &zoomInBtn, &fitBtn })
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
    exportBtn.onClick = [this]
    {
        if (proc.exporter.isBusy()) { proc.exporter.cancel(); return; }
        if (proc.timeline.clips.empty()) { message = "Import a video first."; repaint(); return; }
        message = "Pick the audio you exported from FL Studio (File > Export > WAV, whole song).";
        repaint();
        chooser = std::make_unique<juce::FileChooser>("Choose the audio exported from FL Studio", juce::File(),
                                                      "*.wav;*.mp3;*.flac;*.ogg;*.m4a");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 const auto audio = fc.getResult();
                                 if (!audio.existsAsFile()) return;
                                 chooser2 = std::make_unique<juce::FileChooser>("Save the video as", audio.getSiblingFile("My video.mp4"), "*.mp4");
                                 chooser2->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                                           | juce::FileBrowserComponent::warnAboutOverwriting,
                                                       [this, audio](const juce::FileChooser& fc2)
                                                       {
                                                           const auto out = fc2.getResult();
                                                           if (out != juce::File()) startExport(audio, out.withFileExtension("mp4"));
                                                       });
                             });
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

void FLVideoEditor::startExport(const juce::File& audio, const juce::File& out)
{
    auto& tl = proc.timeline;
    const auto ffmpeg = Exporter::findFfmpeg();
    if (!ffmpeg.existsAsFile())
    {
        message = "ffmpeg.exe not found next to the plugin - use the newest build (see README).";
        return;
    }

    std::vector<double> bounds;
    const Clip* first = nullptr;
    for (auto& c : tl.clips)
    {
        if (proc.getDecoder(c.file) == nullptr)
        {
            message = "Missing source file: " + juce::File(c.file).getFileName();
            return;
        }
        bounds.push_back(c.start);
        bounds.push_back(c.end());
        if (first == nullptr || c.start < first->start) first = &c;
    }
    if (first == nullptr) return;
    std::sort(bounds.begin(), bounds.end());

    auto* d0 = proc.getDecoder(first->file);
    int W = d0->getWidth(), H = d0->getHeight();
    double F = juce::jlimit(1.0, 120.0, std::round(d0->getFps() * 100.0) / 100.0);
    if (W > 1920) { H = H * 1920 / W; W = 1920; }
    W &= ~1; H &= ~1;
    if (W < 2 || H < 2) { message = "Couldn't read the video size."; return; }

    const double rangeStart = bounds.front(), rangeEnd = bounds.back();
    const auto q = [](const juce::String& s) { return "\"" + s + "\""; };
    const juce::String size = juce::String(W) + ":" + juce::String(H);

    juce::String inputs, filter, labels;
    int nSeg = 0, nIn = 0;
    for (size_t i = 0; i + 1 < bounds.size(); ++i)
    {
        const double a = bounds[i], b = bounds[i + 1];
        const int fa = (int) std::llround((a - rangeStart) * F), fb = (int) std::llround((b - rangeStart) * F);
        const int N = fb - fa;
        if (N <= 0) continue;
        const double D = N / F;
        const juce::String label = "v" + juce::String(nSeg);

        if (const Clip* c = tl.clipAt((a + b) / 2.0))
        {
            inputs << " -ss " << juce::String(c->sourceTimeAt(a), 6)
                   << " -t " << juce::String(c->freeze ? 1.0 : D + 0.25, 6)
                   << " -i " << q(c->file);
            juce::String chain = "setpts=PTS-STARTPTS,fps=fps=" + juce::String(F, 3);
            if (c->freeze) chain << ",trim=end_frame=1,setpts=PTS-STARTPTS";
            chain << ",tpad=stop_mode=clone:stop_duration=" << juce::String(D + 1.0, 3)
                  << ",trim=end_frame=" << juce::String(N) << ",setpts=PTS-STARTPTS"
                  << ",scale=" << size << ":force_original_aspect_ratio=decrease"
                  << ",pad=" << size << ":(ow-iw)/2:(oh-ih)/2,setsar=1,format=yuv420p";
            filter << "[" << juce::String(nIn++) << ":v]" << chain << "[" << label << "];\n";
        }
        else
        {
            filter << "color=c=black:s=" << juce::String(W) << "x" << juce::String(H) << ":r=" << juce::String(F, 3)
                   << ",trim=end_frame=" << juce::String(N) << ",setpts=PTS-STARTPTS,format=yuv420p[" << label << "];\n";
        }
        labels << "[" << label << "]";
        ++nSeg;
    }
    if (nSeg == 0) { message = "Nothing to export."; return; }
    filter << labels << "concat=n=" << juce::String(nSeg) << ":v=1:a=0[vout]";

    const double seconds = std::llround((rangeEnd - rangeStart) * F) / F;
    const auto filterFile = juce::File::createTempFile(".txt");

    const juce::String cmd = q(ffmpeg.getFullPathName()) + " -y -hide_banner -nostats -progress pipe:1" + inputs
        + " -ss " + juce::String(rangeStart, 6) + " -i " + q(audio.getFullPathName())
        + " -/filter_complex " + q(filterFile.getFullPathName())
        + " -map [vout] -map " + juce::String(nIn) + ":a:0"
        + " -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p -c:a aac -b:a 320k"
        + " -t " + juce::String(seconds, 3) + " " + q(out.getFullPathName());

    message = "Exporting...";
    proc.exporter.start(cmd, filter, filterFile, seconds, out);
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
    place(undoBtn, 60); place(redoBtn, 60); place(exportBtn, 110);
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

    auto& ex = proc.exporter;
    if (ex.isBusy())
        message = "Exporting video... " + juce::String((int) (ex.getProgress() * 100.0)) + "%";
    else if (lastExportBusy)
        message = ex.getMessage();
    exportBtn.setButtonText(ex.isBusy() ? "Cancel export" : "Export");
    lastExportBusy = ex.isBusy();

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
