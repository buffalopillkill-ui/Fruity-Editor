#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <string>

// Runs ffmpeg.exe in the background to render the edited timeline + FL audio into an mp4.
class Exporter : private juce::Thread
{
public:
    enum class State { Idle, Working, Done, Failed };

    Exporter() : juce::Thread("Exporter") {}
    ~Exporter() override
    {
        cancel();
        stopThread(8000);
    }

    static juce::File findFfmpeg()
    {
        auto f = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                     .getParentDirectory().getChildFile("ffmpeg.exe");
        if (f.existsAsFile()) return f;
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("YTImporter").getChildFile("bin").getChildFile("ffmpeg.exe");
    }

    void start(const juce::String& cmd, const juce::String& filter, const juce::File& filterFileToUse,
               double seconds, const juce::File& out)
    {
        if (isThreadRunning()) return;
        command = cmd;
        filterText = filter;
        filterFile = filterFileToUse;
        totalSeconds = juce::jmax(0.1, seconds);
        outFile = out;
        progress = 0.0;
        cancelled = false;
        state = State::Working;
        setMessage("Starting export...");
        startThread();
    }

    void cancel()
    {
        cancelled = true;
        const juce::ScopedLock sl(lock);
        if (active != nullptr) active->kill();
    }

    bool isBusy() const { return state.load() == State::Working; }
    State getState() const { return state.load(); }
    double getProgress() const { return progress.load(); }
    juce::String getMessage() const { const juce::ScopedLock sl(lock); return message; }

private:
    void setMessage(const juce::String& m) { const juce::ScopedLock sl(lock); message = m; }
    void fail(const juce::String& m) { setMessage(m); state = State::Failed; }

    void run() override
    {
        if (!filterFile.replaceWithText(filterText))
        {
            fail("Couldn't write a temporary file.");
            return;
        }

        juce::ChildProcess proc;
        { const juce::ScopedLock sl(lock); active = &proc; }

        int code = -1;
        juce::StringArray lastLines;
        if (proc.start(command))
        {
            std::string pending;
            char buf[4096];
            for (;;)
            {
                const int n = proc.readProcessOutput(buf, (int) sizeof(buf));
                if (n <= 0) break;
                pending.append(buf, (size_t) n);
                size_t pos;
                while ((pos = pending.find_first_of("\r\n")) != std::string::npos)
                {
                    const auto line = juce::String::fromUTF8(pending.data(), (int) pos).trim();
                    pending.erase(0, pos + 1);
                    if (line.isEmpty()) continue;

                    if (line.startsWith("out_time_us="))
                    {
                        const auto us = line.fromFirstOccurrenceOf("=", false, false).getLargeIntValue();
                        if (us > 0)
                        {
                            progress = juce::jlimit(0.0, 1.0, (double) us / 1.0e6 / totalSeconds);
                            setMessage("Exporting... " + juce::String((int) (progress.load() * 100.0)) + "%");
                        }
                    }
                    else
                    {
                        const int eq = line.indexOfChar('=');
                        const bool progressLine = eq > 0 && !line.substring(0, eq).containsAnyOf(" []");
                        if (!progressLine)
                        {
                            lastLines.add(line);
                            if (lastLines.size() > 3) lastLines.remove(0);
                        }
                    }
                }
            }
            proc.waitForProcessToFinish(30000);
            code = (int) proc.getExitCode();
        }
        { const juce::ScopedLock sl(lock); active = nullptr; }
        filterFile.deleteFile();

        if (cancelled)
        {
            outFile.deleteFile();
            fail("Export cancelled.");
        }
        else if (code != 0)
        {
            outFile.deleteFile();
            fail("Export failed: " + (lastLines.isEmpty() ? juce::String("ffmpeg error ") + juce::String(code)
                                                           : lastLines.joinIntoString("  ")));
        }
        else
        {
            progress = 1.0;
            setMessage("Exported: " + outFile.getFullPathName());
            state = State::Done;
        }
    }

    juce::String command, filterText;
    juce::File filterFile, outFile;
    double totalSeconds = 1.0;
    std::atomic<State> state { State::Idle };
    std::atomic<double> progress { 0.0 };
    std::atomic<bool> cancelled { false };

    mutable juce::CriticalSection lock;
    juce::String message;
    juce::ChildProcess* active = nullptr;
};
