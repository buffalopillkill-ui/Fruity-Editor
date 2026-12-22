#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout FLVideoProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "start", 1 }, "Video start (s)",
        juce::NormalisableRange<float>(0.0f, 1800.0f, 0.01f, 0.4f), 0.0f));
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

bool FLVideoProcessor::loadVideo(const juce::File& f)
{
    if (!decoder.open(f)) return false;
    videoFile = f;
    apvts.state.setProperty("videoPath", f.getFullPathName(), nullptr);
    return true;
}

juce::AudioProcessorEditor* FLVideoProcessor::createEditor()
{
    return new FLVideoEditor(*this);
}

void FLVideoProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("videoPath", videoFile.getFullPathName(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void FLVideoProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (xml->hasTagName(apvts.state.getType()))
        {
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
            const juce::File f(apvts.state.getProperty("videoPath").toString());
            if (f.existsAsFile()) loadVideo(f);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FLVideoProcessor();
}
