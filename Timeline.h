#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <algorithm>
#include <cmath>

inline juce::String fmtTime(double s, bool fine = true)
{
    const bool neg = s < 0.0;
    s = std::abs(s);
    const int m = (int) (s / 60.0);
    const double sec = s - m * 60.0;
    return (neg ? "-" : "") + (fine ? juce::String::formatted("%d:%05.2f", m, sec)
                                    : juce::String::formatted("%d:%02d", m, (int) sec));
}

// One piece of video on the timeline. Times are seconds on the FL Studio timeline.
struct Clip
{
    int id = 0;
    juce::String file;
    double srcIn = 0.0, srcOut = 0.0;   // part of the source file that is used
    double start = 0.0;                 // where it sits on the FL timeline
    double freezeAt = 0.0;              // freeze clips: source time of the frozen frame
    bool freeze = false;

    double length() const { return srcOut - srcIn; }
    double end() const { return start + length(); }
    double sourceTimeAt(double t) const { return freeze ? freezeAt : srcIn + (t - start); }
};

class TimelineModel
{
public:
    std::vector<Clip> clips;
    int selectedId = -1;

    Clip* find(int id)
    {
        for (auto& c : clips) if (c.id == id) return &c;
        return nullptr;
    }

    int addClip(Clip c)
    {
        c.id = ++idCounter;
        clips.push_back(c);
        return c.id;
    }

    double totalEnd() const
    {
        double e = 0.0;
        for (auto& c : clips) e = std::max(e, c.end());
        return e;
    }

    // topmost clip at time t (the one that starts latest wins)
    const Clip* clipAt(double t) const
    {
        const Clip* best = nullptr;
        for (auto& c : clips)
            if (t >= c.start && t < c.end() && (best == nullptr || c.start >= best->start))
                best = &c;
        return best;
    }

    // ---- undo / redo ----
    void pushUndo()
    {
        undoStack.push_back({ clips, selectedId });
        if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
        redoStack.clear();
    }
    bool undo()
    {
        if (undoStack.empty()) return false;
        redoStack.push_back({ clips, selectedId });
        restore(undoStack.back());
        undoStack.pop_back();
        return true;
    }
    bool redo()
    {
        if (redoStack.empty()) return false;
        undoStack.push_back({ clips, selectedId });
        restore(redoStack.back());
        redoStack.pop_back();
        return true;
    }

    // ---- editing ----
    bool splitAt(double t)
    {
        Clip* c = target(t);
        if (c == nullptr || t <= c->start + 0.001 || t >= c->end() - 0.001) return false;
        pushUndo();
        c = target(t);
        Clip right = *c;
        const double srcT = c->srcIn + (t - c->start);
        right.srcIn = srcT;
        right.start = t;
        c->srcOut = srcT;
        selectedId = addClip(right);
        return true;
    }

    bool deleteSelected(bool ripple)
    {
        Clip* c = find(selectedId);
        if (c == nullptr) return false;
        pushUndo();
        c = find(selectedId);
        const double e = c->end(), len = c->length();
        const int id = selectedId;
        clips.erase(std::remove_if(clips.begin(), clips.end(), [id](const Clip& k) { return k.id == id; }), clips.end());
        selectedId = -1;
        if (ripple)
            for (auto& o : clips)
                if (o.start >= e - 0.001) o.start = std::max(0.0, o.start - len);
        return true;
    }

    bool copySelected()
    {
        Clip* c = find(selectedId);
        if (c == nullptr) return false;
        clipboard = *c;
        haveClipboard = true;
        return true;
    }

    bool paste(double t)
    {
        if (!haveClipboard) return false;
        pushUndo();
        Clip c = clipboard;
        c.start = std::max(0.0, t);
        selectedId = addClip(c);
        return true;
    }

    // Splits the clip at t, inserts a still of that frame, and pushes everything after it later.
    bool insertFreeze(double t, double len)
    {
        Clip* c = target(t);
        if (c == nullptr || len <= 0.0) return false;
        const juce::String file = c->file;
        const double frameT = c->sourceTimeAt(t);
        pushUndo();
        c = target(t);
        if (t > c->start + 0.001 && t < c->end() - 0.001)
        {
            Clip right = *c;
            right.srcIn = c->srcIn + (t - c->start);
            right.start = t;
            c->srcOut = right.srcIn;
            addClip(right);
        }
        for (auto& o : clips)
            if (o.start >= t - 0.001) o.start += len;

        Clip f;
        f.file = file;
        f.freeze = true;
        f.freezeAt = frameT;
        f.srcIn = 0.0;
        f.srcOut = len;
        f.start = t;
        selectedId = addClip(f);
        return true;
    }

private:
    struct Snap { std::vector<Clip> clips; int sel; };

    void restore(const Snap& s) { clips = s.clips; selectedId = s.sel; }

    Clip* target(double t)
    {
        if (Clip* s = find(selectedId))
            if (t >= s->start && t < s->end()) return s;
        if (const Clip* c = clipAt(t)) return find(c->id);
        return nullptr;
    }

    int idCounter = 0;
    std::vector<Snap> undoStack, redoStack;
    Clip clipboard;
    bool haveClipboard = false;
};
