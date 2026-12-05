#include "MidiControlSurface.h"
#include "AudioEngine.h"

namespace zynforge
{
    static void onMessageThread (std::function<void()> callback)
    {
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) callback();
        else juce::MessageManager::callAsync (std::move (callback));
    }

    MidiControlSurface::MidiControlSurface (AudioEngine& e) : engine (e)
    {
        for (int i = 0; i < kStrips; ++i)
        { lastFaderDb[i] = -999.0f; lastMute[i] = lastSolo[i] = lastArm[i] = false;
          lastMeter[i] = -1; lastPan[i] = -2.0f; lastName[i] = {}; }
    }

    MidiControlSurface::~MidiControlSurface() { stop(); }

    bool MidiControlSurface::start (const juce::String& inputName, const juce::String& outputName)
    {
        stop();
        for (const auto& d : juce::MidiInput::getAvailableDevices())
            if (d.name == inputName) { input = juce::MidiInput::openDevice (d.identifier, this); break; }
        for (const auto& d : juce::MidiOutput::getAvailableDevices())
            if (d.name == outputName) { output = juce::MidiOutput::openDevice (d.identifier); break; }

        if (input != nullptr) input->start();
        // The surface may still show an earlier run, so everything goes out,
        // the LEDs that are off and the names that are empty included.
        forceRefresh.store (true, std::memory_order_relaxed);
        // A surface unplugged and plugged back in came back blank, its faders
        // where it left them, so the first touch jumped the mix (audit
        // 2026-12-04 NET-06). Any change to the MIDI devices sends it all again.
        deviceListWatch = juce::MidiDeviceListConnection::make ([this] { refreshAll(); });
        startTimerHz (15);
        return input != nullptr;   // a surface with only output still echoes, but input is the point
    }

    void MidiControlSurface::stop()
    {
        deviceListWatch.reset();
        stopTimer();
        if (input  != nullptr) { input->stop(); input.reset(); }
        output.reset();
    }

    void MidiControlSurface::refreshAll() noexcept
    {
        for (auto& touched : faderTouched)   touched.store (false, std::memory_order_relaxed);
        for (auto& released : faderReleased) released.store (true, std::memory_order_relaxed);
        forceRefresh.store (true, std::memory_order_relaxed);
    }

    void MidiControlSurface::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
    {
        // A surface power-cycled behind a MIDI interface changes no device; it
        // says it has started up (NET-06). A hand on a fader then is gone too.
        if (m.isSysEx())
        {
            if (mcu::surfaceStartedUp (m.getSysExData(), m.getSysExDataSize())) refreshAll();
            return;
        }

        // A hand on a fader changes nothing in the session, so it counts under
        // LOCK too: the echo must never fight the hand.
        if (m.isNoteOnOrOff())
            if (const int fader = mcu::touchedFader (m.getNoteNumber()); fader >= 0)
            {
                const bool down = m.isNoteOn();   // velocity 0 is a release
                faderTouched[(size_t) fader].store (down, std::memory_order_relaxed);
                if (! down) faderReleased[(size_t) fader].store (true, std::memory_order_relaxed);
                return;
            }

        if (engine.areControlsLocked()) return;
        auto& rec = engine.getRecorder();
        const int bank = bankOffset.load (std::memory_order_relaxed);
        const auto engineHandle = engine.getAsyncHandle();

        // Any operation that indexes a TrackState is marshaled to the message
        // thread (finding #7a). setTrackCount() shrinks the track vector on the
        // message thread; reading getNumTracks() then getTrack(ch) off-thread is
        // a TOCTOU that can dereference a freed TrackState mid-shrink. Running
        // the bounds-check + access together on the message thread serialises
        // them against setTrackCount. Latency is one message-loop tick --
        // imperceptible on a control surface. Lambdas capture the engine's
        // invalidatable shared handle, so queued input becomes a no-op if the
        // owning AudioEngine is destroyed before the message loop runs it.

        // Motor fader move -> channel gain.
        if (m.isPitchWheel())
        {
            // The 9th fader (MIDI channel 9) is the master / monitor level
            // (not track-indexed -- setMasterGainDbFast is a plain atomic).
            if (mcu::isMasterFader (m.getChannel()))
            {
                engine.setMasterGainDbFast (mcu::faderToDb (m.getPitchWheelValue()));
                masterMovedAtMs.store (juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter()),
                                       std::memory_order_relaxed);
                return;
            }

            const int ch = bank + (m.getChannel() - 1);   // MCU channel 1..8 -> strip + bank
            const float db = mcu::faderToDb (m.getPitchWheelValue());
            onMessageThread ([engineHandle, ch, db]
            {
                auto* eng = engineHandle->load (std::memory_order_acquire);
                if (eng == nullptr || eng->areControlsLocked()) return;
                auto& r = eng->getRecorder();
                if (ch >= 0 && ch < r.getNumTracks())
                {
                    eng->setTrackGainDb (ch, db);
                    // The physical MCU bank exposes either half of a logical
                    // stereo strip. Apply the same fader value to its partner.
                    if (r.getTrack (ch).isStereo.load() && ch + 1 < r.getNumTracks())
                        eng->setTrackGainDb (ch + 1, db);
                    else if (ch > 0 && r.getTrack (ch - 1).isStereo.load())
                        eng->setTrackGainDb (ch - 1, db);
                }
            });
            return;
        }

        // Jog wheel -> scrub the transport position (relative encoder). One
        // tick ~ 1/30 s. Marshaled (finding #7b): the read-modify-write of the
        // player position runs entirely on the message thread, so it can't
        // interleave with other transport ops or a shrink.
        if (m.isController() && mcu::isJogCc (m.getControllerNumber()))
        {
            const int delta = mcu::decodeJogDelta (m.getControllerValue());
            onMessageThread ([engineHandle, delta]
            {
                auto* eng = engineHandle->load (std::memory_order_acquire);
                if (eng == nullptr || eng->areControlsLocked()) return;
                auto& player = eng->getPlayer();
                const double sr = juce::jmax (1.0, player.getSampleRate());
                const auto step = (juce::int64) std::lround (sr / 30.0) * (juce::int64) delta;
                const auto target = player.getPositionSamples() + step;
                // The same question every remote locate asks (SceneFollow.h).
                if (const auto why = eng->getRemotes().punchLocateRefusal (target); why.isNotEmpty())
                {
                    eng->getRemotes().noteJogHeld (why);
                    return;
                }
                player.setPositionSamples (target);
            });
            return;
        }

        // V-pot turn -> pan (relative encoder).
        if (m.isController() && mcu::isVpotCc (m.getControllerNumber()))
        {
            const int ch = bank + mcu::vpotStrip (m.getControllerNumber());
            const int delta = mcu::decodeVpotDelta (m.getControllerValue());
            onMessageThread ([engineHandle, ch, delta]
            {
                auto* eng = engineHandle->load (std::memory_order_acquire);
                if (eng == nullptr || eng->areControlsLocked()) return;
                auto& r = eng->getRecorder();
                if (ch >= 0 && ch < r.getNumTracks())
                {
                    auto& t = r.getTrack (ch);
                    // Through the engine so the pan is persisted: a bare store
                    // snapped back to the saved pan on the next +CH / restart.
                    eng->setTrackPan (ch, t.pan.load (std::memory_order_relaxed) + (float) delta * 0.05f);
                }
            });
            return;
        }

        if (! (m.isNoteOn() && m.getVelocity() > 0)) return;
        const auto hit = mcu::decodeButton (m.getNoteNumber());
        const int ch = bank + hit.strip;

        switch (hit.action)
        {
            case mcu::Action::BankLeft:
            case mcu::Action::ChanLeft:
            {
                const int step = hit.action == mcu::Action::BankLeft ? kStrips : 1;
                bankOffset.store (juce::jmax (0, bank - step), std::memory_order_relaxed);
                forceRefresh.store (true, std::memory_order_relaxed);
                return;
            }
            case mcu::Action::BankRight:
            case mcu::Action::ChanRight:
            {
                const int step = hit.action == mcu::Action::BankRight ? kStrips : 1;
                const int maxBank = juce::jmax (0, rec.getNumTracks() - kStrips);
                bankOffset.store (juce::jmin (maxBank, bank + step), std::memory_order_relaxed);
                forceRefresh.store (true, std::memory_order_relaxed);
                return;
            }
            case mcu::Action::Mute:
                // Engine setter: mirrors a stereo pair (this used to leave one
                // leg in the opposite state) and holds the structure lock.
                onMessageThread ([engineHandle, ch]
                { if (auto* eng = engineHandle->load (std::memory_order_acquire); eng != nullptr && ! eng->areControlsLocked()) eng->toggleTrackMuted (ch); });
                return;
            case mcu::Action::Solo:
                // Engine setter: mirrors a stereo pair (this used to leave one
                // leg in the opposite state) and holds the structure lock.
                onMessageThread ([engineHandle, ch]
                { if (auto* eng = engineHandle->load (std::memory_order_acquire); eng != nullptr && ! eng->areControlsLocked()) eng->toggleTrackSoloed (ch); });
                return;
            case mcu::Action::Arm:
                // Engine setter: mirrors a stereo pair (this used to leave one
                // leg in the opposite state) and holds the structure lock. It
                // refuses during a take, which the press used to do in silence
                // (audit 2026-12-04 NET-05).
                onMessageThread ([engineHandle, ch]
                {
                    auto* eng = engineHandle->load (std::memory_order_acquire);
                    if (eng == nullptr || eng->areControlsLocked()) return;
                    if (eng->isRecording())
                        eng->getRemotes().showHostStatus ("Surface ARM refused -- a take is rolling; arm changes wait for STOP");
                    else
                        eng->toggleTrackArmed (ch);
                });
                return;
            case mcu::Action::Play:
            case mcu::Action::Stop:
            case mcu::Action::Record:
            {
                // Transport touches the player -> marshal to the message thread.
                const auto a = hit.action;
                onMessageThread ([engineHandle, a]
                {
                    auto* eng = engineHandle->load (std::memory_order_acquire);
                    if (eng == nullptr || eng->areControlsLocked()) return;
                    juce::String refused;
                    // Through the host's door as well: stopping the transport
                    // under a selection punch would cut it short (the host
                    // refuses that, and says STOP ends a punch).
                    if (a == mcu::Action::Stop || (a == mcu::Action::Play && eng->isPlaying()))
                    {
                        const bool wasPlaying = eng->isPlaying();
                        if (! eng->performRemoteTransport (AudioEngine::RemoteTransportAction::StopPlay, refused))
                        {
                            if (refused.isNotEmpty())
                                eng->getRemotes().showHostStatus ("Surface STOP refused -- " + refused);
                        }
                        // It stops playback only, and a take ends at the Mac
                        // (RECORD is not wired here either). A press that did
                        // nothing during a take used to say nothing too. (A
                        // PUNCH-mode pass it stopped ends where it stopped.)
                        else if (a == mcu::Action::Stop && ! wasPlaying && eng->isRecording())
                            eng->getRemotes().showHostStatus ("Surface STOP doesn't end a take; use STOP on the Mac");
                        return;
                    }
                    // The host's door, like every other remote: it refuses in
                    // PUNCH mode, where rolling into the range opens a punch.
                    if (a == mcu::Action::Play
                        && ! eng->performRemoteTransport (AudioEngine::RemoteTransportAction::StartPlay, refused)
                        && refused.isNotEmpty())
                        eng->getRemotes().showHostStatus ("Surface PLAY refused -- " + refused);
                    // Record over MCU intentionally not wired in v1 (avoids an
                    // accidental take from a stray surface press).
                });
                return;
            }
            default: return;
        }
    }

    void MidiControlSurface::send (const juce::MidiMessage& message)
    {
        if (sendHookForTests != nullptr) sendHookForTests (message);
        else if (output != nullptr)      output->sendMessageNow (message);
    }

    // The take clock during a take, as the window's take clock reads it: the
    // player stands still through a plain take, and the display froze at the
    // parked playhead while the Mac's clock ran (audit 2026-12-04 NET-07). A
    // punch rolls the player, whose position is the take's place then.
    double MidiControlSurface::timeDisplaySeconds()
    {
        auto& player = engine.getPlayer();
        if (engine.isRecording() && ! player.isPlaying())
        {
            // The take's own rate: in this process, the helper's, else the device's.
            double rate = engine.getTakeSampleRate();
            if (rate <= 0.0)
                if (const auto status = engine.captureStatus(); status.source == "daemon")
                    rate = status.sampleRate;
            if (rate <= 0.0)
                if (auto* device = engine.getDeviceManager().getCurrentAudioDevice())
                    rate = device->getCurrentSampleRate();
            if (rate <= 0.0) rate = player.getSampleRate();
            return (double) engine.getRecordTimelineSamples() / juce::jmax (1.0, rate);
        }
        return (double) player.getPositionSamples() / juce::jmax (1.0, player.getSampleRate());
    }

    void MidiControlSurface::timerCallback()
    {
        // A held fader sends a stream of values. The setting is written once,
        // when it rests, and this runs with no output port too.
        if (const auto moved = masterMovedAtMs.load (std::memory_order_relaxed);
            moved != 0 && juce::Time::getMillisecondCounter() - moved >= kMasterSaveAfterMs)
        {
            masterMovedAtMs.store (0, std::memory_order_relaxed);
            engine.setMasterGainDb (engine.getMasterGainDb());
        }

        if (output == nullptr && sendHookForTests == nullptr) return;
        auto& rec = engine.getRecorder();
        const int n    = rec.getNumTracks();
        const int bank = bankOffset.load (std::memory_order_relaxed);

        // After a bank move the surface still shows the old strips, whatever
        // was last sent, so a button or name that is now off or empty has to go
        // out too. There is no "last" value that compares unequal to both.
        const bool force = forceRefresh.exchange (false, std::memory_order_relaxed);
        if (force)
        {
            for (int i = 0; i < kStrips; ++i)
            { lastFaderDb[i] = -999.0f; lastMeter[i] = -1; lastPan[i] = -2.0f; }
            lastMasterDb = -999.0f; lastTimecode = {};
        }

        for (int i = 0; i < kStrips; ++i)
        {
            const int  ch     = bank + i;
            const bool present = ch >= 0 && ch < n;
            const float dB  = present ? rec.getTrack (ch).gainDb.load (std::memory_order_relaxed) : mcu::kFaderMinDb;
            const bool mute = present && rec.getTrack (ch).muted.load (std::memory_order_relaxed);
            const bool solo = present && rec.getTrack (ch).soloed.load (std::memory_order_relaxed);
            const bool arm  = present && rec.getTrack (ch).armed.load (std::memory_order_relaxed);
            const float pan = present ? rec.getTrack (ch).pan.load (std::memory_order_relaxed) : 0.0f;
            const int   met = present ? mcu::peakToMeter (rec.getTrack (ch).peak.load (std::memory_order_relaxed)) : 0;
            const auto  name = present ? rec.getTrack (ch).name : juce::String();

            // A touched fader is the hand's; once let go it gets the engine's
            // value, even unchanged, since the motor was not following it.
            const bool released = faderReleased[(size_t) i].exchange (false, std::memory_order_relaxed);
            if (! faderTouched[(size_t) i].load (std::memory_order_relaxed)
                && (released || std::abs (dB - lastFaderDb[i]) > 0.05f))
            { send (mcu::fader (i, dB)); lastFaderDb[i] = dB; }
            if (force || mute != lastMute[i]) { send (mcu::led (mcu::Action::Mute, i, mute)); lastMute[i] = mute; }
            if (force || solo != lastSolo[i]) { send (mcu::led (mcu::Action::Solo, i, solo)); lastSolo[i] = solo; }
            if (force || arm  != lastArm[i])  { send (mcu::led (mcu::Action::Arm,  i, arm));  lastArm[i]  = arm; }
            if (std::abs (pan - lastPan[i]) > 0.01f) { send (mcu::vpotRing (i, pan)); lastPan[i] = pan; }
            if (met != lastMeter[i]) { send (mcu::meter (i, met)); lastMeter[i] = met; }
            if (force || name != lastName[i]) { send (mcu::scribble (i, name)); lastName[i] = name; }
        }

        const bool playing = engine.isPlaying();
        if (force || playing != lastPlaying)
        {
            send (mcu::led (mcu::Action::Play, 0, playing));
            send (mcu::led (mcu::Action::Stop, 0, ! playing));
            lastPlaying = playing;
        }
        // The REC light shows a take, local or the helper's, wherever it was
        // started: with only PLAY and STOP lit, a punch the surface could not
        // stop looked finished.
        const bool recording = engine.isRecording();
        if (force || recording != lastRecording)
        {
            send (mcu::led (mcu::Action::Record, 0, recording));
            lastRecording = recording;
        }

        // Master / monitor motor fader (9th fader).
        const float masterDb = engine.getMasterGainDb();
        const bool masterReleased = faderReleased[kStrips].exchange (false, std::memory_order_relaxed);
        if (! faderTouched[kStrips].load (std::memory_order_relaxed)
            && (masterReleased || std::abs (masterDb - lastMasterDb) > 0.05f))
        { send (mcu::masterFader (masterDb)); lastMasterDb = masterDb; }

        // Time display: HH:MM:SS:FF (30 fps). Only the 8 changed digits are
        // resent (timeString gives a stable 8-char key).
        const double posSeconds = timeDisplaySeconds();
        const auto tc = mcu::timeString (posSeconds, 30);
        if (tc != lastTimecode)
        {
            std::vector<juce::MidiMessage> digits;
            mcu::timeDisplayMessages (posSeconds, 30, digits);
            for (const auto& d : digits) send (d);
            lastTimecode = tc;
        }
    }
}
