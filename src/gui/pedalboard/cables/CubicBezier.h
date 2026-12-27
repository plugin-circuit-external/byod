#pragma once

#include <pch.h>

/** The cubic Bezier curve from `start` to `end`, bent towards two control points. */
struct CubicBezier
{
    CubicBezier() = default;

    CubicBezier (juce::Point<float> start, juce::Point<float> control1, juce::Point<float> control2, juce::Point<float> end)
        : points { start, control1, control2, end }
    {
    }

    /** t runs from 0 (start) to 1 (end). De Casteljau: three points between the four, two between these, one between these */
    [[nodiscard]] juce::Point<float> getPointOnCubicBezier (float t) const
    {
        const auto between = [t] (juce::Point<float> a, juce::Point<float> b)
        { return a + (b - a) * t; };

        const auto a = between (points[0], points[1]);
        const auto b = between (points[1], points[2]);
        const auto c = between (points[2], points[3]);
        return between (between (a, b), between (b, c));
    }

    juce::Point<float> points[4];
};
