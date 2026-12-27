#pragma once

#include "../BaseProcessor.h"

class BassCleaner : public BaseProcessor
{
public:
    explicit BassCleaner (UndoManager* um = nullptr);

    ProcessorType getProcessorType() const override { return Tone; }
    static ParamLayout createParameterLayout();

    void prepare (double sampleRate, int samplesPerBlock) override;
    void processAudio (AudioBuffer<float>& buffer) override;

private:
    inline void calcCoefs (float Rv1Val) noexcept
    {
        // in float it is silent at 192 kHz with 16x oversampling
        const double c3 = C3, c4 = C4, r4 = R4, rv1 = Rv1Val;
        double b_s[] { c3 * c4 * rv1, c3 + c4, 0.0 };
        double a_s[] { c3 * c4 * rv1 * r4, r4 * (c3 + c4) + c3 * rv1, 1.0 };

        double b[3], a[3];
        chowdsp::ConformalMaps::Transform<double, 2>::bilinear (b, a, b_s, a_s, 2.0 * fs);

        b[0] *= 3200.0;
        b[1] *= 3200.0;
        b[2] *= 3200.0;

        for (auto& filt : iir)
            filt.setCoefs (b, a);
    }

    float C3 = 1.0e-6f;
    float C4 = 47.0e-9f;
    float R4 = 3.3e3f;
    static constexpr float Rv1Value = 50.0e3f;

    chowdsp::FloatParameter* cleanParam = nullptr;

    float fs = 48000.0f;
    SmoothedValue<float, ValueSmoothingTypes::Linear> Rv1;

    chowdsp::IIRFilter<2, double> iir[2];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BassCleaner)
};
