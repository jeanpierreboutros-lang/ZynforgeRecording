#pragma once

#include <juce_osc/juce_osc.h>
#include "../Network/DeskMacro.h"
#include "../Network/OscPacketReceiver.h"
#include <functional>
#include <map>

namespace zynforge
{
    class AudioEngine;

    // OSC receiver wired into AudioEngine. Listens on a configurable UDP
    // port and parses messages from any of the supported console dialects
    // -- DiGiCo (Quantum / SD OSC), Allen & Heath (Avantis / SQ),
    // Solid State Logic (SSL Live), Yamaha (DM7, RIVAGE PM), and a
    // generic /zynforge/* path for tablet apps / TouchOSC / homebrew
    // remotes.
    //
    // All callbacks fire on the message thread so AudioEngine setters
    // can be called safely. Datagrams are parsed by OscPacketReceiver,
    // never juce::OSCReceiver: the port is open to the LAN and JUCE's
    // parser could be crashed by one nested-bundle packet.
    class OscRemote : private OscPacketReceiver,
                      private juce::OSCReceiver::Listener<
                                  juce::OSCReceiver::MessageLoopCallback>
    {
    public:
        enum class Dialect
        {
            Generic,      // /zynforge/*
            DiGiCo,       // /Console/*
            AllenHeath,   // /sq/* (Avantis / SQ)
            SSL,          // /sslnet/* (SSL Live)
            Yamaha        // /Yamaha/* / /RIVAGE/* (DM7, RIVAGE PM)
        };

        explicit OscRemote (AudioEngine&);
        ~OscRemote() override;

        bool start (int udpPort);
        void stop();

        bool   isListening() const noexcept { return listening; }
        int    getPort()     const noexcept { return port; }
        Dialect getDialect() const noexcept { return dialect; }
        void    setDialect (Dialect d);

        // Test seam: route a message synchronously, exactly as the socket
        // path would (parse + dialect dispatch + engine setters). Lets unit
        // tests exercise the full OSC wiring without a UDP socket or the
        // message loop.
        void dispatchForTest (const juce::OSCMessage& m, const Source& from = {})
        { testDispatch = true; deliverForTests (juce::OSCBundle::Element (m), from); testDispatch = false; }
        // The same, arriving at a chosen time (milliseconds).
        void dispatchForTest (const juce::OSCMessage& m, double nowMs)
        { testNowMs = nowMs; dispatchForTest (m); testNowMs = -1.0; }
        juce::String getAccessToken() const { return accessToken; }

    private:
        friend class ReviewNetworkRepairTests;
        friend class AuditSecurityTests;
        // Injection seam only: the red baseline deliberately retains its
        // current token generation until a regression proves the defect.
        std::function<bool(void*, size_t)> entropyProviderForTests;
        void oscMessageReceived (const juce::OSCMessage&) override;
        void oscBundleReceived (const juce::OSCBundle&) override;

        // Dialect dispatchers -- return true if the message was handled.
        bool handleGeneric    (const juce::OSCMessage&);
        bool handleDiGiCo     (const juce::OSCMessage&);
        bool handleAllenHeath (const juce::OSCMessage&);
        bool handleSSL        (const juce::OSCMessage&);
        bool handleYamaha     (const juce::OSCMessage&);

        // Helpers that touch the engine.
        void recordStart();
        void recordStop();
        void playStart();
        void playStop (const juce::String& label);
        // A transport the host refused, said where the tablet is set up.
        void sayRefused (const juce::String& label, const juce::String& error, bool hostShowsWhy);
        juce::String lastRefusalNotice;
        double lastRefusalNoticeMs { -1.0e9 };
        void dropMarker (const juce::String& name);
        void sceneRecalled (int sceneNumber, const juce::String& sceneName = {});
        void setChannelName   (int oneBasedIndex, const juce::String&);
        void setChannelMute   (int oneBasedIndex, bool muted);
        void setChannelArm    (int oneBasedIndex, bool armed);
        void setChannelColour (int oneBasedIndex, juce::uint32 rgb);
        void setChannelGain   (int oneBasedIndex, float dB);   // console preamp/trim → trim-follow

        // Shared channel-op dispatch -- returns true if the {ch1, key}
        // pair matched a known action (name / mute / arm / colour).
        bool dispatchChannelOp (int oneBasedIndex,
                                const juce::String& key,
                                const juce::OSCMessage&, bool allowControl = false);

        AudioEngine& engine;
        Dialect      dialect    { Dialect::Generic };
        int          port       { 8000 };
        bool         listening  { false };
        juce::String accessToken;
        bool testDispatch { false };
        double testNowMs { -1.0 };
        deskmacro::Debouncer stopDebouncer;     // /zynforge/stop presses
        deskmacro::Debouncer markerDebouncer;   // /zynforge/marker presses
        deskmacro::ValuelessPairs markerPairs;  // a valueless /zynforge/marker press and its release, by name
        deskmacro::Debouncer sceneDebouncer;    // /zynforge/scene presses
        std::map<juce::String, double> lastValuelessNoticeMs;   // by address
        void refuseValueless (const juce::String& key, const juce::String& address,
                              const juce::String& value, double nowMs);
        static constexpr double kWrongTokenNoticeMs = 5000.0;
        double lastWrongTokenNoticeMs { -1.0e9 };
        void refuseWrongToken (double nowMs);
    };
}
