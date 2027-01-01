#include <chrono>
#include <cstdint>
#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "data.h"
#include "eventqueue.h"
#include "gempyre_bitmap.h"
#include "gempyre_utils.h"
#include "broadcaster.h"
#include "timequeue.h"

using namespace std::chrono_literals;

namespace {

struct FakeSocket {
    enum class SendStatus {
        SUCCESS,
        BACKPRESSURE,
        FAILURE
    };
};

struct FakeLoop {
    void defer(std::function<void()>&& callback) {
        callbacks.emplace_back(std::move(callback));
    }

    void clear() {
        callbacks.clear();
    }

    void run() {
        for(size_t index = 0; index < callbacks.size(); ++index) {
            callbacks[index]();
        }
        callbacks.clear();
    }

    std::vector<std::function<void()>> callbacks;
};

struct FakeServer {
    static inline std::vector<FakeSocket*> textSockets;
    static inline std::vector<FakeSocket*> binarySockets;
    static inline bool backpressure = false;
    static inline FakeSocket::SendStatus binaryStatus = FakeSocket::SendStatus::SUCCESS;

    static bool has_backpressure(FakeSocket*, size_t) {
        return backpressure;
    }

    static FakeSocket::SendStatus send_text(FakeSocket* socket, std::string_view) {
        textSockets.push_back(socket);
        return FakeSocket::SendStatus::SUCCESS;
    }

    static FakeSocket::SendStatus send_bin(FakeSocket* socket, std::string_view) {
        binarySockets.push_back(socket);
        return binaryStatus;
    }

    static void reset() {
        textSockets.clear();
        binarySockets.clear();
        backpressure = false;
        binaryStatus = FakeSocket::SendStatus::SUCCESS;
    }
};

using FakeBroadcaster = Gempyre::Broadcaster<FakeSocket, FakeLoop, FakeServer>;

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

TEST(ExtendedBroadcaster, DrainsTextQueueOnce) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&socket);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Ui);

    ASSERT_TRUE(broadcaster.send_text(Gempyre::TargetSocket::Ui, "hello"));
    loop.run();
    EXPECT_EQ(FakeServer::textSockets, std::vector<FakeSocket*>{&socket});

    broadcaster.drain(&socket);
    EXPECT_EQ(FakeServer::textSockets, std::vector<FakeSocket*>{&socket});
}

TEST(ExtendedBroadcaster, DrainsBinaryQueueOnce) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&socket);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Ui);
    const std::vector<Gempyre::dataT> header{1, 2, 3, 4, 5};
    auto data = std::make_shared<Gempyre::Data>(2, 7, "test", header);

    ASSERT_TRUE(broadcaster.send_bin(std::move(data), false));
    loop.run();
    EXPECT_EQ(FakeServer::binarySockets, std::vector<FakeSocket*>{&socket});

    broadcaster.drain(&socket);
    EXPECT_EQ(FakeServer::binarySockets, std::vector<FakeSocket*>{&socket});
}

TEST(ExtendedBroadcaster, DrainingOneSocketAdvancesPastOtherSockets) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket first;
    FakeSocket second;
    FakeSocket third;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&first);
    broadcaster.append(&second);
    broadcaster.append(&third);
    broadcaster.setType(&first, Gempyre::TargetSocket::Ui);
    broadcaster.setType(&second, Gempyre::TargetSocket::Ui);
    broadcaster.setType(&third, Gempyre::TargetSocket::Ui);

    ASSERT_TRUE(broadcaster.send_text(Gempyre::TargetSocket::All, "hello"));
    loop.clear();
    broadcaster.drain(&first);
    broadcaster.drain(&second);
    broadcaster.drain(&third);

    EXPECT_EQ(FakeServer::textSockets.size(), 3U);
}

TEST(ExtendedBroadcaster, SendsBinaryDataToMultipleUiSockets) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket first;
    FakeSocket second;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&first);
    broadcaster.append(&second);
    broadcaster.setType(&first, Gempyre::TargetSocket::Ui);
    broadcaster.setType(&second, Gempyre::TargetSocket::Ui);
    const std::vector<Gempyre::dataT> header{1, 2, 3, 4, 5};
    auto data = std::make_shared<Gempyre::Data>(2, 7, "test", header);

    ASSERT_TRUE(broadcaster.send_bin(std::move(data), false));
    loop.run();

    EXPECT_EQ(FakeServer::binarySockets.size(), 2U);
    EXPECT_NE(std::find(FakeServer::binarySockets.begin(), FakeServer::binarySockets.end(), &first),
              FakeServer::binarySockets.end());
    EXPECT_NE(std::find(FakeServer::binarySockets.begin(), FakeServer::binarySockets.end(), &second),
              FakeServer::binarySockets.end());
}

TEST(ExtendedBroadcaster, RemovesInterleavedDuplicateTextFrames) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket first;
    FakeSocket second;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&first);
    broadcaster.append(&second);
    broadcaster.setType(&first, Gempyre::TargetSocket::Ui);
    broadcaster.setType(&second, Gempyre::TargetSocket::Ui);
    FakeServer::backpressure = true;

    ASSERT_TRUE(broadcaster.send_text(Gempyre::TargetSocket::All, "hello"));
    ASSERT_TRUE(broadcaster.send_text(Gempyre::TargetSocket::All, "hello"));
    loop.run();

    FakeServer::backpressure = false;
    broadcaster.drain(&first);
    broadcaster.drain(&second);

    EXPECT_EQ(FakeServer::textSockets.size(), 2U);
}

TEST(ExtendedBroadcaster, ReportsWhenNoSocketMatches) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&socket);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Extension);

    EXPECT_TRUE(broadcaster.send_text(Gempyre::TargetSocket::Ui, "hello"));
    loop.run();
    EXPECT_TRUE(FakeServer::textSockets.empty());
}

TEST(ExtendedBroadcaster, RegistersSocketWhenTypeArrivesBeforeAppend) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Ui);

    ASSERT_TRUE(broadcaster.send_text(Gempyre::TargetSocket::Ui, "hello"));
    loop.run();

    EXPECT_EQ(FakeServer::textSockets, std::vector<FakeSocket*>{&socket});
}

TEST(ExtendedBroadcaster, DropsMultipleBackpressuredBinaryFrames) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&socket);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Ui);
    const std::vector<Gempyre::dataT> header{1, 2, 3, 4, 5};

    auto first = std::make_shared<Gempyre::Data>(2, 7, "test", header);
    auto second = std::make_shared<Gempyre::Data>(2, 7, "test", header);
    ASSERT_TRUE(broadcaster.send_bin(std::move(first), true));
    ASSERT_TRUE(broadcaster.send_bin(std::move(second), true));
    loop.clear();

    FakeServer::backpressure = true;
    broadcaster.drain(&socket);
    broadcaster.drain(&socket);
    EXPECT_TRUE(FakeServer::binarySockets.empty());
}

TEST(ExtendedBroadcaster, RequestsResendForFailedNonDroppableFrame) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    unsigned resendCount = 0;
    FakeBroadcaster broadcaster([&](FakeSocket* failedSocket, FakeSocket::SendStatus status) {
        EXPECT_EQ(failedSocket, &socket);
        EXPECT_EQ(status, FakeSocket::SendStatus::FAILURE);
        ++resendCount;
    });
    broadcaster.set_loop(&loop);
    broadcaster.append(&socket);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Ui);
    const std::vector<Gempyre::dataT> header{1, 2, 3, 4, 5};
    auto data = std::make_shared<Gempyre::Data>(2, 7, "test", header);

    ASSERT_TRUE(broadcaster.send_bin(std::move(data), false));
    loop.clear();
    FakeServer::binaryStatus = FakeSocket::SendStatus::FAILURE;
    broadcaster.drain(&socket);

    EXPECT_EQ(resendCount, 1U);
    EXPECT_EQ(FakeServer::binarySockets, std::vector<FakeSocket*>{&socket});
}

TEST(ExtendedBroadcaster, FlushSchedulesPendingBinaryData) {
    FakeServer::reset();
    FakeLoop loop;
    FakeSocket socket;
    FakeBroadcaster broadcaster([](FakeSocket*, FakeSocket::SendStatus) {});
    broadcaster.set_loop(&loop);
    broadcaster.append(&socket);
    broadcaster.setType(&socket, Gempyre::TargetSocket::Ui);
    const std::vector<Gempyre::dataT> header{1, 2, 3, 4, 5};
    auto data = std::make_shared<Gempyre::Data>(2, 7, "test", header);

    ASSERT_TRUE(broadcaster.send_bin(std::move(data), false));
    loop.clear();
    broadcaster.flush();
    EXPECT_EQ(loop.callbacks.size(), 1U);
}

TEST(ExtendedEventQueue, PreservesInsertionOrder) {
    Gempyre::EventQueue<std::string> queue;
    EXPECT_FALSE(queue.try_take().has_value());
    queue.push(std::string{"first"});
    queue.push(std::string{"second"});
    queue.push(std::string{"third"});

    ASSERT_EQ(queue.size(), 3U);
    EXPECT_EQ(queue.take(), "first");
    EXPECT_EQ(queue.take(), "second");
    EXPECT_EQ(queue.take(), "third");
    EXPECT_TRUE(queue.empty());
}

TEST(ExtendedEventQueue, TakesMappedEventsAtomically) {
    Gempyre::EventMap<std::string, std::string> queue;

    EXPECT_FALSE(queue.try_take("missing").has_value());
    queue.push("key", "value");

    ASSERT_TRUE(queue.try_take("key").has_value());
    EXPECT_FALSE(queue.try_take("key").has_value());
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

TEST(ExtendedBitmap, DrawRectClipsNegativeOrigin) {
    Gempyre::Bitmap bitmap(4, 4, Gempyre::Color::Black);

    bitmap.draw_rect({-2, -1, 4, 3}, Gempyre::Color::Red);

    for(int y = 0; y < bitmap.height(); ++y) {
        for(int x = 0; x < bitmap.width(); ++x) {
            const auto expected = (x < 2 && y < 2) ? Gempyre::Color::Red : Gempyre::Color::Black;
            EXPECT_EQ(bitmap.pixel(x, y), expected) << "x=" << x << " y=" << y;
        }
    }
}

TEST(ExtendedBitmap, ClipOutsideBitmapReturnsEmpty) {
    Gempyre::Bitmap bitmap(4, 4, Gempyre::Color::Black);

    const auto clipped = bitmap.clip({8, 1, 2, 2});

    EXPECT_TRUE(clipped.empty());
}

} // namespace
