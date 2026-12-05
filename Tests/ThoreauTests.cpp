// Headless tests for THOREAU: voices, sequencer, internal clock, and tape sync
// end to end against Hawthorne's own network receiver over real sockets.

#include "../Source/DrumEngine.h"
#include "../Source/Roles.h"
#if THOREAU_HAVE_HAWTHORNE
 #include "HawthorneBridge.h"
#endif
#include <cstdio>
#include <thread>

using namespace thoreau;
using juce::int64;

static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("  FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static constexpr double kSR = 48000.0;

/** A band-limited click as a sample: peak exactly at sample kClickPeak. */
static constexpr int kClickPeak = 32;
static juce::File writeClickSample()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("thoreau-click.wav");
    juce::AudioBuffer<float> b (1, 64);
    for (int i = 0; i < 64; ++i)
    {
        const double x = i - kClickPeak;
        const double w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / 32.0);
        const double a = juce::MathConstants<double>::pi * 0.4 * x;
        b.setSample (0, i, (float) (w * 0.8 * (x == 0.0 ? 1.0 : std::sin (a) / a)));
    }
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), kSR, 1, 32, {}, 0));
    if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer (b, 0, 64); }
    return f;
}

/** Peaks above threshold, sub-sample (parabolic), at least minGap apart. */
static std::vector<double> findPeaks (const std::vector<float>& d, float threshold, int minGap)
{
    std::vector<double> peaks;
    for (int i = 1; i + 1 < (int) d.size(); ++i)
    {
        const float v = d[(size_t) i];                  // the click's peak is positive; its sidelobes go negative
        if (v < threshold || v < d[(size_t) i - 1] || v < d[(size_t) i + 1]) continue;
        if (! peaks.empty() && i - peaks.back() < minGap) continue;
        const double y0 = d[(size_t) i - 1], y1 = d[(size_t) i], y2 = d[(size_t) i + 1];
        peaks.push_back (i + 0.5 * (y0 - y2) / (y0 - 2.0 * y1 + y2));
    }
    return peaks;
}

//==============================================================================
static void testVoices()
{
    std::printf ("[1] every instrument sounds, decays, stays finite\n");
    for (int t = 0; t < kTracks; ++t)
        for (float decay : { 0.0f, 0.5f, 1.0f })
        {
            Voice v;
            v.prepare (kSR);
            VoiceParams p; p.decay = decay; p.tune = (float) (t % 3 - 1) * 5.0f; p.tone = 0.7f; p.snap = 0.8f;
            v.trigger (instrumentOf (t), p, 1.0f, nullptr, 3.5);
            std::vector<float> buf (512);
            double energy = 0.0; float peak = 0.0f; bool finite = true; int blocks = 0;
            while (v.isActive() && blocks < 2000)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                v.render (buf.data(), 512);
                for (float x : buf) { finite = finite && std::isfinite (x); energy += x * x; peak = juce::jmax (peak, std::abs (x)); }
                ++blocks;
            }
            CHECK (finite, "%s produced NaN/inf", instrumentName (t).toRawUTF8());
            CHECK (energy > 1.0 && peak > 0.05f, "%s (decay %.1f) is silent", instrumentName (t).toRawUTF8(), decay);
            CHECK (peak < 2.0f, "%s peak %.2f", instrumentName (t).toRawUTF8(), peak);
            CHECK (! v.isActive(), "%s (decay %.1f) never ended", instrumentName (t).toRawUTF8(), decay);
        }

    // Sub-sample timing and catching up: the cowbell is noise-free, so it is exactly repeatable.
    auto render = [] (double onset, int len)
    {
        Voice v; v.prepare (kSR);
        v.trigger (Instrument::cowbell, {}, 1.0f, nullptr, onset);
        std::vector<float> out ((size_t) len, 0.0f);
        for (int i = 0; i < len; i += 64) v.render (out.data() + i, juce::jmin (64, len - i));
        return out;
    };
    const auto a = render (0.0, 4000), b = render (37.0, 4000), c = render (-200.0, 4000);
    double errShift = 0, errCatch = 0;
    for (int i = 0; i + 37 < 4000; ++i) errShift = juce::jmax (errShift, (double) std::abs (b[(size_t) i + 37] - a[(size_t) i]));
    for (int i = 1000; i + 200 < 4000; ++i) errCatch = juce::jmax (errCatch, (double) std::abs (c[(size_t) i] - a[(size_t) i + 200]));
    CHECK (errShift < 1e-5, "onset 37 isn't a 37-sample shift (%.2g)", errShift);
    CHECK (errCatch < 1e-3, "catching up 200 samples in isn't the same sound (%.2g)", errCatch);

    // Sample voice: a click lands on its onset to a fraction of a sample.
    juce::String err;
    auto smp = Sample::load (writeClickSample(), err);
    CHECK (smp != nullptr, "click sample: %s", err.toRawUTF8());
    if (smp != nullptr)
    {
        double worst = 0.0;
        for (double onset : { 100.0, 100.25, 100.5, 100.75, 101.0 })
        {
            Voice v; v.prepare (kSR);
            VoiceParams p; p.decay = 1.0f; p.tone = 1.0f; p.snap = 0.0f;
            v.trigger (Instrument::kick, p, 1.0f, smp.get(), onset);
            std::vector<float> out (512, 0.0f);
            v.render (out.data(), 512);
            auto pk = findPeaks (out, 0.2f, 40);
            if (pk.size() == 1) worst = juce::jmax (worst, std::abs (pk[0] - (onset + kClickPeak)));
            else worst = 99;
        }
        CHECK (worst < 0.1, "sample click off its onset by %.3f samples", worst);
        std::printf ("    12 instruments x 3 decays clean; sub-sample onsets exact; sample clicks within %.3f samples\n", worst);
    }
}

//==============================================================================
static void testSequencer()
{
    std::printf ("[2] sequencer: patterns, swing, song\n");
    Project pr;
    for (auto& p : pr.patterns) p.clear();
    pr.patterns[0].steps[0][0] = 3;
    pr.patterns[0].steps[0][8] = 2;
    pr.patterns[0].steps[1][4] = 2;
    pr.patterns[0].steps[4][1] = 1;      // odd step: swung

    std::vector<Sequencer::Hit> hits;
    auto collect = [&] (const Sequencer::Hit& h) { hits.push_back (h); };
    Sequencer::hitsInPattern (pr, 0, 0.0, 0.0, 8.0, collect);
    CHECK (hits.size() == 8, "two bars of A: %d hits", (int) hits.size());

    hits.clear();
    pr.swing = 66.0f;
    Sequencer::hitsInPattern (pr, 0, 0.0, 0.0, 4.0, collect);
    bool sawSwung = false;
    for (auto& h : hits)
        if (h.track == 4) { sawSwung = true; CHECK (std::abs (h.beat - (1.0 + 0.32) / 4.0) < 1e-9, "swung step at %.4f", h.beat); }
    CHECK (sawSwung, "no swung hit");

    // Windows that split anywhere find every hit exactly once.
    hits.clear();
    for (double b = 0.0; b < 16.0; b += 0.0371)
        Sequencer::hitsInPattern (pr, 0, 0.0, b, juce::jmin (16.0, b + 0.0371), collect);
    CHECK (hits.size() == 16, "split windows: %d hits (want 16)", (int) hits.size());

    // Song: A x2 (16 steps) then B (8 steps of 8ths = 4 beats)
    pr.swing = 50.0f;
    pr.patterns[1].length = 8;
    pr.patterns[1].stepsPerBeat = 2;
    pr.patterns[1].steps[2][0] = 2;
    pr.setSong ({ { 0, 2 }, { 1, 1 } });
    CHECK (std::abs (pr.songBeats() - 12.0) < 1e-9, "song length %.2f beats", pr.songBeats());
    hits.clear();
    Sequencer::hitsInSong (pr, 0.0, 100.0, collect);
    CHECK (hits.size() == 9 && hits.back().track == 2 && std::abs (hits.back().beat - 8.0) < 1e-9, "song hits %d", (int) hits.size());
    pr.songLoops = true;
    hits.clear();
    Sequencer::hitsInSong (pr, 11.0, 13.0, collect);     // across the loop point
    CHECK (hits.size() == 2 && std::abs (hits[0].beat - 12.0) < 1e-9 && std::abs (hits[1].beat - 12.25) < 1e-9, "looped song: %d hits", (int) hits.size());
    int rep = 0; double start = 0;
    CHECK (Sequencer::songEntryAt (pr, 5.0, rep, start) == 0 && rep == 1, "entry at beat 5");
    CHECK (Sequencer::songEntryAt (pr, 9.0, rep, start) == 1 && start == 8.0, "entry at beat 9");

    // Save / load
    auto xml = pr.toXml();
    Project q;
    juce::String err;
    CHECK (q.fromXml (*xml, err), "load: %s", err.toRawUTF8());
    CHECK (q.patterns[1].length.load() == 8 && q.patterns[1].stepsPerBeat.load() == 2 && q.patterns[0].steps[4][1].load() == 1
           && q.getSong().size() == 2 && q.songLoops.load(), "project didn't round-trip");
    std::printf ("    hits exact with swing and any window split; song chains and loops; projects round-trip\n");
}

//==============================================================================
static void testInternalClock()
{
    std::printf ("[3] internal clock: hits on the beat at 97 BPM\n");
    Project pr;
    pr.setKit (analogKit());
    juce::String err;
    CHECK (pr.loadSample (0, writeClickSample(), err), "sample: %s", err.toRawUTF8());
    for (auto& p : pr.patterns) p.clear();
    for (int s = 0; s < 16; s += 4) pr.patterns[0].steps[0][(size_t) s] = 3;
    pr.tracks[0].decay = 1.0f; pr.tracks[0].tone = 1.0f; pr.tracks[0].snap = 0.0f; pr.tracks[0].pan = 0.0f;
    pr.bpm = 97.0;

    DrumEngine e (pr);
    e.prepare (kSR, 333, 0);
    e.play();
    std::vector<float> out;
    juce::AudioBuffer<float> buf (2, 333);
    for (int i = 0; i < 3000; ++i)
    {
        e.process (buf.getArrayOfWritePointers(), 2, 333);
        out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 333);
    }
    auto pk = findPeaks (out, 0.1f, 1000);
    const double spb = kSR * 60.0 / 97.0;
    double worst = 0.0;
    for (size_t i = 0; i < pk.size(); ++i)
        worst = juce::jmax (worst, std::abs (pk[i] - (kClickPeak + (double) i * spb)));
    CHECK (pk.size() >= 30, "%d beats", (int) pk.size());
    CHECK (worst < 0.1, "worst beat %.3f samples off", worst);
    std::printf ("    %d beats, worst %.3f samples off\n", (int) pk.size(), worst);
}

//==============================================================================
#if THOREAU_HAVE_HAWTHORNE
// The whole thing over real sockets on this machine: THOREAU streams to Hawthorne's
// receiver, Hawthorne's sync thread sends POS back, THOREAU stripes its tempo onto the
// reel and then follows it; a simulated tape records what arrives (with round-trip
// latency compensation, and THOREAU on a clock 57 ppm fast). Every click must land on
// its beat on tape.
static void testTapeSyncEndToEnd()
{
    std::printf ("[4] tape sync end to end with Hawthorne's receiver (real sockets, ~16 s)\n");
    Project pr;
    pr.setKit (analogKit());
    juce::String err;
    CHECK (pr.loadSample (0, writeClickSample(), err), "sample: %s", err.toRawUTF8());
    for (auto& p : pr.patterns) p.clear();
    for (int s = 0; s < 16; s += 4) pr.patterns[0].steps[0][(size_t) s] = 3;
    pr.tracks[0].decay = 1.0f; pr.tracks[0].tone = 1.0f; pr.tracks[0].snap = 0.0f;
    pr.bpm = 112.0;

    DrumEngine thoreau (pr);
    CHECK (thoreau.setNetworkEnabled (true, "THOREAU test", err), "net: %s", err.toRawUTF8());
    thoreau.setClockSource (ClockSource::hawthorne);
    thoreau.prepare (kSR, 256, 0);

    HawthorneSim hw;
    CHECK (hw.start (err), "receiver: %s", err.toRawUTF8());
    hw.addManualAddress ("127.0.0.1");
    hw.connect ("THOREAU test");
    hw.prepare (kSR);
    hw.setReel ("Test Reel", 0.0, 4, 0.0);          // a reel with no tempo yet

    const int RT = 384;                              // Hawthorne's round trip (latency compensation)
    const double ppm = 57.0;
    std::vector<float> tape ((size_t) (40 * kSR), 0.0f);
    double tapePos = 0.0;
    bool rolling = false;
    double reelBpm = 0.0, reelBarOne = 0.0;
    int reelBpb = 4;

    juce::AudioBuffer<float> out (2, 512);
    double owed = 0.0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    int64 clockN = 0;
    double rollStart = -1, rollEnd = -1;

    for (int64 block = 0; block < (int64) (16.0 * kSR / 256); ++block)
    {
        // THOREAU's own (slightly fast) clock
        owed += 256.0 * (1.0 + ppm * 1.0e-6);
        const int n = (int) owed;
        owed -= n;
        thoreau.process (out.getArrayOfWritePointers(), 2, n);

        // Hawthorne's audio thread
        hw.process (256);
        hw.publishTape (tapePos - (rolling ? RT : 0), rolling ? 1.0 : 0.0, rolling, rolling);
        if (rolling)
            if (auto* in = hw.channel (0))
                for (int k = 0; k < 256; ++k)
                {
                    const auto at = (int64) tapePos + k - RT;
                    if (at >= 0 && at < (int64) tape.size()) tape[(size_t) at] = in[k];
                }
        if (rolling) tapePos += 256;

        // Hawthorne's message thread: tempo from THOREAU goes onto the reel
        double b; int bpb; double one;
        while (hw.popTempo (b, bpb, one)) { reelBpm = b; reelBpb = bpb; reelBarOne = one; hw.setReel ("Test Reel", b, bpb, one); }

        // the "tape operator": roll at 6 s from 2.0 s on the counter, stop at 14 s
        const double secs = (double) clockN / kSR;
        if (! rolling && secs >= 6.0 && rollStart < 0) { rolling = true; tapePos = 2.0 * kSR; rollStart = tapePos; }
        if (rolling && secs >= 14.0) { rolling = false; rollEnd = tapePos; }

        // THOREAU's message thread (what its main window does): stripe the tempo onto a reel without one
        if (block % 40 == 0)
        {
            hawthorne::NetSender::TapeClock c;
            if (thoreau.netOut.getTapeClock (c) && c.bpm <= 0.0 && (c.flags & 4) != 0)
                thoreau.netOut.sendTempo (pr.bpm.load(), 4, 0.25 * kSR);
        }

        clockN += 256;
        const double due = t0 + (double) clockN / kSR * 1000.0;
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (due > now) juce::Thread::sleep ((int) (due - now));
    }

    CHECK (reelBpm == 112.0 && std::abs (reelBarOne - 0.25 * kSR) < 1e-6, "tempo not striped onto the reel (%.1f BPM)", reelBpm);
    std::printf ("    Hawthorne: %s; reel tempo %.1f BPM (striped by THOREAU)\n", hw.describe().toRawUTF8(), reelBpm);

    // Clicks on tape vs the beat grid
    std::vector<float> taken (tape.begin() + (int64) rollStart, tape.begin() + (int64) rollEnd);
    auto pk = findPeaks (taken, 0.2f, 2000);
    const double spb = kSR * 60.0 / reelBpm;
    int onBeat = 0;
    double worst = 0.0;
    for (double p : pk)
    {
        const double pos = rollStart + p - kClickPeak;            // tape position of the hit
        const double beats = (pos - reelBarOne) / spb;
        const double err = (beats - std::round (beats)) * spb;
        worst = juce::jmax (worst, std::abs (err));
        ++onBeat;
    }
    const double expected = std::floor ((rollEnd - reelBarOne) / spb) - std::ceil ((rollStart - reelBarOne) / spb) + 1;
    // the first beat or so after the tape starts is still on its way (THOREAU hears about the start late)
    CHECK (onBeat >= expected - 1 && onBeat <= expected, "%d clicks on tape, %.0f beats in the take", onBeat, expected);
    CHECK (worst < 0.25, "worst click %.3f samples off the beat", worst);
    CHECK (thoreau.netOut.getQueueOverruns() == 0, "sender overruns %lld", (long long) thoreau.netOut.getQueueOverruns());
    std::printf ("    %d clicks on %.0f beats of tape, worst %.3f samples off the beat\n", onBeat, expected, worst);

    hw.stop();
    juce::String e2;
    thoreau.setNetworkEnabled (false, {}, e2);
}
#endif

//==============================================================================
static const char* kindName (Kind k)
{
    static const char* n[] = { "analog", "kick", "snare", "rimshot", "sidestick", "brush", "sweep", "tom", "hatClosed", "hatOpen",
                               "hatPedal", "crash", "ride", "rideBell", "china", "splash", "gong", "tambourine", "claps", "syndrum", "cowbell", "simmons" };
    return n[(int) k];
}

static void testKitPieces()
{
    std::printf ("[5] every drum of every kit: sounds, stays finite, rings out, sensible level\n");
    const bool table = juce::SystemStats::getEnvironmentVariable ("THOREAU_KIT_TABLE", {}).isNotEmpty();
    int pieces = 0;
    double worstCpu = 0.0;
    for (int k = 0; k < (int) kits().size(); ++k)
    {
        const auto& kit = kits()[(size_t) k];
        if (kit.slots[0].model.kind == Kind::analog) continue;     // (the modelled drums: acoustic kits and the drum machines)
        for (int t = 0; t < kTracks; ++t)
        {
            const auto& slot = kit.slots[(size_t) t];
            for (float vel : { 1.0f, 0.35f })
            {
                AcousticDrum d;
                d.prepare (kSR);
                d.start (slot.model, {}, vel, 2.5, 1234u + (uint32_t) t);
                std::vector<float> buf (512);
                float peak = 0.0f; bool finite = true; int64 len = 0; double energy = 0.0;
                const int64 limit = (int64) (kSR * (slot.model.kind == Kind::gong ? 60.0 : 20.0));
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                while (d.isActive() && len < limit)
                {
                    std::fill (buf.begin(), buf.end(), 0.0f);
                    d.render (buf.data(), 512);
                    for (float x : buf) { finite = finite && std::isfinite (x); peak = juce::jmax (peak, std::abs (x)); energy += (double) x * x; }
                    len += 512;
                    if (len == 512 * 40) d.excite (vel, 100.0, 99u);          // hit it again while it rings
                }
                const double secs = (double) len / kSR;
                const double cpu = (juce::Time::getMillisecondCounterHiRes() - t0) / (secs * 1000.0);
                worstCpu = juce::jmax (worstCpu, cpu);
                const auto name = kit.name + " " + slot.name;
                CHECK (finite, "%s: NaN/inf", name.toRawUTF8());
                CHECK (peak > (vel > 0.5f ? 0.04f : 0.004f), "%s (vel %.2f) is too quiet: peak %.4f", name.toRawUTF8(), vel, peak);
                CHECK (peak < 1.6f, "%s (vel %.2f) peak %.2f", name.toRawUTF8(), vel, peak);
                CHECK (! d.isActive(), "%s never died away (%.1f s)", name.toRawUTF8(), secs);
                if (table && vel > 0.5f)
                    std::printf ("      %-18s %-12s %-10s peak %6.1f dB  rms %6.1f dB  %5.2f s  cpu %.3f\n", kit.name.toRawUTF8(), slot.name.toRawUTF8(),
                                 kindName (slot.model.kind), juce::Decibels::gainToDecibels (peak),
                                 juce::Decibels::gainToDecibels ((float) std::sqrt (energy / juce::jmax ((int64) 1, juce::jmin (len, (int64) (kSR * 0.2))))), secs, cpu);
            }
            ++pieces;
        }
    }
    CHECK (worstCpu < 0.05, "a drum costs %.1f %% of a core", worstCpu * 100.0);
    std::printf ("    %d drums x 2 velocities clean (re-hits while ringing too); worst %.2f %% of a core per drum\n", pieces, worstCpu * 100.0);
}

static double measureRt60 (const juce::AudioBuffer<float>& ir, int ch)
{
    // Schroeder backward integration; T60 from the -5 to -25 dB slope
    const float* d = ir.getReadPointer (ch);
    const int n = ir.getNumSamples();
    std::vector<double> e ((size_t) n + 1, 0.0);
    for (int i = n - 1; i >= 0; --i) e[(size_t) i] = e[(size_t) i + 1] + (double) d[i] * d[i];
    int i5 = -1, i25 = -1;
    for (int i = 0; i < n; ++i)
    {
        const double db = 10.0 * std::log10 (e[(size_t) i] / e[0] + 1e-30);
        if (i5 < 0 && db <= -5.0) i5 = i;
        if (i25 < 0 && db <= -25.0) { i25 = i; break; }
    }
    return i5 >= 0 && i25 > i5 ? 3.0 * (i25 - i5) / kSR : 0.0;
}

static void testKitRoomsAndBus()
{
    std::printf ("[6] kit rooms (decay time), analogue bus untouched, every kit's beat through the mixer\n");

    // rooms decay as long as the kit says
    double worstRt = 0.0;
    for (auto& kit : kits())
    {
        auto ir = KitBus::makeRoom (kit.reverb, kSR, false);
        bool finite = true;
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < ir.getNumSamples(); ++i) finite = finite && std::isfinite (ir.getSample (ch, i));
        const double rt = measureRt60 (ir, 0);
        const double err = std::abs (rt / kit.reverb.rt60 - 1.0);
        worstRt = juce::jmax (worstRt, err);
        CHECK (finite && err < 0.3, "%s room: T60 %.2f s, wanted %.2f s", kit.name.toRawUTF8(), rt, kit.reverb.rt60);
    }

    // THOREAU ANALOGUE's bus = exactly the panned close mics (old projects sound as they did)
    {
        KitBus bus;
        bus.prepare (kSR, 256);
        bus.setKit (analogKit());
        juce::AudioBuffer<float> tr (kTracks, 256), out (2, 256);
        juce::Random r (5);
        std::array<KitBus::Send, kTracks> sends;
        const auto& def = kitAt (analogKit());
        for (int t = 0; t < kTracks; ++t)
        {
            sends[(size_t) t] = { def.slots[(size_t) t].pan, def.slots[(size_t) t].close, def.slots[(size_t) t].oh, def.slots[(size_t) t].room, def.slots[(size_t) t].fx };
            for (int i = 0; i < 256; ++i) tr.setSample (t, i, r.nextFloat() - 0.5f);
        }
        double worst = 0.0;
        for (int b = 0; b < 4; ++b)
        {
            bus.process (tr.getArrayOfReadPointers(), sends, KitBus::MixLevels {}, out.getWritePointer (0), out.getWritePointer (1), 256);
            for (int i = 0; i < 256; ++i)
            {
                double l = 0, rr = 0;
                for (int t = 0; t < kTracks; ++t)
                {
                    const double a = (sends[(size_t) t].pan + 1.0) * juce::MathConstants<double>::pi * 0.25;
                    l += tr.getSample (t, i) * std::cos (a); rr += tr.getSample (t, i) * std::sin (a);
                }
                worst = juce::jmax (worst, std::abs (l - out.getSample (0, i)), std::abs (rr - out.getSample (1, i)));
            }
        }
        CHECK (worst < 1e-5, "analogue bus changes the sound (%.2g)", worst);
    }

    // every kit's starter beat, through the whole engine
    double worstCpu = 0.0;
    for (int k = 0; k < (int) kits().size(); ++k)
    {
        Project pr;
        pr.setKit (k);
        for (auto& p : pr.patterns) p.clear();
        pr.loadGroove (k, 0, 1);
        pr.setSong ({ { 0, 2 }, { 1, 1 } });
        DrumEngine e (pr);
        e.setIndividualOuts (true);
        e.prepare (kSR, 256, 0);
        e.setPlayMode (PlayMode::song);
        e.play();
        juce::AudioBuffer<float> out (2, 256);
        double sum = 0; float peak = 0; bool finite = true; int64 n = 0;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < (int) (6.0 * kSR / 256); ++b)
        {
            e.process (out.getArrayOfWritePointers(), 2, 256);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i) { const float x = out.getSample (ch, i); finite = finite && std::isfinite (x); peak = juce::jmax (peak, std::abs (x)); sum += (double) x * x; }
            n += 512;
        }
        const double cpu = (juce::Time::getMillisecondCounterHiRes() - t0) / 6000.0;
        worstCpu = juce::jmax (worstCpu, cpu);
        const double rms = juce::Decibels::gainToDecibels ((float) std::sqrt (sum / n));
        CHECK (finite && peak <= 1.0f && rms > -32.0 && rms < -6.0, "%s beat: peak %.2f, rms %.1f dB", kits()[(size_t) k].name.toRawUTF8(), peak, rms);
        if (juce::SystemStats::getEnvironmentVariable ("THOREAU_KIT_TABLE", {}).isNotEmpty())
            std::printf ("      %-18s beat: peak %5.1f dB  rms %5.1f dB  cpu %4.1f %%\n", kits()[(size_t) k].name.toRawUTF8(),
                         juce::Decibels::gainToDecibels (peak), rms, cpu * 100.0);
    }
    CHECK (worstCpu < 0.35, "a kit costs %.0f %% of a core", worstCpu * 100.0);
    std::printf ("    rooms within %.0f %% of their decay times; analogue bus exact; %d kits' beats clean; worst %.1f %% of a core\n",
                 worstRt * 100.0, (int) kits().size(), worstCpu * 100.0);
}

/** THOREAU_DEMO=<folder>: renders each kit's beat (A A B) to <folder>/<kit>.wav. */
static void renderDemos (const juce::File& folder)
{
    folder.createDirectory();
    for (int k = 0; k < (int) kits().size(); ++k)
    {
        Project pr;
        pr.setKit (k);
        for (auto& p : pr.patterns) p.clear();
        pr.loadGroove (k, 0, 1);
        pr.setSong ({ { 0, 2 }, { 1, 1 }, { 0, 1 } });
        DrumEngine e (pr);
        e.prepare (kSR, 512, 0);
        e.setPlayMode (PlayMode::song);
        e.play();
        const double secs = pr.songBeats() * 60.0 / pr.bpm.load() + 2.5;
        juce::AudioBuffer<float> all (2, (int) (secs * kSR)), out (2, 512);
        for (int pos = 0; pos < all.getNumSamples(); pos += 512)
        {
            const int m = juce::jmin (512, all.getNumSamples() - pos);
            e.process (out.getArrayOfWritePointers(), 2, m);
            for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, pos, out, ch, 0, m);
        }
        auto f = folder.getChildFile (juce::String (k).paddedLeft ('0', 2) + " " + juce::File::createLegalFileName (kits()[(size_t) k].name) + ".wav");
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
        if (auto* w = wav.createWriterFor (os.get(), kSR, 2, 24, {}, 0))
        {
            os.release();
            std::unique_ptr<juce::AudioFormatWriter> writer (w);
            writer->writeFromAudioSampleBuffer (all, 0, all.getNumSamples());
        }
        std::printf ("    %s\n", f.getFullPathName().toRawUTF8());
    }
}

/** Hi-hats must sound like hats: bright, little low end, and noise-like (a wash, not a ringing chord). */
static void testHats()
{
    std::printf ("[7] hi-hats: bright, little low end, a wash not a chord\n");
    const int N = 8192;
    double worstLow = 0, worstCentroid = 1e9, worstCentroidHigh = 0, worstFlat = 1;
    for (auto& kit : kits())
    {
        if (kit.slots[0].model.kind == Kind::analog) continue;     // (the modelled drums: acoustic kits and the drum machines)
        for (int t : { 4, 5 })
        {
            const auto& slot = kit.slots[(size_t) t];
            AcousticDrum d; d.prepare (kSR);
            d.start (slot.model, {}, 0.8f, 0.0, 3u);
            std::vector<float> x ((size_t) N, 0.0f);
            d.render (x.data(), N);
            // spectrum: FFT of the whole hit (Hann window)
            juce::dsp::FFT fft (13);
            std::vector<float> buf ((size_t) N * 2, 0.0f);
            for (int i = 0; i < N; ++i)
                buf[(size_t) i] = x[(size_t) i] * (float) (0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * i / N));
            fft.performFrequencyOnlyForwardTransform (buf.data());
            double low = 0, all = 0, cen = 0, logSum = 0, linSum = 0; int nFlat = 0;
            for (int b = 1; b < N / 2; ++b)
            {
                const double f = b * kSR / N;
                const double p = (double) buf[(size_t) b] * buf[(size_t) b] + 1e-20;
                all += p; cen += p * f;
                if (f < 1000.0) low += p;
                if (f > 3000.0 && f < 12000.0) { logSum += std::log (p); linSum += p; ++nFlat; }
            }
            const double lowShare = low / all, centroid = cen / all;
            const double flat = std::exp (logSum / nFlat) / (linSum / nFlat);      // 1 = white noise, ~0 = pure tones
            worstLow = juce::jmax (worstLow, lowShare);
            worstCentroid = juce::jmin (worstCentroid, centroid);
            worstFlat = juce::jmin (worstFlat, flat);
            const auto name = kit.name + " " + slot.name;
            CHECK (lowShare < 0.06, "%s: %.0f %% of its energy below 1 kHz", name.toRawUTF8(), lowShare * 100);
            CHECK (centroid > 4500.0 && centroid < 10500.0, "%s: centre %.0f Hz (a hat sits ~5-10 kHz)", name.toRawUTF8(), centroid);
            worstCentroidHigh = juce::jmax (worstCentroidHigh, centroid);
            CHECK (flat > 0.25, "%s: rings like a chord (flatness %.2f)", name.toRawUTF8(), flat);
        }
    }
    std::printf ("    worst: %.1f %% below 1 kHz, centres %.0f-%.0f Hz, flatness %.2f (1 = pure wash)\n", worstLow * 100, worstCentroid, worstCentroidHigh, worstFlat);
}

//==============================================================================
// [7] Playing from an e-kit (notes, map, hi-hat pedal) and from audio (the triggers)
static void testTriggers()
{
    std::printf ("[7] e-kit and audio triggers\n");
    Project pr;
    pr.setKit (defaultKit());
    DrumEngine e (pr);
    e.prepare (kSR, 512, 0);
    e.kitChanged();
    const auto roles = kitRoles (pr);
    const int kick = roles.find (Role::kick), snare = roles.find (Role::snare), rim = roles.find (Role::rimshot);
    const int hc = roles.find (Role::hatClosed), ho = roles.find (Role::hatOpen);
    CHECK (kick >= 0 && snare >= 0 && hc >= 0 && ho >= 0, "the default kit's roles (kick %d snare %d hats %d %d)", kick, snare, hc, ho);

    juce::AudioBuffer<float> out (2, 512), in (kTriggerInputs, 512);
    auto block = [&] (bool withInputs)
    {
        if (withInputs) e.process (in.getArrayOfReadPointers(), kTriggerInputs, out.getArrayOfWritePointers(), 2, 512);
        else            e.process (out.getArrayOfWritePointers(), 2, 512);
    };
    auto hitsAfter = [&] (std::initializer_list<juce::MidiMessage> msgs)
    {
        for (int t = 0; t < kTracks; ++t) e.popKitHit (t);
        block (false);
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (auto m : msgs) { m.setTimeStamp (now); e.handleIncomingMidiMessage (nullptr, m); }
        block (false); block (false);
        std::array<float, kTracks> h {};
        for (int t = 0; t < kTracks; ++t) h[(size_t) t] = e.popKitHit (t);
        return h;
    };

    // the map: Roland's rim and hat edge notes
    applyEkitMap (pr, EkitMap::roland);
    auto h = hitsAfter ({ juce::MidiMessage::noteOn (10, 40, (juce::uint8) 100) });
    CHECK (h[(size_t) (rim >= 0 ? rim : snare)] > 0.0f, "the snare's rim note (40) doesn't play the rimshot");
    h = hitsAfter ({ juce::MidiMessage::noteOn (10, 22, (juce::uint8) 100) });
    CHECK (h[(size_t) hc] > 0.0f, "the hat edge (22) doesn't play the closed hat");
    // learn: the next note joins the pad's
    e.learnPad (kick);
    h = hitsAfter ({ juce::MidiMessage::noteOn (10, 70, (juce::uint8) 90) });
    CHECK (pr.pads.pads[(size_t) kick].has (70) && e.getLearningPad() < 0 && e.getLearntNote() == 70, "learning a note");
    h = hitsAfter ({ juce::MidiMessage::noteOn (10, 70, (juce::uint8) 90) });
    CHECK (h[(size_t) kick] > 0.0f, "the learnt note doesn't play the kick");
    // the velocity curve
    pr.pads.pads[(size_t) kick].curve = 1.0f;
    const float soft = pr.pads.pads[(size_t) kick].shape (0.5f);
    pr.pads.pads[(size_t) kick].curve = -1.0f;
    const float loud = pr.pads.pads[(size_t) kick].shape (0.5f);
    CHECK (soft < 0.2f && loud > 0.75f, "velocity curves (hard %.2f soft %.2f at half)", soft, loud);
    pr.pads.pads[(size_t) kick].curve = 0.0f;

    // the hi-hat pedal: shut, the open-hat note plays the closed hat; open, the closed-hat note plays the open one
    h = hitsAfter ({ juce::MidiMessage::controllerEvent (10, 4, 127), juce::MidiMessage::noteOn (10, 46, (juce::uint8) 100) });
    CHECK (h[(size_t) hc] > 0.0f && h[(size_t) ho] == 0.0f, "pedal shut: 46 played open %.2f closed %.2f", h[(size_t) ho], h[(size_t) hc]);
    h = hitsAfter ({ juce::MidiMessage::controllerEvent (10, 4, 0), juce::MidiMessage::noteOn (10, 42, (juce::uint8) 100) });
    CHECK (h[(size_t) ho] > 0.0f && h[(size_t) hc] == 0.0f, "pedal open: 42 played open %.2f closed %.2f", h[(size_t) ho], h[(size_t) hc]);

    // audio triggers: hits of known level at known times, ringing on
    auto& trig = pr.triggers[0];
    trig.on = true; trig.track = snare; trig.threshDb = -30.0f; trig.rangeDb = 30.0f; trig.retrigMs = 30.0f;
    const double gaps = 0.25;
    const float amps[] = { 1.0f, 0.5f, 0.2f, 0.9f, 0.01f, 0.4f };      // (0.01 is under the threshold)
    const int total = (int) (kSR * gaps * 7);
    std::vector<float> sig ((size_t) total, 0.0f);
    juce::Random rnd (3);
    for (int k = 0; k < 6; ++k)
    {
        const int at = (int) (kSR * gaps * (k + 1));
        for (int i = 0; i < (int) (kSR * 0.2); ++i)        // a snare: noise and a tone, dying over 200 ms
            sig[(size_t) (at + i)] += amps[k] * std::exp (-(float) i / (float) (kSR * 0.04))
                                     * (0.6f * (rnd.nextFloat() * 2.0f - 1.0f) + 0.4f * std::sin ((float) i * 0.04f));
    }
    std::vector<std::pair<int, float>> found;      // block, velocity
    for (int b = 0; b * 512 < total; ++b)
    {
        in.clear();
        for (int i = 0; i < 512 && b * 512 + i < total; ++i) in.setSample (0, i, sig[(size_t) (b * 512 + i)]);
        block (true);
        if (const float v = e.popTriggerHit (0); v > 0.0f) found.push_back ({ b, v });
        e.popTriggerHit (0);
    }
    CHECK (found.size() == 5, "audio trigger: %d hits found (5 above the threshold)", (int) found.size());
    if (found.size() == 5)
    {
        const float v[] = { found[0].second, found[1].second, found[2].second, found[3].second, found[4].second };
        CHECK (v[0] > v[1] && v[1] > v[2] && v[3] > v[1] && v[4] > v[2] && v[4] < v[1], "trigger velocities follow the hits (%.2f %.2f %.2f %.2f %.2f)", v[0], v[1], v[2], v[3], v[4]);
        const int expect = (int) (kSR * gaps / 512.0);
        CHECK (std::abs (found[1].first - found[0].first - expect) <= 1, "trigger timing (blocks %d %d)", found[0].first, found[1].first);
    }

    // a cymbal grabbed (poly aftertouch) stops ringing
    {
        const int crash = roles.find (Role::crash);
        CHECK (crash >= 0, "the default kit has a crash");
        e.audition (crash, 1.0f);
        for (int b = 0; b < 4; ++b) block (false);
        e.popKitHit (crash);
        auto loudness = [&] { float pk = 0; for (int b = 0; b < 8; ++b) { block (false); pk = juce::jmax (pk, out.getMagnitude (0, 0, 512)); } return pk; };
        const float ringing = loudness();
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        auto at = juce::MidiMessage::aftertouchChange (10, pr.tracks[(size_t) crash].midiNote.load(), 127);
        at.setTimeStamp (now);
        e.handleIncomingMidiMessage (nullptr, at);
        for (int b = 0; b < 10; ++b) block (false);
        const float after = loudness();
        CHECK (after < ringing * 0.25f, "choke (the room still rings a little): the crash still rings (%.4f, was %.4f)", after, ringing);
    }
    // where it was hit: CC 16 before the snare reaches its tone
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        auto cc = juce::MidiMessage::controllerEvent (10, 16, 127);
        cc.setTimeStamp (now);
        e.handleIncomingMidiMessage (nullptr, cc);
        block (false);
        CHECK (e.getSnarePosition() > 0.99f, "snare position heard (%.2f)", e.getSnarePosition());
    }

    // a drum machine has no overheads or room: silent stems
    CHECK (! KitBus::hasMics (analogKit()) && KitBus::hasMics (defaultKit()), "which kits have mics");
}

//==============================================================================
// [8] Steps played in keep their feel; your own kits save and load
static void testFeelAndKits()
{
    std::printf ("[8] played-in feel, your own kits\n");
    // a step 1/4 of a step late, at velocity 64: plays there, that hard
    Project pr;
    for (auto& p : pr.patterns) p.clear();
    auto& pt = pr.patterns[0];
    pt.length = 16; pt.stepsPerBeat = 4;
    pt.steps[1][4] = 2;
    pt.vel[1][4] = 64;
    pt.nudge[1][4] = 32;
    pr.swing = 50.0f;
    std::vector<Sequencer::Hit> hits;
    Sequencer::hitsInPattern (pr, 0, 0.0, 0.0, 4.0, [&] (const Sequencer::Hit& h) { hits.push_back (h); });
    CHECK (hits.size() == 1, "%d hits", (int) hits.size());
    if (! hits.empty())
    {
        CHECK (std::abs (hits[0].beat - (1.0 + 0.25 / 4.0)) < 1e-6, "late step at beat %.4f", hits[0].beat);
        CHECK (std::abs (hits[0].velocity - 64.0f / 127.0f) < 1e-4f, "played velocity %.3f", hits[0].velocity);
    }
    // an early first step stays in its pass (not before the pattern starts)
    pt.steps[0][0] = 3; pt.nudge[0][0] = -40;
    hits.clear();
    Sequencer::hitsInPattern (pr, 0, 0.0, 0.0, 4.0, [&] (const Sequencer::Hit& h) { if (h.track == 0) hits.push_back (h); });
    CHECK (hits.size() == 1 && hits[0].beat >= 0.0, "early first step");
    // ... and saves
    {
        Project copy;
        juce::String err;
        copy.fromXml (*pr.toXml(), err);
        CHECK (copy.patterns[0].vel[1][4].load() == 64 && copy.patterns[0].nudge[1][4].load() == 32 && copy.patterns[0].nudge[0][0].load() == -40, "feel saved");
    }
    // live record: a hit just after a step keeps how late it was
    {
        Project lp;
        for (auto& p : lp.patterns) p.clear();
        DrumEngine e (lp);
        e.prepare (kSR, 512, 0);
        e.setRecording (true);
        e.play();
        juce::AudioBuffer<float> out (2, 512);
        e.process (out.getArrayOfWritePointers(), 2, 512);       // (rolling)
        e.audition (0, 0.5f);
        e.process (out.getArrayOfWritePointers(), 2, 512);
        DrumEngine::RecordedHit h {};
        const bool got = e.popRecordedHit (h);
        CHECK (got && h.vel > 55 && h.vel < 70 && h.track == 0, "recorded hit (vel %d nudge %d)", h.vel, h.nudge);
    }

    // your own kit: a snare from another kit, tuned, a different level - saved and back
    {
        Project a;
        a.setKit (defaultKit());
        a.tracks[1].pieceKit = analogKit();
        a.tracks[1].tune = 3.0f;
        a.tracks[1].levelDb = -7.5f;
        auto xml = a.userKitToXml ("MY KIT");
        Project b;
        b.setKit (analogKit());
        juce::String err;
        CHECK (b.loadUserKit (*xml, err), "loading a kit: %s", err.toRawUTF8());
        CHECK (b.kit.load() == defaultKit() && b.tracks[1].pieceKit.load() == analogKit() && b.tracks[1].tune.load() == 3.0f
               && std::abs (b.tracks[1].levelDb.load() + 7.5f) < 1e-4f && b.userKitName == "MY KIT", "your kit comes back as it was");
        b.setKit (defaultKit());
        CHECK (b.userKitName.isEmpty(), "a built-in kit isn't yours");
    }
}

/** Audio triggers on drums as they come off tape: hits that rise over a millisecond or two (not
    in one sample), through each band, with the other drums bleeding in underneath. */
static void testTriggerRealHits()
{
    std::printf ("[7b] audio triggers on real-shaped hits (gradual attack, bleed)\n");
    struct Case { const char* name; int focus; float hz; float riseMs; float bodyMs; float noise; };
    const Case cases[] = {
        { "kick, LOW",    TriggerInput::low,  58.0f,  2.0f, 120.0f, 0.1f },
        { "kick, FULL",   TriggerInput::full, 58.0f,  2.0f, 120.0f, 0.1f },
        { "snare, MID",   TriggerInput::mid,  190.0f, 1.0f, 60.0f,  0.6f },
        { "snare, FULL",  TriggerInput::full, 190.0f, 1.0f, 60.0f,  0.6f },
        { "tom, MID",     TriggerInput::mid,  110.0f, 1.5f, 200.0f, 0.2f },
        { "hat, HIGH",    TriggerInput::high, 0.0f,   0.5f, 25.0f,  1.0f },
    };
    for (auto& c : cases)
    {
        Project pr;
        pr.setKit (defaultKit());
        DrumEngine e (pr);
        e.prepare (kSR, 256, 0);
        e.kitChanged();
        auto& trig = pr.triggers[0];
        trig.on = true; trig.track = 0; trig.focus = c.focus; trig.threshDb = -24.0f; trig.rangeDb = 24.0f; trig.retrigMs = 40.0f;

        const float amps[] = { 0.9f, 0.4f, 0.7f, 0.25f, 0.8f, 0.5f, 0.3f, 0.6f };    // all well over -24 dB in their band
        const double gap = 0.3;
        const int total = (int) (kSR * gap * 10);
        std::vector<float> sig ((size_t) total, 0.0f);
        juce::Random rnd (11);
        for (auto& v : sig) v = 0.003f * (rnd.nextFloat() * 2.0f - 1.0f);     // bleed / hiss at about -50 dB
        for (int k = 0; k < 8; ++k)
        {
            const int at = (int) (kSR * gap * (k + 1));
            const int rise = juce::jmax (1, (int) (c.riseMs * 0.001 * kSR));
            float lp = 0.0f;
            for (int i = 0; i < (int) (kSR * 0.25); ++i)
            {
                const float env = (i < rise ? (float) i / (float) rise : 1.0f) * std::exp (-(float) i / (float) (kSR * c.bodyMs * 0.001));
                const float tone = c.hz > 0 ? std::sin (juce::MathConstants<float>::twoPi * c.hz * (float) i / (float) kSR) : 0.0f;
                const float n = rnd.nextFloat() * 2.0f - 1.0f;
                lp += 0.3f * (n - lp);
                const float noise = c.focus == TriggerInput::high ? n - lp : n;      // hats: the top
                sig[(size_t) (at + i)] += amps[k] * env * ((1.0f - c.noise) * tone + c.noise * noise);
            }
        }
        juce::AudioBuffer<float> in (kTriggerInputs, 256), out (2, 256);
        std::vector<float> vels;
        for (int b = 0; b * 256 < total; ++b)
        {
            in.clear();
            for (int i = 0; i < 256 && b * 256 + i < total; ++i) in.setSample (0, i, sig[(size_t) (b * 256 + i)]);
            e.process (in.getArrayOfReadPointers(), kTriggerInputs, out.getArrayOfWritePointers(), 2, 256);
            if (const float v = e.popTriggerHit (0); v > 0.0f) vels.push_back (v);
        }
        const int found = (int) vels.size();
        CHECK (found == 8, "%s: %d of 8 hits triggered", c.name, found);
        // harder hits play louder (in the order they were hit)
        int wrong = 0;
        if (found == 8)
            for (int a = 0; a < 8; ++a) for (int b = 0; b < 8; ++b)
                if (amps[a] > amps[b] * 1.3f && vels[(size_t) a] <= vels[(size_t) b]) ++wrong;
        CHECK (wrong == 0, "%s: velocities don't follow the hits", c.name);
        std::printf ("    %-12s %d of 8, velocities", c.name, found);
        for (float v : vels) std::printf (" %.2f", v);
        std::printf ("\n");
    }
}

//==============================================================================
// [9] Realism: no two hits alike, harder = brighter, the snare buzzes along, the mics bleed
static std::vector<double> bandSpectrum (const std::vector<float>& x)
{
    // energy in third-octave bands, 80 Hz - 12 kHz (dB), first 8192 samples (Hann)
    const int N = 8192;
    juce::dsp::FFT fft (13);
    std::vector<float> buf ((size_t) N * 2, 0.0f);
    for (int i = 0; i < N && i < (int) x.size(); ++i)
        buf[(size_t) i] = x[(size_t) i] * (float) (0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * i / N));
    fft.performFrequencyOnlyForwardTransform (buf.data());
    std::vector<double> bands;
    for (double lo = 80.0; lo < 12000.0; lo *= std::pow (2.0, 1.0 / 3.0))
    {
        double e = 1e-12;
        for (int b = (int) (lo * N / kSR); b < (int) (lo * 1.26 * N / kSR) + 1 && b < N / 2; ++b) e += (double) buf[(size_t) b] * buf[(size_t) b];
        bands.push_back (10.0 * std::log10 (e));
    }
    return bands;
}

static double centroidOf (const std::vector<float>& x)
{
    const int N = 8192;
    juce::dsp::FFT fft (13);
    std::vector<float> buf ((size_t) N * 2, 0.0f);
    for (int i = 0; i < N && i < (int) x.size(); ++i) buf[(size_t) i] = x[(size_t) i];
    fft.performFrequencyOnlyForwardTransform (buf.data());
    double c = 0, a = 0;
    for (int b = 1; b < N / 2; ++b) { const double p = (double) buf[(size_t) b] * buf[(size_t) b]; c += p * b * kSR / N; a += p; }
    return c / juce::jmax (1e-30, a);
}

static void testRealism()
{
    std::printf ("[9] realism: no two hits alike, harder = brighter, snare buzz, mic bleed\n");
    auto hit = [] (const DrumModel& m, float vel, uint32_t seed)
    {
        AcousticDrum d; d.prepare (kSR);
        d.start (m, {}, vel, 0.0, seed);
        std::vector<float> x (8192, 0.0f);
        d.render (x.data(), 8192);
        return x;
    };
    double leastVar = 1e9, mostMachineVar = 0, leastBright = 1e9;
    int drums = 0;
    for (auto& kit : kits())
    {
        if (kit.slots[0].model.kind == Kind::analog) continue;
        for (int t = 0; t < kTracks; ++t)
        {
            const auto& m = kit.slots[(size_t) t].model;
            if (! (m.kind == Kind::kick || m.kind == Kind::snare || m.kind == Kind::tom)) continue;
            // the same velocity, eight times: how different are they (mean band difference, dB)?
            std::vector<std::vector<double>> sp;
            for (uint32_t s = 0; s < 8; ++s) sp.push_back (bandSpectrum (hit (m, 0.8f, 1000u + s * 7919u)));
            double diff = 0; int n = 0;
            for (size_t i = 0; i < sp.size(); ++i)
                for (size_t j = i + 1; j < sp.size(); ++j)
                    for (size_t b = 0; b < sp[i].size(); ++b) { diff += std::abs (sp[i][b] - sp[j][b]); ++n; }
            diff /= n;
            const auto name = kit.name + " " + kit.slots[(size_t) t].name;
            if (m.machine > 0.0f)
            {
                mostMachineVar = juce::jmax (mostMachineVar, diff);
                CHECK (diff < 0.01, "%s: a drum machine's sample changed hit to hit (%.2f dB)", name.toRawUTF8(), diff);
                continue;
            }
            leastVar = juce::jmin (leastVar, diff);
            CHECK (diff > 0.5, "%s: hits too alike (%.2f dB apart)", name.toRawUTF8(), diff);
            CHECK (diff < 6.0, "%s: hits wildly different (%.2f dB apart)", name.toRawUTF8(), diff);
            // harder is brighter
            double hard = 0, soft = 0;
            for (uint32_t s = 0; s < 4; ++s) { hard += centroidOf (hit (m, 1.0f, 50u + s)); soft += centroidOf (hit (m, 0.3f, 50u + s)); }
            leastBright = juce::jmin (leastBright, hard / soft);
            CHECK (hard > soft * 1.05, "%s: a hard hit isn't brighter than a soft one (%.0f vs %.0f Hz)", name.toRawUTF8(), hard / 4, soft / 4);
            ++drums;
        }
    }
    std::printf ("    %d drums: hits differ by >= %.2f dB (drum machines %.3f); hard/soft brightness >= x%.2f\n",
                 drums, leastVar, mostMachineVar, leastBright);

    // the engine: a kick alone makes the snare's wires buzz; the snare's mic hears the hats
    const int k = defaultKit();
    Project rp; rp.setKit (k);
    const auto roles = kitRoles (rp);
    const int kick = roles.find (Role::kick), snare = roles.find (Role::snare), hat = roles.find (Role::hatClosed);
    auto run = [&] (int drum, std::function<void (Project&)> tweak)
    {
        Project pr; pr.setKit (k);
        for (auto& p : pr.patterns) p.clear();
        pr.patterns[0].length = 16; pr.patterns[0].stepsPerBeat = 4;
        for (int i = 0; i < 16; i += 4) pr.patterns[0].steps[(size_t) drum][(size_t) i] = 3;
        pr.setSong ({ { 0, 1 } });
        tweak (pr);
        DrumEngine e (pr); e.prepare (kSR, 512, 0); e.kitChanged(); e.setPlayMode (PlayMode::song); e.play();
        juce::AudioBuffer<float> out (2, 512);
        std::vector<float> all;
        for (int b = 0; b < (int) (kSR * 2.0) / 512; ++b)
        {
            e.process (out.getArrayOfWritePointers(), 2, 512);
            for (int i = 0; i < 512; ++i) all.push_back (out.getSample (0, i) + out.getSample (1, i));
        }
        return all;
    };
    auto diffEnergy = [] (const std::vector<float>& a, const std::vector<float>& b)
    {
        double d = 0, e = 0;
        for (size_t i = 0; i < a.size(); ++i) { d += (double) (a[i] - b[i]) * (a[i] - b[i]); e += (double) a[i] * a[i]; }
        return 10.0 * std::log10 (juce::jmax (1e-30, d) / juce::jmax (1e-30, e));
    };
    const auto withBuzz = run (kick, [] (Project&) {});
    const auto noBuzz = run (kick, [&] (Project& p) { p.tracks[(size_t) snare].mute = true; });
    const double buzz = diffEnergy (withBuzz, noBuzz);
    CHECK (buzz > -45.0 && buzz < -10.0, "the snare's buzz under the kick: %.1f dB (want a little)", buzz);
    const auto hats = run (hat, [] (Project&) {});
    const auto hatsNoSnareMic = run (hat, [&] (Project& p) { p.tracks[(size_t) snare].levelDb = -60.0f; });
    const double bleed = diffEnergy (hats, hatsNoSnareMic);
    CHECK (bleed > -40.0 && bleed < -6.0, "the hats in the snare mic: %.1f dB (want some)", bleed);
    std::printf ("    snare buzz under the kick %.1f dB; hats in the snare mic %.1f dB (of the whole)\n", buzz, bleed);
}

int main()
{
    // (FULLER_BENCH: time FULLER idling, a few seconds of blocks of 128)
    if (std::getenv ("FULLER_BENCH") != nullptr)
    {
        Project pr;
        pr.setKit (defaultKit());
        DrumEngine e (pr);
        e.prepare (kSR, 128, 0);
        e.kitChanged();
        juce::AudioBuffer<float> out (2, 128);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const int blocks = std::atoi (std::getenv ("FULLER_BENCH")) > 0 ? std::atoi (std::getenv ("FULLER_BENCH")) : 20000;
        for (int b = 0; b < blocks; ++b) e.process (out.getArrayOfWritePointers(), 2, 128);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::printf ("FULLER idle: %.1f us a block of 128\n", ms * 1000.0 / blocks);
        return 0;
    }

    juce::ScopedJuceInitialiser_GUI init;
    const auto demo = juce::SystemStats::getEnvironmentVariable ("THOREAU_DEMO", {});
    if (demo.isNotEmpty())
    {
        const int pieceKit = juce::SystemStats::getEnvironmentVariable ("THOREAU_DEMO_PIECES", "-1").getIntValue();
        if (pieceKit >= 0)
        {
            // each drum of one kit on its own, raw (no mics / room): a hit, then a soft one
            juce::File (demo).createDirectory();
            for (int t = 0; t < kTracks; ++t)
            {
                const auto& slot = kitAt (pieceKit).slots[(size_t) t];
                AcousticDrum d; d.prepare (kSR);
                juce::AudioBuffer<float> b (1, (int) (kSR * 3));
                b.clear();
                d.start (slot.model, {}, 1.0f, 0.0, 7u);
                for (int pos = 0; pos < b.getNumSamples(); pos += 256)
                {
                    if (pos == (int) (kSR * 1.5) / 256 * 256) d.excite (0.4f, 0.0, 8u);
                    d.render (b.getWritePointer (0) + pos, juce::jmin (256, b.getNumSamples() - pos));
                }
                auto f = juce::File (demo).getChildFile ("piece " + juce::String (t).paddedLeft ('0', 2) + " " + juce::File::createLegalFileName (slot.name) + ".wav");
                f.deleteFile();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
                if (auto* w = wav.createWriterFor (os.get(), kSR, 1, 24, {}, 0)) { os.release(); std::unique_ptr<juce::AudioFormatWriter> wr (w); wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
            }
            return 0;
        }
        if (juce::SystemStats::getEnvironmentVariable ("THOREAU_DEMO_HATS", {}).isNotEmpty())
        {
            // hats alone (two bars), then the kit's beat (two bars)
            juce::File (demo).createDirectory();
            for (int k : { 7, 1, 9, 10, 12 })
            {
                Project pr; pr.setKit (k);
                for (auto& p : pr.patterns) p.clear();
                pr.loadGroove (k, 1, 2);
                auto& h = pr.patterns[0];
                h.length = 16; h.stepsPerBeat = 4;
                const char* cl = "xgogxgogxgogxg..";
                for (int i = 0; i < 16; ++i)
                    h.steps[4][(size_t) i] = (uint8_t) (cl[i] == 'x' ? 3 : cl[i] == 'o' ? 2 : cl[i] == 'g' ? 1 : 0);
                h.steps[5][14] = 2;
                pr.bpm = 100.0; pr.swing = 50.0f;
                pr.setSong ({ { 0, 2 }, { 1, 2 } });
                DrumEngine e (pr); e.prepare (kSR, 512, 0); e.setPlayMode (PlayMode::song); e.play();
                const double secs = pr.songBeats() * 60.0 / 100.0 + 1.5;
                juce::AudioBuffer<float> all (2, (int) (secs * kSR)), out (2, 512);
                for (int pos = 0; pos < all.getNumSamples(); pos += 512)
                {
                    const int m = juce::jmin (512, all.getNumSamples() - pos);
                    e.process (out.getArrayOfWritePointers(), 2, m);
                    for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, pos, out, ch, 0, m);
                }
                auto f = juce::File (demo).getChildFile ("hats " + juce::String (k).paddedLeft ('0', 2) + ".wav");
                f.deleteFile();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
                if (auto* w = wav.createWriterFor (os.get(), kSR, 2, 24, {}, 0)) { os.release(); std::unique_ptr<juce::AudioFormatWriter> wr (w); wr->writeFromAudioSampleBuffer (all, 0, all.getNumSamples()); }
            }
            return 0;
        }
        renderDemos (juce::File (demo));
        return 0;
    }
    if (juce::SystemStats::getEnvironmentVariable ("THOREAU_ONLY_TRIGGERS", {}).isNotEmpty())
    {
        testTriggers();
        testTriggerRealHits();
        std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
        return failures == 0 ? 0 : 1;
    }
    if (juce::SystemStats::getEnvironmentVariable ("THOREAU_ONLY_REAL", {}).isNotEmpty())
    {
        testRealism();
        std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
        return failures == 0 ? 0 : 1;
    }
    if (juce::SystemStats::getEnvironmentVariable ("THOREAU_ONLY_SYNC", {}).isNotEmpty())
    {
       #if THOREAU_HAVE_HAWTHORNE
        testTapeSyncEndToEnd();
       #endif
        std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
        return failures == 0 ? 0 : 1;
    }
    testVoices();
    testSequencer();
    testInternalClock();
    testKitPieces();
    testKitRoomsAndBus();
    testHats();
    testRealism();
    testTriggers();
    testTriggerRealHits();
    testFeelAndKits();
   #if THOREAU_HAVE_HAWTHORNE
    testTapeSyncEndToEnd();
   #else
    std::printf ("[4] skipped: build with -DHAWTHORNE_SOURCE=<Hawthorne checkout> for the end-to-end sync test\n");
   #endif
    std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
