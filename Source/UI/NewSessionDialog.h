#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Audio/MultitrackRecorder.h"
#include <functional>

namespace zynforge
{
    // Pro Tools-style "New Session" dialog. Configures the session name,
    // local-storage location, file type, sample rate and bit depth.
    //
    // The callback fires only on Create; Cancel returns silently. It returns
    // whether the session was made: the dialog stays up, with what was typed,
    // when it was not (the main window's status line says why).
    class NewSessionDialog
    {
    public:
        struct Result
        {
            juce::String  name;
            juce::File    location;        // parent folder for the new session
            CaptureFormat captureFormat { CaptureFormat::Wav24 };   // derived from file type + bit depth
            double        sampleRate { 48000.0 };
        };

        using ResultCallback = std::function<bool (const Result&)>;

        // Opens modal-async. defaultLocation is the parent folder shown
        // in the picker (typically ~/Music/Zynforge Sessions). lastSR is
        // pre-selected in the Sample Rate combo.
        static void launch (const juce::File& defaultLocation,
                            double            lastSampleRate,
                            CaptureFormat     lastCaptureFormat,
                            ResultCallback    onCreate);
        // Tests answer in place of the window.
        inline static std::function<void (ResultCallback)> launchForTests;
    };
}
