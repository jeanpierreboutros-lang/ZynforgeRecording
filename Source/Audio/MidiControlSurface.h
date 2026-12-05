#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "McuProtocol.h"

#include <array>
#include <atomic>

namespace zynforge
{
    class AudioEngine;

    // Mackie-Control-compatible MIDI control surface (also covers FaderPort in
    // MCU mode). Bidirectional: the surface drives the app (faders -> gain,
    // transport, mute/solo/arm) and the app echoes state back (motor faders,
    // scribble-strip names, button LEDs). v1 = the first 8 channels (bank 0).
    //
    // Channel state (gain/mute/solo/arm) is written as plain atomic stores, so
    // it's safe straight off the MIDI thread; transport changes are marshalled
    // to the message thread.
    class MidiControlSurface final : private juce::MidiInputCallback,
                                     private juce::Timer
    {
    public:
        explicit MidiControlSurface (AudioEngine& e);
        ~MidiControlSurface() override;

        bool start (const juce::String& inputName, const juce::String& outputName);
        void stop();
        bool isActive() const noexcept { return input != nullptr; }

    private:
        friend class OctoberRegressionTests;
        friend class EngineReviewRepairTests;
        friend class NetworkFixTests;
        friend class NetworkStateTests;
        friend class NetFix20261116Tests;
        friend class Fix20261205NetTests;
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
        void timerCallback() override;   // push fader / name / LED state to the surface
        void send (const juce::MidiMessage&);
        // Everything goes out again on the next tick, every fader as let go:
        // the surface has started up again and shows its power-on state.
        void refreshAll() noexcept;
        // Seconds the time display shows: the take clock during a take.
        double timeDisplaySeconds();

        AudioEngine& engine;
        std::unique_ptr<juce::MidiInput>  input;
        std::unique_ptr<juce::MidiOutput> output;
        std::function<void (const juce::MidiMessage&)> sendHookForTests;
        // A replugged USB surface changes the MIDI device list. Message thread.
        juce::MidiDeviceListConnection deviceListWatch;

        static constexpr int kStrips = 8;
        std::atomic<int>  bankOffset   { 0 };       // first engine channel on fader 0
        std::atomic<bool> forceRefresh { false };   // full re-push on connect and after a bank move
        static constexpr juce::uint32 kMasterSaveAfterMs = 500;
        std::atomic<juce::uint32> masterMovedAtMs { 0 };   // 0 = nothing to save
        float        lastFaderDb [kStrips];
        bool         lastMute    [kStrips];
        bool         lastSolo    [kStrips];
        bool         lastArm     [kStrips];
        int          lastMeter   [kStrips];
        float        lastPan     [kStrips];
        juce::String lastName    [kStrips];
        bool         lastPlaying { false };
        bool         lastRecording { false };
        float        lastMasterDb { -999.0f };   // 9th (master) motor fader echo
        // A hand is on the fader (MCU touch), so the app does not move it; on
        // release the surface is given the engine's value once. [kStrips] is
        // the master. Written on the MIDI thread, read by the timer.
        std::array<std::atomic<bool>, kStrips + 1> faderTouched {};
        std::array<std::atomic<bool>, kStrips + 1> faderReleased {};
        juce::String lastTimecode;               // 7-seg time display echo
    };
}
