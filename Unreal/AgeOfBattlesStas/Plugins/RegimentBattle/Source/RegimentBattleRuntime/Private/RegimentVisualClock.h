#pragma once

// Async work starts when a fixed step is due, possibly several render frames
// before publication. Keep the visual phase independent of queued simulation time.
struct FRegimentVisualClock
{
    double Alpha = 1.0;

    void Publish() { Alpha = 0.0; }
    void Advance(double Elapsed, double Duration, bool bPaused)
    {
        if (!bPaused && Alpha < 1.0)
        {
            Alpha += Elapsed / Duration;
            if (Alpha > 1.0)
                Alpha = 1.0;
        }
    }
};
