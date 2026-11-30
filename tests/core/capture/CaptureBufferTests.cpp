#include <melisma/core/capture/CaptureBuffer.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>
#include <vector>

using melisma::capture::CaptureBuffer;

namespace
{
std::vector<float> ramp (std::size_t n, float start)
{
    std::vector<float> v (n);
    for (std::size_t i = 0; i < n; ++i)
    {
        v[i] = start + static_cast<float> (i);
    }
    return v;
}
} // namespace

TEST_CASE ("Capture stores audio at its host position", "[core][capture]")
{
    CaptureBuffer buffer (1000.0, 256, 60.0);
    buffer.prepareAhead (5000, 2.0);

    const auto a = ramp (300, 0.0f);
    const auto b = ramp (300, 300.0f);
    buffer.write (5000, a.data(), a.size()); // origin = 5000
    buffer.write (5300, b.data(), b.size());

    REQUIRE (buffer.hasAudio());
    CHECK (buffer.originPosition() == 5000);
    CHECK (buffer.capturedSeconds() == 0.6);
    const auto audio = buffer.extract();
    REQUIRE (audio.size() == 600);
    for (std::size_t i = 0; i < 600; ++i)
    {
        CHECK (audio.samples[i] == static_cast<float> (i));
    }
    CHECK (buffer.droppedSamples() == 0);
}

TEST_CASE ("Capture handles relocation and loops", "[core][capture]")
{
    CaptureBuffer buffer (1000.0, 256, 60.0);
    buffer.prepareAhead (1000, 2.0);
    const auto block = ramp (100, 1.0f);

    buffer.write (1000, block.data(), block.size());
    buffer.write (1500, block.data(), block.size()); // jump forward: a gap of silence
    buffer.write (900, block.data(), block.size());  // jump back before the origin: ignored
    buffer.write (1000, block.data(), block.size()); // loop back: overwrites the same place

    const auto audio = buffer.extract();
    REQUIRE (audio.size() == 600);
    CHECK (audio.samples[0] == 1.0f);
    CHECK (audio.samples[250] == 0.0f); // the gap
    CHECK (audio.samples[500] == 1.0f);
    CHECK (buffer.originPosition() == 1000);
}

TEST_CASE ("Without prepared chunks the audio thread drops instead of allocating", "[core][capture]")
{
    CaptureBuffer buffer (1000.0, 256, 1.0); // at most one second
    const auto block = ramp (100, 1.0f);
    buffer.write (0, block.data(), block.size()); // nothing prepared
    CHECK (buffer.droppedSamples() == 100);

    buffer.prepareAhead (0, 10.0); // clamps to the one-second limit
    const auto longBlock = ramp (1500, 0.0f);
    buffer.write (0, longBlock.data(), longBlock.size());
    CHECK (buffer.droppedSamples() > 100); // beyond the limit
    CHECK (buffer.extract().size() >= 1000);
}

TEST_CASE ("Recording while the message thread prepares chunks", "[core][capture]")
{
    // Audio thread writes 10 s in 64-sample blocks while the message thread
    // keeps allocating 0.5 s ahead, as the plugin's timer does.
    CaptureBuffer buffer (8000.0, 512, 60.0);
    buffer.prepareAhead (0, 0.5);
    std::atomic<bool> done{false};
    std::thread audio (
        [&]
        {
            std::vector<float> block (64, 0.5f);
            for (std::int64_t pos = 0; pos < 80000; pos += 64)
            {
                buffer.write (pos, block.data(), block.size());
                std::this_thread::sleep_for (std::chrono::microseconds (20));
            }
            done = true;
        });
    while (!done)
    {
        buffer.prepareAhead (0, 0.5);
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
    audio.join();
    CHECK (buffer.droppedSamples() == 0);
    CHECK (buffer.capturedSeconds() == 10.0);
}
