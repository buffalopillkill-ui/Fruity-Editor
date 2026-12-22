#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include "PluginProcessor.h"

// The clip lane: ruler, clips, playhead. Wheel = zoom, Shift+wheel or drag empty space = scroll.
class TimelineView : public juce::Component
{
public:
    explicit TimelineView(FLVideoProcessor& p) : proc(p) { setWantsKeyboardFocus(true); }

    std::function<bool(const juce::KeyPress&)> onKey;
    double playhead = -1.0; // FL playhead in seconds (set by the editor)

    void follow(double t)
    {
        const double span = getWidth() / pps;
        if (t < viewStart || t > viewStart + span) viewStart = juce::jmax(0.0, t - 0.1 * span);
    }

    void zoomBy(double factor, double anchorTime)
    {
        const double xr = (anchorTime - viewStart) * pps;
        pps = juce::jlimit(0.5, 4000.0, pps * factor);
        viewStart = juce::jmax(0.0, anchorTime - xr / pps);
        repaint();
    }

    void fitAll()
    {
        auto& cl = m().clips;
        if (cl.empty() || getWidth() < 100) return;
        double a = cl[0].start, b = cl[0].end();
        for (auto& c : cl) { a = std::min(a, c.start); b = std::max(b, c.end()); }
        const double span = juce::jmax(0.5, b - a);
        pps = juce::jlimit(0.5, 4000.0, (getWidth() - 60.0) / span);
        viewStart = juce::jmax(0.0, a - 30.0 / pps);
        repaint();
    }

    double getViewStart() const { return viewStart; }

    bool keyPressed(const juce::KeyPress& k) override { return onKey && onKey(k); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        mode = Mode::None;
        undoPushed = false;
        int zone = 0;
        const int id = hitClip(e.x, e.y, zone);
        if (id < 0)
        {
            if (e.y >= rulerH) m().selectedId = -1;
            mode = Mode::Pan;
            panStart = viewStart;
            repaint();
            return;
        }
        m().selectedId = id;
        if (auto* c = m().find(id)) orig = *c;
        mode = zone == 1 ? Mode::TrimL : (zone == 2 ? Mode::TrimR : Mode::Move);
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int dxPix = e.getDistanceFromDragStartX();
        if (mode == Mode::Pan)
        {
            viewStart = juce::jmax(0.0, panStart - dxPix / pps);
            repaint();
            return;
        }
        if (mode == Mode::None) return;
        if (!undoPushed)
        {
            if (std::abs(dxPix) <= 2) return;
            m().pushUndo();
            undoPushed = true;
        }
        Clip* c = m().find(orig.id);
        if (c == nullptr) return;

        const double dx = dxPix / pps;
        const double minLen = 0.02;

        if (mode == Mode::Move)
        {
            double ns = juce::jmax(0.0, orig.start + dx);
            const double len = orig.length();
            const double s1 = snap(ns, orig.id), e1 = snap(ns + len, orig.id) - len;
            const bool sS = s1 != ns, eS = e1 != ns;
            if (sS && (!eS || std::abs(s1 - ns) <= std::abs(e1 - ns))) ns = s1;
            else if (eS) ns = e1;
            c->start = juce::jmax(0.0, ns);
        }
        else if (mode == Mode::TrimL)
        {
            const double ns = snap(orig.start + dx, orig.id);
            double delta = ns - orig.start;
            delta = juce::jmax(delta, -orig.start);
            delta = juce::jmin(delta, orig.length() - minLen);
            if (!orig.freeze) delta = juce::jmax(delta, -orig.srcIn);
            c->start = orig.start + delta;
            c->srcIn = orig.srcIn + delta;
        }
        else if (mode == Mode::TrimR)
        {
            const double ne = snap(orig.end() + dx, orig.id);
            double len = ne - orig.start;
            if (!orig.freeze) len = juce::jmin(len, proc.sourceDuration(orig.file) - orig.srcIn);
            len = juce::jmax(minLen, len);
            c->srcOut = orig.srcIn + len;
        }
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override { mode = Mode::None; }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY))
        {
            const double d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
            viewStart = juce::jmax(0.0, viewStart - d * 400.0 / pps);
            repaint();
        }
        else if (w.deltaY != 0.0f)
        {
            zoomBy(w.deltaY > 0.0f ? 1.25 : 0.8, xToTime(e.x));
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff15151b));
        const int laneTop = rulerH, laneH = getHeight() - rulerH;

        // ruler
        g.setColour(juce::Colour(0xff23232c));
        g.fillRect(0, 0, getWidth(), rulerH);
        static const double steps[] = { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800 };
        double step = steps[16];
        for (double s : steps) if (s * pps >= 80.0) { step = s; break; }
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        const long long first = (long long) std::ceil(viewStart / step);
        for (long long i = first;; ++i)
        {
            const double t = (double) i * step;
            const float x = (float) timeToX(t);
            if (x > (float) getWidth()) break;
            g.setColour(juce::Colour(0xff55555f));
            g.drawVerticalLine((int) x, (float) rulerH - 8.0f, (float) getHeight());
            g.setColour(juce::Colours::lightgrey);
            g.drawText(fmtTime(t, step < 1.0), (int) x + 3, 2, 80, 14, juce::Justification::left, false);
        }

        // clips
        const int sel = m().selectedId;
        for (auto& c : m().clips)
        {
            const float x0 = (float) timeToX(c.start), x1 = (float) timeToX(c.end());
            if (x1 < 0.0f || x0 > (float) getWidth()) continue;
            const juce::Rectangle<float> r(x0, (float) laneTop + 6.0f, juce::jmax(2.0f, x1 - x0), (float) laneH - 12.0f);
            const bool missing = proc.getDecoder(c.file) == nullptr;
            const auto col = missing ? juce::Colour(0xff8b2a2a)
                                     : (c.freeze ? juce::Colour(0xff6a3d9a) : juce::Colour(0xff1f6f78));
            g.setColour(col);
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(c.id == sel ? juce::Colours::white : col.brighter(0.6f));
            g.drawRoundedRectangle(r, 4.0f, c.id == sel ? 2.5f : 1.0f);
            if (r.getWidth() > 20.0f)
            {
                g.setColour(col.brighter(0.5f));
                g.fillRect(r.getX(), r.getY() + 2.0f, 3.0f, r.getHeight() - 4.0f);
                g.fillRect(r.getRight() - 3.0f, r.getY() + 2.0f, 3.0f, r.getHeight() - 4.0f);
            }

            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(r.toNearestInt().reduced(5, 0));
            g.setColour(juce::Colours::white);
            g.setFont(juce::Font(juce::FontOptions(13.0f)));
            const juce::String label = juce::String(c.freeze ? "FREEZE  " : "") + juce::File(c.file).getFileName()
                                       + "  (" + fmtTime(c.length()) + ")";
            g.drawText(label, r.toNearestInt().reduced(8, 3), juce::Justification::topLeft, false);
            if (c.id == sel && r.getWidth() > 150.0f)
            {
                g.setFont(juce::Font(juce::FontOptions(12.0f)));
                g.drawText(fmtTime(c.start), r.toNearestInt().reduced(8, 3), juce::Justification::bottomLeft, false);
                g.drawText(fmtTime(c.end()), r.toNearestInt().reduced(8, 3), juce::Justification::bottomRight, false);
            }
        }

        // playhead
        if (playhead >= 0.0)
        {
            const float x = (float) timeToX(playhead);
            g.setColour(juce::Colour(0xffff4d4d));
            g.drawVerticalLine((int) x, 0.0f, (float) getHeight());
            juce::Path tri;
            tri.addTriangle(x - 6.0f, 0.0f, x + 6.0f, 0.0f, x, 10.0f);
            g.fillPath(tri);
        }
    }

private:
    enum class Mode { None, Pan, Move, TrimL, TrimR };
    static constexpr int rulerH = 24;

    TimelineModel& m() { return proc.timeline; }
    const TimelineModel& m() const { return proc.timeline; }
    double timeToX(double t) const { return (t - viewStart) * pps; }
    double xToTime(double x) const { return viewStart + x / pps; }

    int hitClip(int x, int y, int& zone) const
    {
        if (y < rulerH) return -1;
        const auto& cl = m().clips;
        for (int i = (int) cl.size() - 1; i >= 0; --i)
        {
            const auto& c = cl[(size_t) i];
            const double x0 = timeToX(c.start), x1 = timeToX(c.end());
            if (x >= x0 && x <= x1)
            {
                const double edge = juce::jmin(7.0, (x1 - x0) / 3.0);
                zone = x < x0 + edge ? 1 : (x > x1 - edge ? 2 : 0);
                return c.id;
            }
        }
        return -1;
    }

    double snap(double t, int excludeId) const
    {
        double best = t, bestD = 8.0 / pps;
        auto consider = [&](double cand)
        {
            const double d = std::abs(cand - t);
            if (d < bestD) { bestD = d; best = cand; }
        };
        consider(0.0);
        if (playhead >= 0.0) consider(playhead);
        for (auto& c : m().clips)
            if (c.id != excludeId) { consider(c.start); consider(c.end()); }
        return best;
    }

    FLVideoProcessor& proc;
    double viewStart = 0.0, pps = 20.0; // pps = pixels per second (zoom)
    Mode mode = Mode::None;
    bool undoPushed = false;
    double panStart = 0.0;
    Clip orig;
};
