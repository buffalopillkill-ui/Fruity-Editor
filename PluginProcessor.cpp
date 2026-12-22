#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout FLVideoProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "offset", 1 }, "Sync offset (ms)",
        juce::NormalisableRange<float>(-1000.0f, 1000.0f, 1.0f), 0.0f));
    return layout;
}

FLVideoProcessor::FLVideoProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout())
{
}

bool FLVideoProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void FLVideoProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    buffer.clear(); // silent: FL Studio keeps doing all the audio

    if (auto* ph = getPlayHead())
    {
        auto posOpt = ph->getPosition();
        if (posOpt.hasValue())
        {
            const auto& pos = *posOpt;
            double secs = 0.0;
            bool have = false;

            auto ts = pos.getTimeInSeconds();
            if (ts.hasValue()) { secs = *ts; have = true; }
            else
            {
                auto ppq = pos.getPpqPosition();
                auto bpm = pos.getBpm();
                if (ppq.hasValue() && bpm.hasValue() && *bpm > 0.0)
                {
                    secs = *ppq * 60.0 / *bpm;
                    have = true;
                }
            }

            if (have)
            {
                hostSeconds = secs;
                hostStamp = juce::Time::getMillisecondCounterHiRes();
                hostValid = true;
            }
            hostPlaying = pos.getIsPlaying();
        }
    }
}

bool FLVideoProcessor::ensureDecoder(const juce::File& f)
{
    const auto path = f.getFullPathName();
    if (decoders.count(path) > 0) return true;
    auto d = std::make_unique<VideoDecoder>();
    if (!d->open(f)) return false;
    decoders[path] = std::move(d);
    return true;
}

VideoDecoder* FLVideoProcessor::getDecoder(const juce::String& path)
{
    auto it = decoders.find(path);
    return it == decoders.end() ? nullptr : it->second.get();
}

double FLVideoProcessor::sourceDuration(const juce::String& path)
{
    if (auto* d = getDecoder(path)) return d->getDuration();
    return 1.0e9;
}

bool FLVideoProcessor::importVideo(const juce::File& f, double atTime)
{
    if (!ensureDecoder(f)) return false;
    const auto path = f.getFullPathName();
    const double dur = getDecoder(path)->getDuration();
    if (dur <= 0.0) return false;

    double start = juce::jmax(0.0, atTime);
    for (auto& c : timeline.clips)
        if (start < c.end() && start + dur > c.start) { start = timeline.totalEnd(); break; }

    Clip c;
    c.file = path;
    c.srcIn = 0.0;
    c.srcOut = dur;
    c.start = start;
    timeline.pushUndo();
    timeline.selectedId = timeline.addClip(c);
    return true;
}

juce::AudioProcessorEditor* FLVideoProcessor::createEditor()
{
    return new FLVideoEditor(*this);
}

void FLVideoProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto old = state.getChildWithName("CLIPS");
    if (old.isValid()) state.removeChild(old, nullptr);

    juce::ValueTree clips("CLIPS");
    for (auto& c : timeline.clips)
    {
        juce::ValueTree v("CLIP");
        v.setProperty("file", c.file, nullptr);
        v.setProperty("srcIn", c.srcIn, nullptr);
        v.setProperty("srcOut", c.srcOut, nullptr);
        v.setProperty("start", c.start, nullptr);
        v.setProperty("freezeAt", c.freezeAt, nullptr);
        v.setProperty("freeze", c.freeze ? 1 : 0, nullptr);
        clips.addChild(v, -1, nullptr);
    }
    state.addChild(clips, -1, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void FLVideoProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;

    apvts.replaceState(juce::ValueTree::fromXml(*xml));
    auto clips = apvts.state.getChildWithName("CLIPS");
    timeline = TimelineModel();
    if (clips.isValid())
    {
        for (int i = 0; i < clips.getNumChildren(); ++i)
        {
            auto v = clips.getChild(i);
            Clip c;
            c.file = v.getProperty("file").toString();
            c.srcIn = (double) v.getProperty("srcIn");
            c.srcOut = (double) v.getProperty("srcOut");
            c.start = (double) v.getProperty("start");
            c.freezeAt = (double) v.getProperty("freezeAt");
            c.freeze = (int) v.getProperty("freeze") != 0;
            ensureDecoder(juce::File(c.file));
            timeline.addClip(c);
        }
        apvts.state.removeChild(clips, nullptr);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FLVideoProcessor();
}
