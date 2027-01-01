#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "data.h"
#include "eventqueue.h"
#include "gempyre_bitmap.h"
#include "gempyre_utils.h"
#include "timequeue.h"

using namespace std::chrono_literals;

namespace {

TEST(ExtendedTimeQueue, PendingTimersDoNotHideTheNextRunnableTimer) {
    Gempyre::TimeQueue queue;
    const auto first = queue.append(100ms, true, [](int) {});
    const auto second = queue.append(200ms, true, [](int) {});
    const auto third = queue.append(300ms, true, [](int) {});

    ASSERT_TRUE(queue.setPending(first));
    queue.reduce(100ms);

    const auto next = queue.copyTop();
    ASSERT_TRUE(next.has_value());
    EXPECT_EQ(next->id(), second);
    EXPECT_EQ(next->currentTime(), 100ms);

    ASSERT_TRUE(queue.setPending(second));
    queue.reduce(100ms);

    const auto final = queue.copyTop();
    ASSERT_TRUE(final.has_value());
    EXPECT_EQ(final->id(), third);
    EXPECT_EQ(final->currentTime(), 100ms);
}

TEST(ExtendedTimeQueue, RestoredPeriodicTimerReturnsToTheQueue) {
    Gempyre::TimeQueue queue;
    const auto periodic = queue.append(50ms, false, [](int) {});
    const auto later = queue.append(200ms, true, [](int) {});

    queue.reduce(50ms);
    ASSERT_TRUE(queue.setPending(periodic));
    ASSERT_TRUE(queue.restoreIf(periodic));

    const auto next = queue.copyTop();
    ASSERT_TRUE(next.has_value());
    EXPECT_EQ(next->id(), periodic);
    EXPECT_EQ(next->currentTime(), 50ms);

    ASSERT_TRUE(queue.remove(periodic));
    const auto remaining = queue.copyTop();
    ASSERT_TRUE(remaining.has_value());
    EXPECT_EQ(remaining->id(), later);
}

TEST(ExtendedTimerMgr, RemoveReportsWhetherTimerWasRemoved) {
    Gempyre::TimerMgr mgr;
    const auto id = mgr.append(1s, true, [](int) {});

    EXPECT_TRUE(mgr.remove(id));
    EXPECT_FALSE(mgr.remove(id));
}

TEST(ExtendedEventQueue, PreservesInsertionOrder) {
    Gempyre::EventQueue<std::string> queue;
    queue.push(std::string{"first"});
    queue.push(std::string{"second"});
    queue.push(std::string{"third"});

    ASSERT_EQ(queue.size(), 3U);
    EXPECT_EQ(queue.take(), "first");
    EXPECT_EQ(queue.take(), "second");
    EXPECT_EQ(queue.take(), "third");
    EXPECT_TRUE(queue.empty());
}

TEST(ExtendedData, ClonePreservesPayloadAndMetadata) {
    const std::vector<Gempyre::dataT> header{10, 20, 30, 40, 50};
    Gempyre::Data source(8, 7, "canvas", header);
    for (unsigned index = 0; index < source.elements(); ++index) {
        source[static_cast<int>(index)] = static_cast<Gempyre::dataT>(index * 17U + 3U);
    }

    const auto clone = source.clone();

    ASSERT_TRUE(clone);
    EXPECT_EQ(clone->elements(), source.elements());
    EXPECT_EQ(clone->size(), source.size());
    EXPECT_EQ(clone->owner(), source.owner());
    EXPECT_EQ(clone->header(), source.header());
    for (unsigned index = 0; index < source.elements(); ++index) {
        EXPECT_EQ((*clone)[static_cast<int>(index)], source[static_cast<int>(index)]);
    }

    source[0] = 0;
    EXPECT_NE(clone->operator[](0), source[0]);
}

TEST(ExtendedBase64, RoundTripsBoundaryLengths) {
    for (size_t size = 0; size <= 9; ++size) {
        std::vector<uint8_t> input(size);
        for (size_t index = 0; index < input.size(); ++index) {
            input[index] = static_cast<uint8_t>((index * 37U + 11U) & 0xFFU);
        }

        const auto encoded = GempyreUtils::base64_encode(input);
        const auto decoded = GempyreUtils::base64_decode(encoded);
        EXPECT_EQ(decoded, input) << "size=" << size;
    }
}

TEST(ExtendedBitmap, ClipPreservesRowsAndPixels) {
    Gempyre::Bitmap source(8, 6);
    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            source.set_pixel(x, y, Gempyre::Color::rgba(
                static_cast<Gempyre::dataT>(x),
                static_cast<Gempyre::dataT>(y),
                static_cast<Gempyre::dataT>(x + y),
                0xFF));
        }
    }

    const auto clipped = source.clip({2, 1, 4, 3});

    ASSERT_EQ(clipped.width(), 4);
    ASSERT_EQ(clipped.height(), 3);
    for (int y = 0; y < clipped.height(); ++y) {
        for (int x = 0; x < clipped.width(); ++x) {
            EXPECT_EQ(clipped.pixel(x, y), source.pixel(x + 2, y + 1))
                << "x=" << x << " y=" << y;
        }
    }
}

} // namespace
