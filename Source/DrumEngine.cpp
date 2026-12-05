#include "DrumEngine.h"
#include "Melville.h"
#include "Roles.h"

namespace thoreau
{

int Sequencer::songEntryAt (const Project& pr, double beat, int& repeat, double& entryStart)
{
    repeat = 0;
    entryStart = 0.0;
    const int n = juce::jlimit (0, kSongMax, pr.songLength.load());
    const double total = pr.songBeats();
    if (n == 0 || total <= 0.0 || beat < 0.0) return -1;
    if (beat >= total)
    {
        if (! pr.songLoops.load()) return -1;
        const double passes = std::floor (beat / total);
        beat -= passes * total;
        entryStart = passes * total;
    }

    double start = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const auto& pt = pr.patterns[(size_t) juce::jlimit (0, kPatterns - 1, pr.songPattern[(size_t) i].load())];
        const double one = pt.beats();
        const double len = one * juce::jmax (1, pr.songRepeats[(size_t) i].load());
        if (beat < start + len)
        {
            repeat = (int) std::floor ((beat - start) / one);
            entryStart += start;
            return i;
        }
        start += len;
    }
    return -1;
}

//==============================================================================
DrumEngine::DrumEngine (Project& p) : project (p)
{
}

DrumEngine::~DrumEngine()
{
    netOut.stop();
}

void DrumEngine::setClockSource (ClockSource c)
{
    clock = c;
    stopRequested = true;
}

void DrumEngine::setPlayMode (PlayMode m)
{
    mode = m;
}

void DrumEngine::play()
{
    if (clock.load() == ClockSource::internal)
        playRequested = true;
}

void DrumEngine::stop()
{
    stopRequested = true;
}

void DrumEngine::selectPattern (int p)
{
    p = juce::jlimit (0, kPatterns - 1, p);
    if (uiRolling.load() && mode.load() == PlayMode::pattern)
        queuedPattern = p;
    else
    {
        currentPattern = p;
        queuedPattern = -1;
    }
}

void DrumEngine::audition (int track, float velocity) noexcept
{
    if (! juce::isPositiveAndBelow (track, kTracks)) return;
    const auto scope = auditionFifo.write (1);
    if (scope.blockSize1 > 0) auditions[(size_t) scope.startIndex1] = { track, velocity };
}

bool DrumEngine::popRecordedHit (RecordedHit& h)
{
    const auto scope = recordFifo.read (1);
    if (scope.blockSize1 == 0) return false;
    h = recorded[(size_t) scope.startIndex1];
    return true;
}

bool DrumEngine::setNetworkEnabled (bool on, const juce::String& name, juce::String& error)
{
    if (on)
    {
        if (! netOut.start (name, error))
        {
            networkOn = false;
            return false;
        }
        networkOn = true;
        return true;
    }
    networkOn = false;
    netOut.stop();
    return true;
}

//==============================================================================
// Audio

void DrumEngine::prepare (double sr, int maxBlockSize, int outputLatency)
{
    sampleRate = sr;
    maxBlock = juce::jmax (64, maxBlockSize);
    for (auto& tv : voices)
    {
        for (auto& v : tv.v) v.prepare (sr);
        for (auto& d : tv.drums) d.prepare (sr);
    }
    trackBuf.setSize (kTracks, maxBlock);
    closeBuf.setSize (kTracks, maxBlock);
    bleedBuf.setSize (kTracks, maxBlock);
    bleedDelay = juce::jlimit (1, 120, (int) (0.0011 * sr));             // ~35 cm away
    bleedCoef = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 5500.0 / sr));   // off-axis: duller
    mixBuf.setSize (2, maxBlock);
    bus.prepare (sr, maxBlock);
    if (bus.getKit() != project.kit.load()) bus.setKit (project.kit.load());
    const int ch = individualOuts.load() ? 2 + kTracks + 4 : 2;
    netChannels = ch;
    netBuf.setSize (ch, maxBlock);
    netPtrs.assign ((size_t) ch, nullptr);
    midiCollector.reset (sr);
    midiBlock.ensureSize (4096);
    internalRolling = false;
    chase.reset();
    netOut.prepare (sr, ch, juce::jmax (0, outputLatency) + maxBlock);
}

void DrumEngine::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    prepare (d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples(), d->getOutputLatencyInSamples());
}

void DrumEngine::audioDeviceStopped()
{
}

void DrumEngine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                                                   int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    process (inputs, numInputs, outputs, numOutputs, numSamples);
}

void DrumEngine::kitChanged()
{
    bus.setKit (project.kit.load());
    melville::setDrumMics (KitBus::hasMics (project.kit.load()));
    const auto k = kitRoles (project);
    hatClosed = k.find (Role::hatClosed);
    hatOpenPad = k.find (Role::hatOpen);
    hatPedalPad = k.find (Role::hatPedal);
    snarePad = k.find (Role::snare);
    for (int t = 0; t < kTracks; ++t) padRole[(size_t) t] = (int) k.role[(size_t) t];
    setupBleed();
}

void DrumEngine::setupBleed() noexcept
{
    // how loud each drum is in each close mic (dB), by what they are: the snare mic is full of hats,
    // the tom mics hear the snare and cymbals, the kick mic (inside the drum) hears little
    const auto k = kitRoles (project);
    enum G { kick, snare, hat, tom, cym, other };
    auto group = [] (Role r)
    {
        switch (r)
        {
            case Role::kick: return kick;
            case Role::snare: case Role::rimshot: case Role::sidestick: return snare;
            case Role::hatClosed: case Role::hatOpen: case Role::hatPedal: return hat;
            case Role::tom: return tom;
            case Role::crash: case Role::ride: case Role::rideBell: case Role::china: case Role::splash: return cym;
            default: return other;
        }
    };
    //                         from: kick   snare  hat    tom    cym    other      (mic below)
    static const float db[6][6] = { { -99,  -26,   -34,   -30,   -36,   -99 },    // kick
                                    { -22,  -99,   -13,   -24,   -21,   -99 },    // snare
                                    { -26,  -10,   -99,   -24,   -18,   -99 },    // hat
                                    { -24,  -15,   -21,   -19,   -17,   -99 },    // tom
                                    { -24,  -12,   -15,   -15,   -14,   -99 },    // cymbal
                                    { -99,  -99,   -99,   -99,   -99,   -99 } };  // other
    const bool mics = KitBus::hasMics (project.kit.load());
    for (int m = 0; m < kTracks; ++m)
        for (int d = 0; d < kTracks; ++d)
        {
            float g = 0.0f;
            const auto& sm = project.slotFor (m).model;
            const auto& sd = project.slotFor (d).model;
            // (the same drum's other pads - a rimshot and its snare - are the same mic: no bleed)
            const bool real = sm.kind != Kind::analog && sd.kind != Kind::analog && sm.machine <= 0.0f && sd.machine <= 0.0f;
            const bool sameDrum = group (k.role[(size_t) m]) == group (k.role[(size_t) d]) && group (k.role[(size_t) m]) != tom && group (k.role[(size_t) m]) != cym;
            if (mics && real && m != d && ! sameDrum)
            {
                const float v = db[group (k.role[(size_t) m])][group (k.role[(size_t) d])];
                if (v > -90.0f) g = juce::Decibels::decibelsToGain (v);
            }
            bleedGain[(size_t) m][(size_t) d] = g;
        }
    bool any = false;
    for (auto& row : bleedGain) for (float g : row) any = any || g > 0.0f;
    bleedOn = any;
}

void DrumEngine::addBleed (int n) noexcept
{
    // close mics = the drum + the rest of the kit, a touch late and dull; the overheads and room
    // hear the drums themselves (they're mics of their own)
    const bool on = bleedOn.load (std::memory_order_relaxed);
    for (int m = 0; m < kTracks; ++m)
    {
        float* c = closeBuf.getWritePointer (m);
        juce::FloatVectorOperations::copy (c, trackBuf.getReadPointer (m), n);
        if (! on) continue;
        float* b = bleedBuf.getWritePointer (m);
        juce::FloatVectorOperations::clear (b, n);
        for (int d = 0; d < kTracks; ++d)
            if (const float g = bleedGain[(size_t) m][(size_t) d]; g > 0.0f)
                juce::FloatVectorOperations::addWithMultiply (b, trackBuf.getReadPointer (d), g, n);
        auto& line = bleedLine[(size_t) m];
        float lp = bleedLp[(size_t) m];
        int w = bleedWrite;
        for (int i = 0; i < n; ++i)
        {
            line[(size_t) w] = b[i];
            lp += (line[(size_t) ((w - bleedDelay + 128) & 127)] - lp) * bleedCoef;
            c[i] += lp;
            w = (w + 1) & 127;
        }
        bleedLp[(size_t) m] = std::abs (lp) < 1.0e-20f ? 0.0f : lp;
    }
    bleedWrite = (bleedWrite + n) & 127;
}

void DrumEngine::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    midiCollector.addMessageToQueue (m);
}

void DrumEngine::process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples) noexcept
{
    curInputs = inputs;
    curNumInputs = inputs != nullptr ? numInputs : 0;
    for (int o = 0; o < numOutputs; ++o)
        if (outputs[o] != nullptr)
            juce::FloatVectorOperations::clear (outputs[o], numSamples);

    for (int done = 0; done < numSamples;)
    {
        const int n = juce::jmin (maxBlock, numSamples - done);
        renderChunk (outputs, numOutputs, done, n);
        done += n;
    }
}

void DrumEngine::chokeTrack (int track, double at, double seconds) noexcept
{
    if (! juce::isPositiveAndBelow (track, kTracks)) return;
    auto& other = voices[(size_t) track];
    for (auto& v : other.v)     if (v.isActive()) v.release (at);
    for (auto& d : other.drums) if (d.isActive()) d.choke (at, seconds);
}

void DrumEngine::trigger (int track, float velocity, double onset, float decayScale, float toneShift) noexcept
{
    auto& tr = project.tracks[(size_t) track];
    auto& tv = voices[(size_t) track];
    const auto& slot = project.slotFor (track);
    const auto* sample = tr.sample.load();
    auto params = tr.voiceParams();
    params.decay *= decayScale;              // (a half-open hat: the pedal shortens it)
    params.tone = juce::jlimit (0.0f, 1.0f, params.tone + toneShift);   // (where the e-kit says it was hit)
    params.style = slot.model.kind == Kind::analog ? slot.model.analogStyle : 0;
    const double at = juce::jmax (0.0, onset);

    // closing the hats (etc.) silences the drum this one chokes
    if (juce::isPositiveAndBelow (slot.chokes, kTracks) && slot.chokes != track)
        chokeTrack (slot.chokes, at, 0.045);

    if (sample != nullptr || slot.model.kind == Kind::analog)
    {
        // one hit at a time per drum: the previous one fades out as this one starts
        for (auto& v : tv.v)
            if (v.isActive()) v.release (at);
        for (auto& d : tv.drums)
            if (d.isActive()) d.choke (at, 0.02);
        auto& v = tv.v[(size_t) tv.next];
        tv.next ^= 1;
        v.trigger (slot.model.kind == Kind::analog ? slot.model.analog : instrumentOf (track), params, velocity, sample, onset);
    }
    else
    {
        // acoustic: a drum that's ringing takes the new hit on top, like the real thing
        for (auto& v : tv.v)
            if (v.isActive()) v.release (at);
        const uint32_t seed = (hitCount++ * 2654435761u) ^ (uint32_t) (track * 40503);
        auto& d = tv.drums[(size_t) tv.cur];
        if (onset >= 0.0 && d.isActive() && ! d.isChoked() && d.matches (slot.model, params))
            d.excite (velocity, onset, seed);
        else
        {
            tv.cur ^= 1;
            auto& fresh = tv.drums[(size_t) tv.cur];
            if (fresh.isActive()) fresh.choke (at, 0.03);   // the one before last: let go
            fresh.start (slot.model, params, velocity, onset, seed);
        }

        // the snare's wires answer the kick and the toms (they buzz along, as on a real kit)
        const int sn = snarePad.load (std::memory_order_relaxed);
        if ((slot.model.kind == Kind::kick || slot.model.kind == Kind::tom) && slot.model.machine <= 0.0f
             && juce::isPositiveAndBelow (sn, kTracks) && sn != track)
        {
            const auto& ss = project.slotFor (sn);
            if (ss.model.kind == Kind::snare && ss.model.machine <= 0.0f && project.tracks[(size_t) sn].sample.load() == nullptr)
            {
                float level = 0.0f;
                if (slot.model.kind == Kind::kick)
                    level = 0.22f * velocity;
                else
                {
                    const float apart = std::abs (std::log2 (juce::jmax (1.0f, slot.model.pitch) / juce::jmax (1.0f, ss.model.pitch)));
                    level = 0.4f * velocity * std::exp (-1.5f * apart);
                }
                auto& sv = voices[(size_t) sn];
                auto& sd = sv.drums[(size_t) sv.cur];
                const auto sp = project.tracks[(size_t) sn].voiceParams();
                if (! (sd.isActive() && ! sd.isChoked() && sd.matches (ss.model, sp)))
                {
                    if (sd.isActive()) { sv.cur ^= 1; }
                    sv.drums[(size_t) sv.cur].prime (ss.model, sp);
                }
                sv.drums[(size_t) sv.cur].sympathy (level, at + 0.0005 * sampleRate.load());
            }
        }
    }

    float prev = trackHit[(size_t) track].load (std::memory_order_relaxed);
    if (velocity > prev) trackHit[(size_t) track].store (velocity, std::memory_order_relaxed);
    prev = kitHit[(size_t) track].load (std::memory_order_relaxed);
    if (velocity > prev) kitHit[(size_t) track].store (juce::jmax (0.01f, velocity), std::memory_order_relaxed);
}

//==============================================================================
void DrumEngine::playNote (int note, float velocity, double onset, double beat) noexcept
{
    if (const int l = learning.load (std::memory_order_relaxed); juce::isPositiveAndBelow (l, kTracks))
    {
        project.pads.pads[(size_t) l].set (note, true);
        learnt = note;
        learning = -1;
    }

    const auto& pads = project.pads;
    const bool padsOnly = pads.padsOnly.load (std::memory_order_relaxed);
    const int hc = hatClosed.load (std::memory_order_relaxed), ho = hatOpenPad.load (std::memory_order_relaxed);
    // the pedal decides how open the hats are (not the pedal's own note: that's its chick)
    const bool pedal = hatPedalSeen.load (std::memory_order_relaxed) && pads.hatCC.load (std::memory_order_relaxed) >= 0 && note != 44;
    const float open = hatOpen.load (std::memory_order_relaxed);
    juce::uint32 played = 0;
    for (int t = 0; t < kTracks; ++t)
    {
        const auto& pad = pads.pads[(size_t) t];
        const bool own = ! padsOnly && project.tracks[(size_t) t].midiNote.load (std::memory_order_relaxed) == note;
        if (! own && ! pad.has (note)) continue;
        int target = t;
        float decayScale = 1.0f;
        if (pedal && (t == hc || t == ho))
        {
            if (open < 0.12f) target = hc >= 0 ? hc : t;
            else
            {
                target = ho >= 0 ? ho : t;
                if (target == ho) decayScale = 0.2f + 0.8f * open;
            }
        }
        if ((played >> target) & 1u) continue;
        played |= 1u << target;
        const float v = project.pads.pads[(size_t) target].shape (velocity);
        // where it was hit: a snare or tom brighter and thinner out towards the edge; a ride pingier
        // near the bell, washier at the edge
        float shift = 0.0f;
        const auto role = (Role) padRole[(size_t) target].load (std::memory_order_relaxed);
        if (const float sp = snarePos.load (std::memory_order_relaxed); sp >= 0.0f && (role == Role::snare || role == Role::tom))
            shift = 0.4f * (sp - 0.3f);
        else if (const float rp = ridePos.load (std::memory_order_relaxed); rp >= 0.0f && role == Role::ride)
            shift = 0.35f * (0.4f - rp);
        trigger (target, v, onset, decayScale, shift);
        recordHit (target, v, beat);
    }
}

void DrumEngine::chokeNote (int note, double onset) noexcept
{
    // the cymbals (and hats) that note plays
    const bool padsOnly = project.pads.padsOnly.load (std::memory_order_relaxed);
    for (int t = 0; t < kTracks; ++t)
    {
        const bool own = ! padsOnly && project.tracks[(size_t) t].midiNote.load (std::memory_order_relaxed) == note;
        if (! own && ! project.pads.pads[(size_t) t].has (note)) continue;
        const auto role = (Role) padRole[(size_t) t].load (std::memory_order_relaxed);
        const bool metal = role == Role::crash || role == Role::ride || role == Role::rideBell || role == Role::china
                        || role == Role::splash || role == Role::hatOpen || role == Role::hatClosed || isMetal (project.slotFor (t).model.kind);
        if (metal) chokeTrack (t, juce::jmax (0.0, onset), 0.05);
    }
}

void DrumEngine::hatPedal (float closed, double onset, double) noexcept
{
    const float open = 1.0f - juce::jlimit (0.0f, 1.0f, closed);
    const float was = hatOpen.exchange (open);
    hatPedalSeen = true;
    // the hats shut: an open hat ringing stops (the pedal's chick is its own note, 44)
    if (open < 0.1f && was >= 0.1f)
        chokeTrack (hatOpenPad.load (std::memory_order_relaxed), juce::jmax (0.0, onset), 0.06);
}

//==============================================================================
void DrumEngine::detectTriggers (int start, int n, double beat0, double beat1) noexcept
{
    const float sr = (float) sampleRate.load (std::memory_order_relaxed);
    // a hit: its level now against its level this long ago (longer than any drum's attack takes to rise)
    const int lookBack = juce::jlimit (1, 1023, (int) (0.004f * sr));
    auto onePole = [sr] (float hz) { return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * hz / sr); };
    const float aLow = onePole (140.0f), aMidHp = onePole (120.0f), aMidLp = onePole (3500.0f), aHigh = onePole (4000.0f), aDc = onePole (30.0f);

    for (int i = 0; i < kTriggerInputs; ++i)
    {
        auto& in = project.triggers[(size_t) i];
        auto& d = detectors[(size_t) i];
        const float* x = i < curNumInputs && curInputs[i] != nullptr ? curInputs[i] + start : nullptr;
        if (x == nullptr || ! in.on.load (std::memory_order_relaxed))
        {
            d.scanLeft = -1; d.holdoff = 0;
            continue;
        }
        const int focus = in.focus.load (std::memory_order_relaxed);
        const float threshDb = in.threshDb.load (std::memory_order_relaxed);
        const float thr = juce::Decibels::decibelsToGain (threshDb);
        const float range = juce::jmax (3.0f, in.rangeDb.load (std::memory_order_relaxed));
        const float retrig = juce::jmax (5.0f, in.retrigMs.load (std::memory_order_relaxed)) * 0.001f;
        const int holdSamples = (int) (retrig * sr);
        const float holdCoef = std::exp (-1.0f / (0.025f * sr));     // what came just before (its peaks, releasing over 25 ms)
        const int track = juce::jlimit (0, kTracks - 1, in.track.load (std::memory_order_relaxed));
        // the hit's peak: a kick's (through LOW) comes later than a hat's
        const int scanSamples = juce::jmax (1, (int) ((focus == TriggerInput::high ? 0.0015f : focus == TriggerInput::low ? 0.005f : 0.003f) * sr));
        float level = 0.0f;

        for (int s = 0; s < n; ++s)
        {
            float y = x[s];
            switch (focus)
            {
                case TriggerInput::low:
                    d.lpZ += aLow * (y - d.lpZ); d.lpZ2 += aLow * (d.lpZ - d.lpZ2); y = d.lpZ2; break;
                case TriggerInput::mid:
                    d.hpZ += aMidHp * (y - d.hpZ); y -= d.hpZ; d.lpZ += aMidLp * (y - d.lpZ); y = d.lpZ; break;
                case TriggerInput::high:
                    d.hpZ += aHigh * (y - d.hpZ); y -= d.hpZ; break;
                default:
                    d.hpZ += aDc * (y - d.hpZ); y -= d.hpZ; break;
            }
            const float a = std::abs (y);
            level = juce::jmax (level, a);
            // a hit: over the threshold, and well over what was just before (so a drum's own ring,
            // or a hit ringing on, never sets it off; a new hit on top of the ring still does)
            const float earlier = d.before[(size_t) ((d.beforePos - lookBack + 1024) & 1023)];
            const bool onset = a > thr && a > 2.0f * earlier;
            d.decay = juce::jmax (a, d.decay * holdCoef);
            d.before[(size_t) d.beforePos] = d.decay;
            d.beforePos = (d.beforePos + 1) & 1023;

            if (d.scanLeft >= 0)
            {
                d.scanPeak = juce::jmax (d.scanPeak, a);
                if (--d.scanLeft < 0)
                {
                    // the hit: as loud as its peak, from where it started
                    const float peakDb = juce::Decibels::gainToDecibels (d.scanPeak, -100.0f);
                    const float vel = juce::jlimit (0.05f, 1.0f, 0.05f + 0.95f * (peakDb - threshDb) / range);
                    const int onsetSample = juce::jmax (0, s - scanSamples);
                    trigger (track, vel, (double) onsetSample);
                    recordHit (track, vel, beat0 + (beat1 - beat0) * onsetSample / juce::jmax (1, n));
                    trigHit[(size_t) i].store (vel, std::memory_order_relaxed);
                }
            }
            else if (d.holdoff > 0)
                --d.holdoff;
            else if (onset)
            {
                d.scanLeft = scanSamples;
                d.scanPeak = a;
                d.holdoff = holdSamples;
            }
        }
        if (level > trigLevel[(size_t) i].load (std::memory_order_relaxed)) trigLevel[(size_t) i].store (level, std::memory_order_relaxed);
    }
}

void DrumEngine::scheduleHit (const Sequencer::Hit& h, double beat0, double beat1, int n) noexcept
{
    const double span = beat1 - beat0;
    const double onset = span > 0.0 ? (h.beat - beat0) / span * n : 0.0;
    trigger (h.track, h.velocity, onset);
    // inside MELVILLE the step plays ALCOTT's instruments too: pad k on channel k, with its MIDI note
    if (melville::isHosted())
        melville::postNote (h.track + 1, project.tracks[(size_t) h.track].midiNote.load (std::memory_order_relaxed),
                            h.velocity, chunkStart + juce::jmax (0, (int) onset));
}

void DrumEngine::scheduleSpan (double scanFrom, double beat0, double beat1, int n, bool catchUp) noexcept
{
    if (beat1 <= scanFrom) return;

    // Catching up with tape that is already rolling: hits from just before still sound, part-way in.
    if (catchUp)
    {
        const double perSample = (beat1 - beat0) / juce::jmax (1, n);
        const double back = catchUpSeconds * sampleRate.load() * perSample;
        scanFrom -= back;
        catchUps.fetch_add (1, std::memory_order_relaxed);
    }

    auto onHit = [&] (const Sequencer::Hit& h) { scheduleHit (h, beat0, beat1, n); };

    if (mode.load() == PlayMode::song)
    {
        Sequencer::hitsInSong (project, juce::jmax (0.0, scanFrom), beat1, onHit);
        return;
    }

    // Pattern mode: the queued pattern takes over at the end of the current one.
    double from = juce::jmax (0.0, scanFrom);
    for (int guard = 0; guard < 4 && from < beat1; ++guard)
    {
        const int cur = currentPattern.load();
        const double len = project.patterns[(size_t) cur].beats();
        const double passEnd = patternStart + (std::floor ((from - patternStart) / len + 1.0e-9) + 1.0) * len;
        const int q = queuedPattern.load();
        if (q >= 0 && passEnd < beat1)
        {
            Sequencer::hitsInPattern (project, cur, patternStart, from, passEnd, onHit);
            currentPattern = q;
            queuedPattern = -1;
            patternStart = passEnd;
            from = passEnd;
            continue;
        }
        Sequencer::hitsInPattern (project, cur, patternStart, from, beat1, onHit);
        break;
    }
}

void DrumEngine::recordHit (int track, float velocity, double beat) noexcept
{
    if (! liveRecord.load() || ! lastSpanRolling || beat < 0.0) return;

    int pattern = currentPattern.load();
    double start = patternStart;
    if (mode.load() == PlayMode::song)
    {
        int rep = 0;
        const int e = Sequencer::songEntryAt (project, beat, rep, start);
        if (e < 0) return;
        pattern = project.songPattern[(size_t) e].load();
    }
    const auto& pt = project.patterns[(size_t) pattern];
    const int spb = juce::jmax (1, pt.stepsPerBeat.load());
    const int len = juce::jmax (1, pt.length.load());
    const double pos = (beat - start) * spb;
    auto g = (juce::int64) std::llround (pos);
    const int step = (int) (((g % len) + len) % len);
    const int value = velocity > 0.9f ? 3 : velocity > 0.55f ? 2 : 1;
    // the feel: exactly how hard, and how far off the step (swing allowed for)
    const double swungGrid = (double) g + ((step & 1) ? Sequencer::swingShift (project, spb) : 0.0);
    const int nudge = juce::jlimit (-64, 63, (int) std::lround ((pos - swungGrid) * 128.0));
    const int vel = juce::jlimit (1, 127, (int) std::lround (velocity * 127.0f));

    const auto scope = recordFifo.write (1);
    if (scope.blockSize1 > 0) recorded[(size_t) scope.startIndex1] = { pattern, step, track, value, vel, nudge };
}

void DrumEngine::renderChunk (float* const* outputs, int numOutputs, int start, int n) noexcept
{
    chunkStart = start;
    const double sr = sampleRate.load (std::memory_order_relaxed);
    // our frame number for this block: inside MELVILLE its frame clock (shared by every part),
    // on our own the Hawthorne Link stream's
    const juce::uint64 frame0 = melville::isHosted() ? (juce::uint64) (melville::currentFrame() + start) : netOut.getNextFrame();

    //--------------------------------------------------------------------------
    // Where we are in the music for this block
    double beat0 = 0.0, beat1 = 0.0, scanFrom = 0.0;
    bool rolling = false, jumped = false, catchUp = false;
    TapeChase::Tempo tempo { project.bpm.load(), project.beatsPerBar.load(), 0.0 };

    if (stopRequested.exchange (false))
    {
        internalRolling = false;
        chase.reset();
    }

    if (clock.load() == ClockSource::internal)
    {
        uiSynced = false;
        uiTapeRec = false;
        uiReelTempo = false;
        if (playRequested.exchange (false))
        {
            internalRolling = true;
            internalBeat = 0.0;
            patternStart = 0.0;
            jumped = true;
        }
        rolling = internalRolling;
        beat0 = internalBeat;
        beat1 = beat0 + (double) n * tempo.bpm / (60.0 * sr);
        scanFrom = beat0;
        if (rolling)
        {
            internalBeat = beat1;
            if (mode.load() == PlayMode::song && ! project.songLoops.load() && beat0 >= project.songBeats())
                internalRolling = rolling = false;     // end of the song
        }
    }
    else
    {
        hawthorne::NetSender::TapeClock c;
        bool have = false;
        if (melville::isHosted())
            have = getHostedClock (c, (juce::int64) frame0);   // inside MELVILLE: its transport, no network
        else
        have = networkOn.load() && netOut.getTapeClock (c);
        const auto span = chase.advance (c, have, netOut.getSession(), frame0, n, sr, tempo, juce::Time::getMillisecondCounter());
        rolling = span.rolling;
        beat0 = span.beat0; beat1 = span.beat1; scanFrom = span.scanFrom;
        jumped = span.jumped;
        catchUp = span.jumped;
        tempo = span.tempo;
        uiSynced = span.synced;
        uiTapeRec = span.recording;
        uiReelTempo = span.reelTempo;
        uiTapePos = span.tapePos0;
        if (jumped)
            patternStart = 0.0;    // after a locate, the pattern is taken to have looped from bar 1
    }

    if (jumped && mode.load() == PlayMode::pattern)
    {
        const int q = queuedPattern.exchange (-1);
        if (q >= 0) currentPattern = q;
    }

    if (rolling)
        scheduleSpan (scanFrom, beat0, beat1, n, catchUp);

    lastSpanBeat0 = beat0; lastSpanBeat1 = beat1; lastSpanRolling = rolling; lastSpanN = n;

    //--------------------------------------------------------------------------
    // Pads and MIDI: play now (and into the pattern when live recording)
    {
        const auto scope = auditionFifo.read (auditionFifo.getNumReady());
        auto play = [&] (int s0, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const auto& a = auditions[(size_t) (s0 + i)];
                trigger (a.track, a.velocity, 0.0);
                recordHit (a.track, a.velocity, beat0);
            }
        };
        play (scope.startIndex1, scope.blockSize1);
        play (scope.startIndex2, scope.blockSize2);
    }
    midiBlock.clear();
    midiCollector.removeNextBlockOfMessages (midiBlock, n);
    for (const auto meta : midiBlock)
    {
        const auto m = meta.getMessage();
        const double onset = juce::jlimit (0, n - 1, meta.samplePosition);
        const double beat = beat0 + (beat1 - beat0) * onset / n;
        if (m.isNoteOn())
            playNote (m.getNoteNumber(), m.getFloatVelocity(), onset, beat);
        else if (m.isController() && m.getControllerNumber() == project.pads.hatCC.load (std::memory_order_relaxed))
            hatPedal ((float) m.getControllerValue() / 127.0f, onset, beat);
        else if (m.isController() && m.getControllerNumber() == 16)
            snarePos = (float) m.getControllerValue() / 127.0f;
        else if (m.isController() && m.getControllerNumber() == 17)
            ridePos = (float) m.getControllerValue() / 127.0f;
        else if (m.isAftertouch() && m.getAfterTouchValue() >= 64)
            chokeNote (m.getNoteNumber(), onset);         // a cymbal grabbed: it stops
    }

    // audio in -> drums
    if (curNumInputs > 0)
        detectTriggers (start, n, beat0, beat1);

    //--------------------------------------------------------------------------
    // Voices -> tracks -> the kit's mics and bus -> master
    bool anySolo = false, anyMixSolo = false;
    for (auto& tr : project.tracks)
    {
        anySolo = anySolo || tr.solo.load (std::memory_order_relaxed);
        anyMixSolo = anyMixSolo || tr.mixSolo.load (std::memory_order_relaxed);
    }

    std::array<const float*, kTracks> trackPtrs {};
    for (int t = 0; t < kTracks; ++t)
    {
        float* tb = trackBuf.getWritePointer (t);
        juce::FloatVectorOperations::clear (tb, n);
        auto& tv = voices[(size_t) t];
        for (auto& v : tv.v) v.render (tb, n);
        for (auto& d : tv.drums)
        {
            if (! d.isActive()) continue;
            // a fresh drum that was choked (the one before last) may still render a few ms
            d.render (tb, n);
        }

        // the pattern rows' mute / solo: the drum doesn't play (anywhere). Its own output is the
        // drum as it is - like a close mic or a drum machine's voice out; level and pan are the mix's
        const auto& tr = project.tracks[(size_t) t];
        const bool audible = ! tr.mute.load (std::memory_order_relaxed) && (! anySolo || tr.solo.load (std::memory_order_relaxed));
        if (! audible) juce::FloatVectorOperations::clear (tb, n);
        const bool inMix = ! tr.mixMute.load (std::memory_order_relaxed) && (! anyMixSolo || tr.mixSolo.load (std::memory_order_relaxed));

        float peak = 0.0f;
        for (int i = 0; i < n; ++i) peak = juce::jmax (peak, std::abs (tb[i]));
        if (peak > trackPeak[(size_t) t].load (std::memory_order_relaxed)) trackPeak[(size_t) t].store (peak, std::memory_order_relaxed);

        const auto& slot = project.slotFor (t);
        auto& sd = sends[(size_t) t];
        sd.pan = tr.pan.load (std::memory_order_relaxed);
        sd.close = slot.close; sd.oh = slot.oh; sd.room = slot.room; sd.fx = slot.fx;
        sd.mix = inMix ? juce::Decibels::decibelsToGain (tr.levelDb.load (std::memory_order_relaxed), -59.9f) : 0.0f;
        if (peak * sd.mix > mixPeak[(size_t) t].load (std::memory_order_relaxed)) mixPeak[(size_t) t].store (peak * sd.mix, std::memory_order_relaxed);
        trackPtrs[(size_t) t] = tb;
    }

    KitBus::MixLevels ml;
    ml.ohDb = project.ohDb.load (std::memory_order_relaxed);
    ml.roomDb = project.roomDb.load (std::memory_order_relaxed);
    ml.oh = ! project.ohMute.load (std::memory_order_relaxed);
    ml.room = ! project.roomMute.load (std::memory_order_relaxed);
    // nothing has sounded for a while (every room and echo tail long gone): skip the mics, room and
    // bus - FULLER sitting idle was most of MELVILLE's audio work
    bool anySound = false;
    for (int t = 0; t < kTracks && ! anySound; ++t)
        anySound = juce::FloatVectorOperations::findMaximum (trackPtrs[(size_t) t], n) > 1.0e-6f
                || juce::FloatVectorOperations::findMinimum (trackPtrs[(size_t) t], n) < -1.0e-6f;
    quietSamples = anySound ? 0 : quietSamples + n;
    addBleed (n);
    if (quietSamples > (juce::int64) (sampleRate.load (std::memory_order_relaxed) * 8.0))
        bus.silence (mixBuf.getWritePointer (0), mixBuf.getWritePointer (1), n);
    else
    {
        std::array<const float*, kTracks> closePtrs {};
        for (int t = 0; t < kTracks; ++t) closePtrs[(size_t) t] = closeBuf.getReadPointer (t);
        bus.process (trackPtrs.data(), sends, ml, mixBuf.getWritePointer (0), mixBuf.getWritePointer (1), n, closePtrs.data());
    }
    {
        auto stemPeak = [n] (const float* a, const float* b)
        {
            const auto ra = juce::FloatVectorOperations::findMinAndMax (a, n), rb = juce::FloatVectorOperations::findMinAndMax (b, n);
            return juce::jmax (-ra.getStart(), ra.getEnd(), -rb.getStart(), rb.getEnd());
        };
        const float o = stemPeak (bus.overheadStem (0), bus.overheadStem (1)), r = stemPeak (bus.roomStem (0), bus.roomStem (1));
        if (o > ohPeak.load (std::memory_order_relaxed)) ohPeak.store (o, std::memory_order_relaxed);
        if (r > roomPeak.load (std::memory_order_relaxed)) roomPeak.store (r, std::memory_order_relaxed);
    }

    // Master: level, then a soft knee above -6 dBFS so a pile-up never clips harshly.
    const float master = juce::Decibels::decibelsToGain (project.masterDb.load (std::memory_order_relaxed), -59.9f);
    for (int ch = 0; ch < 2; ++ch)
    {
        float* d = mixBuf.getWritePointer (ch);
        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float x = d[i] * master;
            const float ax = std::abs (x);
            if (ax > 0.5f) x = std::copysign (0.5f + 0.5f * std::tanh ((ax - 0.5f) / 0.5f), x);
            d[i] = x;
            peak = juce::jmax (peak, std::abs (x));
        }
        if (peak > masterPeak[(size_t) ch].load (std::memory_order_relaxed)) masterPeak[(size_t) ch].store (peak, std::memory_order_relaxed);
    }

    //--------------------------------------------------------------------------
    // Out: this PC's outputs, and Hawthorne Link
    if (localOut.load (std::memory_order_relaxed) || melville::isHosted())
        for (int ch = 0; ch < juce::jmin (2, numOutputs); ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::copy (outputs[ch] + start, mixBuf.getReadPointer (ch), n);

    // inside MELVILLE the kit's separate outs are jacks on its patch panel: each voice after
    // its level, then the overheads and room
    if (melville::isHosted() && numOutputs >= 2 + kTracks + 4)
    {
        auto put = [&] (int o, const float* src) { if (outputs[o] != nullptr && src != nullptr) juce::FloatVectorOperations::copy (outputs[o] + start, src, n); };
        for (int t = 0; t < kTracks; ++t) put (2 + t, closeBuf.getReadPointer (t));
        put (2 + kTracks,     bus.overheadStem (0));
        put (2 + kTracks + 1, bus.overheadStem (1));
        put (2 + kTracks + 2, bus.roomStem (0));
        put (2 + kTracks + 3, bus.roomStem (1));
    }

    const int nc = netChannels.load (std::memory_order_relaxed);
    if (networkOn.load (std::memory_order_relaxed) && (int) netPtrs.size() >= nc)
    {
        netPtrs[0] = mixBuf.getReadPointer (0);
        netPtrs[1] = mixBuf.getReadPointer (1);
        if (nc >= 2 + kTracks + 4)
        {
            for (int t = 0; t < kTracks; ++t)
                netPtrs[(size_t) (2 + t)] = closeBuf.getReadPointer (t);
            netPtrs[(size_t) (2 + kTracks)]     = bus.overheadStem (0);
            netPtrs[(size_t) (2 + kTracks + 1)] = bus.overheadStem (1);
            netPtrs[(size_t) (2 + kTracks + 2)] = bus.roomStem (0);
            netPtrs[(size_t) (2 + kTracks + 3)] = bus.roomStem (1);
        }
        netOut.push (netPtrs.data(), nc, n);
    }

    //--------------------------------------------------------------------------
    // Display
    uiRolling.store (rolling, std::memory_order_relaxed);
    uiBeat.store (rolling || clock.load() == ClockSource::hawthorne ? beat0 : 0.0, std::memory_order_relaxed);
    uiBpm.store (tempo.bpm, std::memory_order_relaxed);
    uiBeatsPerBar.store (tempo.beatsPerBar, std::memory_order_relaxed);

    int pat = currentPattern.load(), step = -1, entry = -1;
    double pStart = patternStart;
    if (rolling && beat0 >= 0.0)
    {
        if (mode.load() == PlayMode::song)
        {
            int rep = 0;
            entry = Sequencer::songEntryAt (project, beat0, rep, pStart);
            if (entry >= 0) pat = project.songPattern[(size_t) entry].load();
        }
        if (entry >= 0 || mode.load() == PlayMode::pattern)
        {
            const auto& pt = project.patterns[(size_t) pat];
            const auto g = (juce::int64) std::floor ((beat0 - pStart) * pt.stepsPerBeat.load() + 1.0e-9);
            step = (int) (g % juce::jmax (1, pt.length.load()));
        }
    }
    uiPattern.store (pat, std::memory_order_relaxed);
    uiStep.store (step, std::memory_order_relaxed);
    uiEntry.store (entry, std::memory_order_relaxed);
}

bool DrumEngine::getHostedClock (hawthorne::NetSender::TapeClock& c, juce::int64 frame) const
{
   #if defined (MELVILLE_HOSTED) && MELVILLE_HOSTED
    double pos = 0.0, rate = 0.0; int fl = 0;
    if (! melville::tapePositionAt (frame, pos, rate, fl)) return false;
    auto& t = melville::transport();
    // MELVILLE's tape counts the reel's samples, which run at the reel's own rate; the chase
    // counts beats in ours, so a reel at 44.1 kHz on a 48 kHz interface (or the other way
    // round) would run us fast or slow against everything else. In our samples, then.
    const double reelRate = t.reelRate.load();
    const double toOurs = reelRate > 1000.0 ? sampleRate.load() / reelRate : 1.0;
    c.session = netOut.getSession();
    c.senderFrame = (double) frame;
    c.tapePos = pos * toOurs;
    c.tapePerFrame = rate * toOurs;
    c.flags = fl;
    c.bpm = t.bpm.load();
    c.beatsPerBar = t.beatsPerBar.load();
    c.barOne = t.barOne.load() * toOurs;
    c.tempoRev = t.tempoRev.load();
    c.receivedMs = juce::Time::getMillisecondCounter();
    c.count = ++hostedClockCount;
    return true;
   #else
    juce::ignoreUnused (c, frame);
    return false;
   #endif
}

} // namespace thoreau
