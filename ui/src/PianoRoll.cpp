#include "PianoRoll.h"

#include "Icons.h"
#include "Theme.h"

#include <melisma/core/Pitch.h>

#include <algorithm>
#include <bit>
#include <cmath>

namespace melisma::ui
{
namespace
{
bool isBlackKey (int midi)
{
    const int pc = ((midi % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

/** A "nice" grid step in seconds giving at least minPixels between lines. */
double timeGridStep (double pixelsPerSecond, double minPixels)
{
    for (const double step :
         {0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0})
    {
        if (step * pixelsPerSecond >= minPixels)
        {
            return step;
        }
    }
    return 600.0;
}

juce::String timeLabel (double seconds, double step)
{
    if (seconds >= 60.0)
    {
        const int minutes = static_cast<int> (seconds / 60.0);
        return juce::String (minutes) + ":"
               + juce::String (seconds - minutes * 60.0, step < 1.0 ? 1 : 0).paddedLeft ('0', step < 1.0 ? 4 : 2);
    }
    int decimals = 0;
    if (step < 0.1)
    {
        decimals = 2;
    }
    else if (step < 1.0)
    {
        decimals = 1;
    }
    return juce::String (seconds, decimals) + "s";
}

constexpr float edgeGrabPixels = 6.0f;
constexpr double minStretch = 0.25;
constexpr double maxStretch = 4.0;
} // namespace

juce::String PianoRoll::toolName (Tool t)
{
    switch (t)
    {
        case Tool::main:
            return "Pitch / time";
        case Tool::drift:
            return "Drift";
        case Tool::vibrato:
            return "Vibrato";
        case Tool::formant:
            return "Formant";
        case Tool::gain:
            return "Gain";
        case Tool::transition:
            return "Transition";
        case Tool::split:
            return "Split";
    }
    return {};
}

PianoRoll::PianoRoll()
{
    setWantsKeyboardFocus (true);
    setOpaque (true);
}

const synthesis::FrameChanges& PianoRoll::editedChanges() const
{
    // Cheap fingerprint of everything that changes the pitch curve.
    std::uint64_t key = 1469598103934665603ULL;
    const auto mix = [&key] (std::uint64_t v)
    {
        key ^= v;
        key *= 1099511628211ULL;
    };
    if (take != nullptr)
    {
        mix (std::bit_cast<std::uint64_t> (static_cast<const void*> (take)));
        for (const auto& n : take->notes())
        {
            mix (n.id);
            for (const double v : {n.startSeconds, n.endSeconds, n.edits.pitchOffsetCents, n.edits.driftAmount,
                                   n.edits.vibratoAmount, n.edits.transitionSeconds})
            {
                mix (std::bit_cast<std::uint64_t> (v));
            }
        }
    }
    if (key != changesKey)
    {
        changesKey = key;
        changesCache = take != nullptr ? synthesis::computeFrameChanges (*take) : synthesis::FrameChanges{};
    }
    return changesCache;
}

void PianoRoll::setTake (model::Take* newTake)
{
    take = newTake;
    noteSelection.clear();
    editHistory.clear();
    if (take != nullptr)
    {
        envelopes.build (*take);
        viewport.setContentDuration (take->source().durationSeconds());
        fitToContent();
    }
    else
    {
        envelopes.clear();
    }
    repaint();
}

void PianoRoll::fitToContent()
{
    if (take == nullptr || take->notes().empty())
    {
        viewport.setVisibleRange (0.0, take != nullptr ? take->source().durationSeconds() : 10.0, 48.0, 72.0);
        repaint();
        return;
    }
    double low = 127.0;
    double high = 0.0;
    for (const auto& n : take->notes())
    {
        low = std::min (low, n.targetMidi());
        high = std::max (high, n.targetMidi());
    }
    const double centre = 0.5 * (low + high);
    // Comfortable row height: at most ~16 px per semitone, at least the notes plus a margin.
    const double minSpan = static_cast<double> (std::max (1, noteArea().getHeight())) / 16.0;
    const double span = std::max ({12.0, high - low + 8.0, minSpan});
    viewport.setVisibleRange (0.0, take->source().durationSeconds(), centre - 0.5 * span, centre + 0.5 * span);
    repaint();
}

void PianoRoll::setPlayheadSeconds (double seconds)
{
    if (std::abs (seconds - playheadSeconds) * viewport.pixelsPerSecond() < 0.5)
    {
        return;
    }
    playheadSeconds = seconds;
    repaint (noteArea().withY (0).withHeight (getHeight()));
}

void PianoRoll::setTempoGrid (double bpm, int numerator, int denominator, double ppqAtTakeStart)
{
    const bool same = std::abs (bpm - tempoBpm) < 1e-9 && numerator == tempoNumerator && denominator == tempoDenominator
                      && std::abs (ppqAtTakeStart - tempoPpqAtStart) < 1e-9;
    if (same)
    {
        return;
    }
    tempoBpm = bpm;
    tempoNumerator = std::max (1, numerator);
    tempoDenominator = std::max (1, denominator);
    tempoPpqAtStart = ppqAtTakeStart;
    repaint();
}

void PianoRoll::setTool (Tool newTool)
{
    tool = newTool;
    repaint();
}

void PianoRoll::setTuning (const music::Tuning& newTuning)
{
    tuning = newTuning;
    repaint();
}

void PianoRoll::selectionChanged()
{
    repaint();
    if (onSelectionChanged)
    {
        onSelectionChanged();
    }
}

void PianoRoll::editSelection (const std::string& name, const std::function<void (model::Note&)>& change)
{
    if (take == nullptr || noteSelection.empty())
    {
        return;
    }
    const editor::EditSnapshot snapshot (*take, noteSelection.toVector());
    for (const auto id : noteSelection.noteIds())
    {
        if (auto* n = take->findNote (id))
        {
            change (*n);
        }
    }
    pushCommand (snapshot.toCommand (name, *take));
}

void PianoRoll::pushCommand (editor::EditCommand command)
{
    if (command.empty())
    {
        return;
    }
    editHistory.push (std::move (command));
    editsChanged();
}

void PianoRoll::splitAt (const model::Note& note, double seconds)
{
    editor::EditCommand command{"Split note", {}, take->notes(), {}};
    const auto newId = take->splitNote (note.id, seconds);
    if (newId == 0)
    {
        return;
    }
    command.notesAfter = take->notes();
    noteSelection.selectOnly (newId);
    envelopes.build (*take);
    pushCommand (std::move (command));
    selectionChanged();
}

void PianoRoll::joinSelection()
{
    if (take == nullptr || noteSelection.empty())
    {
        return;
    }
    // Ids are not ordered by time: join the earliest selected note with its successor.
    model::NoteId earliest = *noteSelection.noteIds().begin();
    double earliestStart = 1e30;
    for (const auto id : noteSelection.noteIds())
    {
        if (const auto* n = take->findNote (id); n != nullptr && n->startSeconds < earliestStart)
        {
            earliestStart = n->startSeconds;
            earliest = id;
        }
    }
    editor::EditCommand command{"Join notes", {}, take->notes(), {}};
    if (!take->joinWithNext (earliest))
    {
        return;
    }
    command.notesAfter = take->notes();
    noteSelection.selectOnly (earliest);
    envelopes.build (*take);
    pushCommand (std::move (command));
    selectionChanged();
}

void PianoRoll::undo()
{
    if (take != nullptr && editHistory.undo (*take))
    {
        envelopes.build (*take);
        noteSelection.prune (*take);
        editsChanged();
        selectionChanged();
    }
}

void PianoRoll::redo()
{
    if (take != nullptr && editHistory.redo (*take))
    {
        envelopes.build (*take);
        noteSelection.prune (*take);
        editsChanged();
        selectionChanged();
    }
}

void PianoRoll::editsChanged()
{
    repaint();
    if (onEdit)
    {
        onEdit();
    }
}

// ---- Geometry ---------------------------------------------------------------

juce::Rectangle<int> PianoRoll::noteArea() const
{
    return getLocalBounds().withTrimmedLeft (keyboardWidth).withTrimmedTop (rulerHeight);
}

void PianoRoll::resized()
{
    const auto area = noteArea();
    viewport.setSize (area.getWidth(), area.getHeight());
}

juce::Point<double> PianoRoll::toArea (juce::Point<float> p) const
{
    const auto area = noteArea();
    return {static_cast<double> (p.x) - area.getX(), static_cast<double> (p.y) - area.getY()};
}

juce::Rectangle<float> PianoRoll::noteBounds (const model::Note& n) const
{
    const auto area = noteArea().toFloat();
    const auto x0 = static_cast<float> (viewport.timeToX (n.editedStartSeconds())) + area.getX();
    const auto x1 = static_cast<float> (viewport.timeToX (n.editedEndSeconds())) + area.getX();
    const auto halfRow = static_cast<float> (0.5 * viewport.pixelsPerSemitone());
    const auto y = static_cast<float> (viewport.midiToY (n.targetMidi())) + area.getY();
    return {x0, y - halfRow, std::max (2.0f, x1 - x0), 2.0f * halfRow};
}

const model::Note* PianoRoll::noteAtPoint (juce::Point<float> p) const
{
    if (take == nullptr)
    {
        return nullptr;
    }
    // Topmost = last drawn; selected notes are drawn last.
    const model::Note* hit = nullptr;
    for (const auto& n : take->notes())
    {
        if (noteBounds (n).expanded (2.0f, 0.0f).contains (p) && (hit == nullptr || noteSelection.contains (n.id)))
        {
            hit = &n;
        }
    }
    return hit;
}

PianoRoll::DragMode PianoRoll::modeForPress (const juce::MouseEvent& e, const model::Note& n) const
{
    const auto b = noteBounds (n);
    if (b.getWidth() > 3.0f * edgeGrabPixels)
    {
        if (e.position.x - b.getX() < edgeGrabPixels)
        {
            return DragMode::stretchStart;
        }
        if (b.getRight() - e.position.x < edgeGrabPixels)
        {
            return DragMode::stretchEnd;
        }
    }
    return e.mods.isCommandDown() ? DragMode::time : DragMode::pitch;
}

// ---- Painting -----------------------------------------------------------------

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (noteArea());
        paintGrid (g);
        paintNotes (g);

        if (!rubberBand.isEmpty())
        {
            g.setColour (theme::rubberBand);
            g.fillRect (rubberBand);
            g.setColour (theme::blob);
            g.drawRect (rubberBand, 1.0f);
        }

        const auto area = noteArea();
        const auto x = static_cast<float> (viewport.timeToX (playheadSeconds)) + static_cast<float> (area.getX());
        g.setColour (theme::playhead.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (x - 2.5f, static_cast<float> (area.getY()), 5.0f,
                                            static_cast<float> (area.getHeight())));
        g.setColour (theme::playhead);
        g.drawLine (x, static_cast<float> (area.getY()), x, static_cast<float> (area.getBottom()), 1.5f);
    }
    paintKeyboard (g);
    paintRuler (g);

    if (take == nullptr)
    {
        const auto centre = noteArea().getCentre().toFloat();
        const auto circle = juce::Rectangle<float> (56.0f, 56.0f).withCentre (centre.translated (0.0f, -36.0f));
        g.setColour (theme::accentSoft);
        g.fillEllipse (circle);
        icons::draw (g, icons::Icon::open, circle.reduced (17.0f), theme::accent);
        g.setColour (theme::text);
        g.setFont (theme::font (16.0f, true));
        g.drawText ("Capture or drop a vocal",
                    juce::Rectangle<float> (0.0f, 0.0f, 400.0f, 22.0f).withCentre (centre.translated (0.0f, 10.0f)),
                    juce::Justification::centred);
        g.setColour (theme::textDim);
        g.setFont (theme::font (13.0f));
        g.drawText ("Press play in Live to record the track, or drop an audio file here",
                    juce::Rectangle<float> (0.0f, 0.0f, 520.0f, 20.0f).withCentre (centre.translated (0.0f, 34.0f)),
                    juce::Justification::centred);
    }
}

void PianoRoll::paintGrid (juce::Graphics& g) const
{
    const auto area = noteArea().toFloat();
    const int lo = static_cast<int> (std::floor (viewport.lowMidi()));
    const int hi = static_cast<int> (std::ceil (viewport.highMidi()));

    for (int m = lo; m <= hi; ++m)
    {
        const auto yTop = static_cast<float> (viewport.midiToY (m + 0.5)) + area.getY();
        const auto yBottom = static_cast<float> (viewport.midiToY (m - 0.5)) + area.getY();
        const auto row = juce::Rectangle<float> (area.getX(), yTop, area.getWidth(), yBottom - yTop);
        if (tuning.scale.type != music::ScaleType::chromatic && !tuning.scale.contains (m))
        {
            g.setColour (theme::outOfScaleRow);
            g.fillRect (row);
        }
        else if (isBlackKey (m))
        {
            g.setColour (theme::blackKeyRow);
            g.fillRect (row);
        }
        if (m % 12 == 0)
        {
            g.setColour (theme::gridOctave);
            g.fillRect (row.withTop (yBottom - 1.0f).withHeight (1.0f));
        }
        else if (m % 12 == 5)
        {
            g.setColour (theme::gridLine);
            g.fillRect (row.withTop (yBottom - 1.0f).withHeight (1.0f));
        }
    }

    if (tempoBpm > 0.0)
    {
        forEachBeatLine (
            [&] (double t, bool isBar, long)
            {
                g.setColour (isBar ? theme::gridOctave : theme::gridLine);
                const auto x = static_cast<float> (viewport.timeToX (t)) + area.getX();
                g.drawVerticalLine (static_cast<int> (x), area.getY(), area.getBottom());
            });
        return;
    }

    const double step = timeGridStep (viewport.pixelsPerSecond(), 80.0);
    g.setColour (theme::gridLine);
    const auto firstLine = static_cast<long> (std::ceil (viewport.startSeconds() / step));
    for (auto k = firstLine; static_cast<double> (k) * step <= viewport.endSeconds(); ++k)
    {
        const double t = static_cast<double> (k) * step;
        const auto x = static_cast<float> (viewport.timeToX (t)) + area.getX();
        g.drawVerticalLine (static_cast<int> (x), area.getY(), area.getBottom());
    }
}

void PianoRoll::forEachBeatLine (const std::function<void (double seconds, bool isBar, long barNumber)>& draw) const
{
    // Host timeline: ppq = quarter notes. The take starts at tempoPpqAtStart.
    const double secondsPerQuarter = 60.0 / tempoBpm;
    const double beatQuarters = 4.0 / static_cast<double> (tempoDenominator);
    const double barQuarters = beatQuarters * static_cast<double> (tempoNumerator);
    const double beatPixels = beatQuarters * secondsPerQuarter * viewport.pixelsPerSecond();

    // Thin out lines when zoomed out: beats, then every 1, 2, 4... bars.
    double stepQuarters = beatQuarters;
    if (beatPixels < 14.0)
    {
        stepQuarters = barQuarters;
        while (stepQuarters / barQuarters < 1024.0
               && stepQuarters * secondsPerQuarter * viewport.pixelsPerSecond() < 60.0)
        {
            stepQuarters *= 2.0;
        }
    }

    const auto toPpq = [this, secondsPerQuarter] (double t) { return tempoPpqAtStart + t / secondsPerQuarter; };
    const auto first = static_cast<long> (std::ceil (toPpq (viewport.startSeconds()) / stepQuarters));
    const auto last = static_cast<long> (std::floor (toPpq (viewport.endSeconds()) / stepQuarters));
    for (auto k = first; k <= last; ++k)
    {
        const double ppq = static_cast<double> (k) * stepQuarters;
        const double barPosition = ppq / barQuarters;
        const bool isBar = std::abs (barPosition - std::round (barPosition)) < 1e-6;
        draw ((ppq - tempoPpqAtStart) * secondsPerQuarter, isBar, std::lround (std::floor (barPosition + 1e-9)) + 1);
    }
}

void PianoRoll::paintNotes (juce::Graphics& g) const
{
    if (take == nullptr)
    {
        return;
    }
    const auto area = noteArea().toFloat();
    const double pps = viewport.pixelsPerSemitone();
    const auto maxHalf = static_cast<float> (std::clamp (0.8 * pps, 4.0, 15.0));
    const auto& track = take->pitch();

    const auto drawNote = [&] (const model::Note& n)
    {
        const auto b = noteBounds (n);
        if (b.getRight() < area.getX() || b.getX() > area.getRight())
        {
            return;
        }
        const bool selected = noteSelection.contains (n.id);
        const bool hovered = hoveredNote == n.id;
        auto colour = n.edits.isNeutral() ? theme::blob : theme::blobEdited;
        if (selected)
        {
            colour = theme::blobSelected;
        }
        const float gain =
            n.edits.muted ? 0.0f : std::sqrt (std::pow (10.0f, static_cast<float> (n.edits.gainDb) / 20.0f));
        const auto centreY = static_cast<float> (viewport.midiToY (n.targetMidi())) + area.getY();
        const auto toX = [&] (double sourceSeconds)
        {
            const double edited = n.editedStartSeconds() + (sourceSeconds - n.startSeconds) * n.edits.timeStretch;
            return static_cast<float> (viewport.timeToX (edited)) + area.getX();
        };

        // Blob: the amplitude envelope mirrored around the note's pitch line.
        const auto& env = envelopes.of (n.id);
        juce::Path blob;
        if (env.size() >= 2)
        {
            const auto pointAt = [&] (std::size_t i, float sign)
            {
                const double t = n.startSeconds + static_cast<double> (i) * NoteEnvelopes::blockSeconds;
                const float half = std::max (1.0f, maxHalf * std::min (1.0f, env[i] * gain));
                return juce::Point<float> (toX (t), centreY + sign * half);
            };
            blob.startNewSubPath (pointAt (0, -1.0f));
            for (std::size_t i = 1; i < env.size(); ++i)
            {
                blob.lineTo (pointAt (i, -1.0f));
            }
            for (std::size_t i = env.size(); i-- > 0;)
            {
                blob.lineTo (pointAt (i, 1.0f));
            }
            blob.closeSubPath();
        }
        else
        {
            const auto capsule = b.withSizeKeepingCentre (b.getWidth(), 2.0f * maxHalf * 0.6f);
            blob.addRoundedRectangle (capsule, capsule.getHeight() * 0.5f);
        }

        // Translucent body with a crisp outline; a soft halo when selected.
        const float fillAlpha = n.edits.muted ? 0.08f : (selected ? 0.42f : (hovered ? 0.34f : 0.26f));
        if (selected && !n.edits.muted)
        {
            g.setColour (colour.withAlpha (0.16f));
            g.strokePath (blob,
                          juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (colour.withAlpha (fillAlpha));
        g.fillPath (blob);
        g.setColour (colour.withAlpha (n.edits.muted ? 0.35f : (hovered || selected ? 1.0f : 0.85f)));
        g.strokePath (blob, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Pitch curve: the real f0 inside the note with the edits applied
        // (pitch, drift, vibrato and transitions): what will be heard.
        if (!track.empty())
        {
            const auto& changes = editedChanges();
            juce::Path curve;
            bool drawing = false;
            const auto first = track.frameIndexAt (n.startSeconds);
            const auto last = track.frameIndexAt (n.endSeconds);
            for (std::size_t i = first; i <= last && i < track.size(); ++i)
            {
                const auto& f = track.frames[i];
                if (!f.hasPitch())
                {
                    drawing = false;
                    continue;
                }
                const double cents = i < changes.cents.size() ? changes.cents[i] : n.edits.pitchOffsetCents;
                const double midi = pitch::hzToMidi (f.f0Hz) + cents / 100.0;
                const juce::Point<float> p (toX (f.timeSeconds),
                                            static_cast<float> (viewport.midiToY (midi)) + area.getY());
                if (drawing)
                {
                    curve.lineTo (p);
                }
                else
                {
                    curve.startNewSubPath (p);
                    drawing = true;
                }
            }
            const juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (b.withY (area.getY()).withHeight (area.getHeight()).toNearestInt());
            g.setColour (theme::drift.withAlpha (n.edits.muted ? 0.3f : (selected ? 0.95f : 0.7f)));
            g.strokePath (curve,
                          juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Name of the note when there is room, just above its start.
        if (b.getWidth() > 26.0f && pps > 9.0)
        {
            g.setColour (selected ? theme::blobSelected : theme::textDim);
            g.setFont (theme::font (10.0f, true));
            g.drawText (juce::String (pitch::noteName (n.targetMidi())),
                        juce::Rectangle<float> (b.getX() + 1.0f, centreY - maxHalf - 15.0f, 60.0f, 13.0f),
                        juce::Justification::bottomLeft, false);
        }
    };

    for (const auto& n : take->notes())
    {
        if (!noteSelection.contains (n.id))
        {
            drawNote (n);
        }
    }
    for (const auto& n : take->notes())
    {
        if (noteSelection.contains (n.id))
        {
            drawNote (n);
        }
    }
}

void PianoRoll::paintKeyboard (juce::Graphics& g) const
{
    const auto area = noteArea();
    const juce::Rectangle<int> keys (0, area.getY(), keyboardWidth, area.getHeight());
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (keys);
    g.setColour (theme::panel);
    g.fillRect (keys);

    const int lo = static_cast<int> (std::floor (viewport.lowMidi()));
    const int hi = static_cast<int> (std::ceil (viewport.highMidi()));
    const auto width = static_cast<float> (keyboardWidth);
    // White keys: one band per row, with a seam between E-F and B-C like a real keyboard.
    for (int m = lo; m <= hi; ++m)
    {
        const auto yTop = static_cast<float> (viewport.midiToY (m + 0.5)) + static_cast<float> (area.getY());
        const auto yBottom = static_cast<float> (viewport.midiToY (m - 0.5)) + static_cast<float> (area.getY());
        if (!isBlackKey (m))
        {
            g.setColour (theme::whiteKey);
            g.fillRect (juce::Rectangle<float> (0.0f, yTop, width - 1.0f, yBottom - yTop));
        }
        if (m % 12 == 0 || m % 12 == 5)
        {
            g.setColour (theme::panel);
            g.fillRect (juce::Rectangle<float> (0.0f, yBottom - 1.0f, width - 1.0f, 1.0f));
        }
    }
    // Black keys on top: shorter, rounded at the tip.
    for (int m = lo; m <= hi; ++m)
    {
        if (!isBlackKey (m))
        {
            continue;
        }
        const auto yTop = static_cast<float> (viewport.midiToY (m + 0.5)) + static_cast<float> (area.getY());
        const auto yBottom = static_cast<float> (viewport.midiToY (m - 0.5)) + static_cast<float> (area.getY());
        const auto key = juce::Rectangle<float> (-4.0f, yTop + 1.0f, width * 0.58f + 4.0f, yBottom - yTop - 2.0f);
        g.setColour (theme::blackKey);
        g.fillRoundedRectangle (key, 3.0f);
    }
    // Octave names on the C keys.
    g.setFont (theme::font (9.5f, true));
    for (int m = lo; m <= hi; ++m)
    {
        if (m % 12 != 0)
        {
            continue;
        }
        const auto yTop = static_cast<float> (viewport.midiToY (m + 0.5)) + static_cast<float> (area.getY());
        const auto yBottom = static_cast<float> (viewport.midiToY (m - 0.5)) + static_cast<float> (area.getY());
        g.setColour (theme::textDim);
        g.drawText (juce::String (pitch::noteName (m)),
                    juce::Rectangle<float> (0.0f, yTop, width - 7.0f, yBottom - yTop).expanded (0.0f, 4.0f),
                    juce::Justification::centredRight);
    }
    g.setColour (theme::border);
    g.drawVerticalLine (keyboardWidth - 1, static_cast<float> (area.getY()), static_cast<float> (area.getBottom()));
}

void PianoRoll::paintRuler (juce::Graphics& g) const
{
    const auto area = noteArea();
    const juce::Rectangle<int> ruler (area.getX(), 0, area.getWidth(), rulerHeight);
    g.setColour (theme::panel);
    g.fillRect (getLocalBounds().withHeight (rulerHeight));
    g.setColour (theme::border);
    g.fillRect (getLocalBounds().withHeight (rulerHeight).removeFromBottom (1));

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (ruler);
    g.setFont (theme::font (10.0f));
    if (tempoBpm > 0.0)
    {
        forEachBeatLine (
            [&] (double t, bool isBar, long bar)
            {
                const auto x = static_cast<int> (viewport.timeToX (t)) + area.getX();
                g.setColour (theme::textDim);
                g.drawVerticalLine (x, static_cast<float> (rulerHeight - (isBar ? 8 : 4)),
                                    static_cast<float> (rulerHeight));
                if (isBar)
                {
                    g.setColour (theme::textDim);
                    g.drawText (juce::String (bar), x + 3, 2, 50, rulerHeight - 6, juce::Justification::left);
                }
            });
    }
    const double step = timeGridStep (viewport.pixelsPerSecond(), 80.0);
    const auto firstLine = static_cast<long> (std::ceil (viewport.startSeconds() / step));
    for (auto k = firstLine; tempoBpm <= 0.0 && static_cast<double> (k) * step <= viewport.endSeconds(); ++k)
    {
        const double t = static_cast<double> (k) * step;
        const auto x = static_cast<int> (viewport.timeToX (t)) + area.getX();
        g.setColour (theme::textDim);
        g.drawVerticalLine (x, static_cast<float> (rulerHeight - 6), static_cast<float> (rulerHeight));
        g.setColour (theme::textDim);
        g.drawText (timeLabel (t, step), x + 4, 2, 70, rulerHeight - 6, juce::Justification::left);
    }
    const auto px = static_cast<float> (viewport.timeToX (playheadSeconds)) + static_cast<float> (area.getX());
    juce::Path marker;
    marker.addTriangle (px - 5.0f, 0.0f, px + 5.0f, 0.0f, px, 8.0f);
    g.setColour (theme::playhead);
    g.fillPath (marker);
}

// ---- Mouse ----------------------------------------------------------------------

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto area = noteArea();
    if (e.position.y < static_cast<float> (rulerHeight) && e.position.x >= static_cast<float> (area.getX()))
    {
        dragMode = DragMode::seek;
        if (onSeek)
        {
            onSeek (std::max (0.0, viewport.xToTime (toArea (e.position).x)));
        }
        return;
    }
    if (take == nullptr || !area.contains (e.getPosition()))
    {
        return;
    }

    const auto p = toArea (e.position);
    dragStartMidi = viewport.yToMidi (p.y);
    dragStartSeconds = viewport.xToTime (p.x);

    if (const auto* n = noteAtPoint (e.position))
    {
        if (e.mods.isShiftDown())
        {
            noteSelection.toggle (n->id);
        }
        else if (!noteSelection.contains (n->id))
        {
            noteSelection.selectOnly (n->id);
        }

        if (!noteSelection.contains (n->id))
        {
            dragMode = DragMode::none; // shift-click removed it
            selectionChanged();
            return;
        }
        if (tool == Tool::split)
        {
            splitAt (*n, dragStartSeconds);
            dragMode = DragMode::none;
            return;
        }
        dragMode = tool == Tool::main ? modeForPress (e, *n) : DragMode::parameter;
        dragNote = n->id;
        dragNoteStartEdits = n->edits;
        dragSnapshot = editor::EditSnapshot (*take, noteSelection.toVector());
    }
    else
    {
        if (!e.mods.isShiftDown())
        {
            noteSelection.clear();
        }
        dragMode = DragMode::rubberBand;
        dragSnapshot = editor::EditSnapshot (*take, noteSelection.toVector()); // remembers the base selection
        rubberBand = {};
    }
    selectionChanged();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = toArea (e.position);
    const double nowMidi = viewport.yToMidi (p.y);
    const double nowSeconds = viewport.xToTime (p.x);

    if (dragMode == DragMode::seek)
    {
        if (onSeek)
        {
            onSeek (std::max (0.0, nowSeconds));
        }
        return;
    }
    if (take == nullptr)
    {
        return;
    }

    if (dragMode == DragMode::rubberBand)
    {
        rubberBand = juce::Rectangle<float> (e.mouseDownPosition, e.position);
        noteSelection.clear();
        for (const auto id : dragSnapshot.ids())
        {
            noteSelection.add (id);
        }
        noteSelection.selectInRegion (*take, dragStartSeconds, nowSeconds, dragStartMidi, nowMidi, true);
        selectionChanged();
        return;
    }

    const auto* clicked = dragNote ? take->findNote (*dragNote) : nullptr;
    if (clicked == nullptr)
    {
        return;
    }

    if (dragMode == DragMode::parameter)
    {
        const auto dy = static_cast<double> (e.mouseDownPosition.y - e.position.y); // up = positive
        const auto dx = static_cast<double> (e.position.x - e.mouseDownPosition.x);
        for (const auto id : dragSnapshot.ids())
        {
            auto* n = take->findNote (id);
            const auto* start = dragSnapshot.find (id);
            if (n == nullptr || start == nullptr)
            {
                continue;
            }
            switch (tool)
            {
                case Tool::drift:
                    n->edits.driftAmount = std::clamp (start->driftAmount + dy * 0.01, 0.0, 2.0);
                    break;
                case Tool::vibrato:
                    n->edits.vibratoAmount = std::clamp (start->vibratoAmount + dy * 0.01, 0.0, 3.0);
                    break;
                case Tool::formant:
                    n->edits.formantShiftSemitones = std::clamp (start->formantShiftSemitones + dy * 0.05, -12.0, 12.0);
                    break;
                case Tool::gain:
                    n->edits.gainDb = std::clamp (start->gainDb + dy * 0.1, -60.0, 12.0);
                    break;
                case Tool::transition:
                    n->edits.transitionSeconds = std::clamp (start->transitionSeconds + dx * 0.002, 0.005, 0.5);
                    break;
                case Tool::main:
                case Tool::split:
                    break;
            }
        }
    }
    else if (dragMode == DragMode::pitch)
    {
        const auto snap = e.mods.isAltDown() ? editor::PitchSnap::free : pitchSnap;
        const double wanted =
            clicked->detectedMidi + dragNoteStartEdits.pitchOffsetCents / 100.0 + (nowMidi - dragStartMidi);
        const double newOffset = editor::snappedPitchOffsetCents (clicked->detectedMidi, wanted, snap, tuning);
        const double delta = newOffset - dragNoteStartEdits.pitchOffsetCents;
        for (const auto id : dragSnapshot.ids())
        {
            if (auto* n = take->findNote (id))
            {
                n->edits.pitchOffsetCents = dragSnapshot.find (id)->pitchOffsetCents + delta;
            }
        }
    }
    else if (dragMode == DragMode::time)
    {
        double delta = nowSeconds - dragStartSeconds;
        for (const auto id : dragSnapshot.ids()) // never move a note before 0 s
        {
            if (const auto* n = take->findNote (id))
            {
                delta = std::max (delta, -(n->startSeconds + dragSnapshot.find (id)->timeOffsetSeconds));
            }
        }
        for (const auto id : dragSnapshot.ids())
        {
            if (auto* n = take->findNote (id))
            {
                n->edits.timeOffsetSeconds = dragSnapshot.find (id)->timeOffsetSeconds + delta;
            }
        }
    }
    else if (dragMode == DragMode::stretchEnd || dragMode == DragMode::stretchStart)
    {
        auto& edits = take->findNote (clicked->id)->edits;
        const double duration = clicked->durationSeconds();
        const double start0 = clicked->startSeconds + dragNoteStartEdits.timeOffsetSeconds;
        const double end0 = start0 + duration * dragNoteStartEdits.timeStretch;
        if (dragMode == DragMode::stretchEnd)
        {
            edits.timeStretch = std::clamp ((nowSeconds - start0) / duration, minStretch, maxStretch);
        }
        else
        {
            const double stretch = std::clamp ((end0 - std::max (0.0, nowSeconds)) / duration, minStretch, maxStretch);
            edits.timeStretch = stretch;
            edits.timeOffsetSeconds = end0 - duration * stretch - clicked->startSeconds;
        }
    }
    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    if (take != nullptr && dragMode != DragMode::none && dragMode != DragMode::rubberBand && dragMode != DragMode::seek)
    {
        const char* name = "Edit";
        switch (dragMode)
        {
            case DragMode::pitch:
                name = "Move pitch";
                break;
            case DragMode::time:
                name = "Move in time";
                break;
            case DragMode::stretchStart:
            case DragMode::stretchEnd:
                name = "Stretch";
                break;
            case DragMode::parameter:
                name = tool == Tool::transition ? "Transition" : "Note parameter";
                break;
            case DragMode::none:
            case DragMode::rubberBand:
            case DragMode::seek:
                break;
        }
        auto command = dragSnapshot.toCommand (name, *take);
        if (!command.empty())
        {
            editHistory.push (std::move (command));
            editsChanged();
            selectionChanged(); // the inspector shows new values
        }
    }
    dragMode = DragMode::none;
    dragNote.reset();
    rubberBand = {};
    repaint();
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    auto cursorType = juce::MouseCursor::NormalCursor;
    const auto* n = noteAtPoint (e.position);
    const auto hover = n != nullptr ? std::optional<model::NoteId> (n->id) : std::nullopt;
    if (hover != hoveredNote)
    {
        hoveredNote = hover;
        repaint();
    }
    if (n != nullptr && tool == Tool::split)
    {
        cursorType = juce::MouseCursor::IBeamCursor;
    }
    else if (n != nullptr && tool == Tool::transition)
    {
        cursorType = juce::MouseCursor::LeftRightResizeCursor;
    }
    else if (n != nullptr && tool != Tool::main)
    {
        cursorType = juce::MouseCursor::UpDownResizeCursor;
    }
    else if (n != nullptr)
    {
        const auto mode = modeForPress (e, *n);
        cursorType = (mode == DragMode::stretchStart || mode == DragMode::stretchEnd)
                         ? juce::MouseCursor::LeftRightResizeCursor
                         : juce::MouseCursor::UpDownResizeCursor;
    }
    setMouseCursor (cursorType);
}

void PianoRoll::mouseExit (const juce::MouseEvent&)
{
    if (hoveredNote)
    {
        hoveredNote.reset();
        repaint();
    }
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (noteAtPoint (e.position) == nullptr)
    {
        noteSelection.clear();
        selectionChanged();
    }
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto p = toArea (e.position);
    if (e.mods.isCommandDown())
    {
        viewport.zoomTime (std::exp (2.0 * wheel.deltaY), p.x);
    }
    else if (e.mods.isAltDown())
    {
        viewport.zoomPitch (std::exp (2.0 * wheel.deltaY), p.y);
    }
    else
    {
        const double dx = e.mods.isShiftDown() ? wheel.deltaY : wheel.deltaX;
        const double dy = e.mods.isShiftDown() ? 0.0 : wheel.deltaY;
        viewport.scrollTime (-dx * 400.0);
        viewport.scrollPitch (dy * 400.0);
    }
    repaint();
}

void PianoRoll::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    viewport.zoomTime (scaleFactor, toArea (e.position).x);
    repaint();
}

void PianoRoll::nudgeSelection (double cents)
{
    if (take == nullptr || noteSelection.empty())
    {
        return;
    }
    const editor::EditSnapshot snapshot (*take, noteSelection.toVector());
    for (const auto id : noteSelection.noteIds())
    {
        if (auto* n = take->findNote (id))
        {
            n->edits.pitchOffsetCents += cents;
        }
    }
    editHistory.push (snapshot.toCommand ("Nudge pitch", *take));
    editsChanged();
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
    {
        undo();
        return true;
    }
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
        || key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0))
    {
        redo();
        return true;
    }
    if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0) && take != nullptr)
    {
        noteSelection.selectAll (*take);
        selectionChanged();
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::escapeKey)
    {
        if (dragMode != DragMode::none && take != nullptr && dragMode != DragMode::rubberBand)
        {
            dragSnapshot.restore (*take);
            dragMode = DragMode::none;
        }
        else
        {
            noteSelection.clear();
            selectionChanged();
        }
        rubberBand = {};
        repaint();
        return true;
    }
    if (!mods.isAnyModifierKeyDown())
    {
        const auto c = key.getTextCharacter();
        if (c >= '1' && c <= '7')
        {
            setTool (static_cast<Tool> (c - '1'));
            selectionChanged(); // lets the owner update its tool selector
            return true;
        }
        if (c == 'j' || c == 'J')
        {
            joinSelection();
            return true;
        }
        if (c == 'm' || c == 'M')
        {
            editSelection ("Mute", [] (model::Note& note) { note.edits.muted = !note.edits.muted; });
            return true;
        }
    }
    if (key.getKeyCode() == juce::KeyPress::upKey || key.getKeyCode() == juce::KeyPress::downKey)
    {
        const double sign = key.getKeyCode() == juce::KeyPress::upKey ? 1.0 : -1.0;
        nudgeSelection (sign * (mods.isShiftDown() ? 10.0 : 100.0));
        return true;
    }
    return false;
}
} // namespace melisma::ui
