/*
 * Copyright (C) 2026 Emeric Poupon
 *
 * This file is part of LMS.
 *
 * LMS is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LMS is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with LMS.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <algorithm>
#include <optional>
#include <span>
#include <thread>

#include <gtest/gtest.h>

#include <boost/asio/error.hpp>
#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/error.hpp>

#include "http/IWtHttpClient.hpp"
#include "http/SendQueue.hpp"

namespace lms::core::http::tests
{
    namespace
    {
        class StubWtHttpClient : public IWtHttpClient
        {
        public:
            struct Call
            {
                enum class Type
                {
                    Get,
                    Post
                };
                Type type;
                std::string url;
                std::vector<Wt::Http::Message::Header> headers;
            };

            void setFollowRedirect(bool) override {}
            void setTimeout(std::chrono::steady_clock::duration) override {}
            void setMaximumResponseSize(std::size_t) override {}

            bool get(const std::string& url, const std::vector<Wt::Http::Message::Header>& headers) override
            {
                _calls.push_back(Call{ .type = Call::Type::Get, .url = url, .headers = headers });
                return true;
            }

            bool post(const std::string& url, const Wt::Http::Message& message) override
            {
                _calls.push_back(Call{ .type = Call::Type::Post, .url = url, .headers = message.headers() });
                return true;
            }

            void abort() override
            {
                // contract: the abort completes asynchronously by emitting done() with operation_aborted
                _done.emit(boost::asio::error::operation_aborted, Wt::Http::Message{});
            }

            Wt::Signal<std::string>& bodyDataReceived() override { return _bodyDataReceived; }
            Wt::Signal<Wt::AsioWrapper::error_code, Wt::Http::Message>& done() override { return _done; }

            void simulateBodyData(const std::string& data) { _bodyDataReceived.emit(data); }
            void simulateDone(Wt::AsioWrapper::error_code ec, const Wt::Http::Message& msg) { _done.emit(ec, msg); }

            std::span<const Call> getCalls() const { return _calls; }

        private:
            Wt::Signal<std::string> _bodyDataReceived;
            Wt::Signal<Wt::AsioWrapper::error_code, Wt::Http::Message> _done;
            std::vector<Call> _calls;
        };

        std::unique_ptr<ClientRequest> makeGetRequest(std::string relativeUrl, bool& successCalled, bool& failureCalled, std::optional<int>* failureHttpStatus = nullptr)
        {
            ClientGETRequestParameters params;
            params.relativeUrl = std::move(relativeUrl);
            params.onSuccessFunc = [&successCalled](const Wt::Http::Message&) { successCalled = true; };
            params.onFailureFunc = [&failureCalled, failureHttpStatus](std::optional<int> httpStatus) {
                failureCalled = true;
                if (failureHttpStatus)
                    *failureHttpStatus = httpStatus;
            };
            return std::make_unique<ClientRequest>(std::move(params));
        }
    } // namespace

    class SendQueueTest : public ::testing::Test
    {
    protected:
        static constexpr RateLimitPolicy noWaitRateLimitPolicy{
            .defaultWaitDuration{ std::chrono::seconds{ 0 } },
            .minWaitDuration{ std::chrono::seconds{ 0 } },
            .maxWaitDuration{ std::chrono::seconds{ 0 } },
        };

        explicit SendQueueTest(const RateLimitPolicy& rateLimitPolicy = noWaitRateLimitPolicy)
        {
            auto httpClient{ std::make_unique<StubWtHttpClient>() };
            _httpClient = httpClient.get();
            _queue = std::make_unique<SendQueue>(_ioContext, "http://example.com", std::move(httpClient), rateLimitPolicy);
        }

        ~SendQueueTest() override
        {
            auto workGuard{ boost::asio::make_work_guard(_ioContext) };
            std::thread runner{ [this] {
                _ioContext.restart();
                _ioContext.run();
            } };
            _queue.reset();
            workGuard.reset();
            runner.join();
        }

        SendQueueTest(const SendQueueTest&) = delete;
        SendQueueTest& operator=(const SendQueueTest&) = delete;

        void pump()
        {
            _ioContext.restart();
            _ioContext.run();
        }

        boost::asio::io_context _ioContext;
        StubWtHttpClient* _httpClient{};
        std::unique_ptr<SendQueue> _queue;
    };

    // the queue stays paused for the whole test once the server limits the rate
    class SendQueuePausedTest : public SendQueueTest
    {
    protected:
        static constexpr RateLimitPolicy oneHourRateLimitPolicy{
            .defaultWaitDuration{ std::chrono::hours{ 1 } },
            .minWaitDuration{ std::chrono::hours{ 1 } },
            .maxWaitDuration{ std::chrono::hours{ 1 } },
        };

        SendQueuePausedTest()
            : SendQueueTest{ oneHourRateLimitPolicy } {}

        // runs what is ready only: running until there is no work left would wait for the end of the pause
        void pump()
        {
            _ioContext.restart();
            _ioContext.poll();
        }
    };

    TEST_F(SendQueueTest, CleanSuccess)
    {
        bool successCalled{};
        bool failureCalled{};
        _queue->sendRequest(makeGetRequest("/ok", successCalled, failureCalled));
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 1u);

        Wt::Http::Message msg;
        msg.setStatus(200);
        _httpClient->simulateDone({}, msg);
        pump();

        EXPECT_TRUE(successCalled);
        EXPECT_FALSE(failureCalled);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueueTest, UserAgentAddedToRequests)
    {
        ClientGETRequestParameters getParams;
        getParams.relativeUrl = "/get";
        getParams.headers.emplace_back("Authorization", "Token foo");
        _queue->sendRequest(std::make_unique<ClientRequest>(std::move(getParams)));
        pump();

        ClientPOSTRequestParameters postParams;
        postParams.relativeUrl = "/post";
        _queue->sendRequest(std::make_unique<ClientRequest>(std::move(postParams)));
        Wt::Http::Message okMsg;
        okMsg.setStatus(200);
        _httpClient->simulateDone({}, okMsg);
        pump();

        ASSERT_EQ(_httpClient->getCalls().size(), 2u);
        for (const StubWtHttpClient::Call& call : _httpClient->getCalls())
        {
            const auto userAgent{ std::ranges::find(call.headers, "User-Agent", &Wt::Http::Message::Header::name) };
            ASSERT_NE(userAgent, call.headers.end()) << call.url;
            EXPECT_TRUE(userAgent->value().starts_with("LMS/")) << userAgent->value();
        }

        const std::vector<Wt::Http::Message::Header>& getHeaders{ _httpClient->getCalls()[0].headers };
        EXPECT_NE(std::ranges::find(getHeaders, "Authorization", &Wt::Http::Message::Header::name), getHeaders.end());
    }

    TEST_F(SendQueueTest, StreamTruncatedButVerifiedComplete)
    {
        bool successCalled{};
        bool failureCalled{};
        _queue->sendRequest(makeGetRequest("/ok", successCalled, failureCalled));
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 1u);

        _httpClient->simulateBodyData("0123456789"); // 10 bytes
        pump();

        Wt::Http::Message msg;
        msg.setStatus(200);
        msg.setHeader("Content-Length", "10");
        _httpClient->simulateDone(boost::asio::ssl::error::stream_truncated, msg);
        pump();

        EXPECT_TRUE(successCalled);
        EXPECT_FALSE(failureCalled);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueueTest, StreamTruncatedNon200StatusFails)
    {
        bool successCalled{};
        bool failureCalled{};
        std::optional<int> failureHttpStatus;
        _queue->sendRequest(makeGetRequest("/ok", successCalled, failureCalled, &failureHttpStatus));
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 1u);

        Wt::Http::Message msg;
        msg.setStatus(302);
        msg.setHeader("Content-Length", "0");
        _httpClient->simulateDone(boost::asio::ssl::error::stream_truncated, msg);
        pump();

        EXPECT_FALSE(successCalled);
        EXPECT_TRUE(failureCalled);
        EXPECT_EQ(failureHttpStatus, 302);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueueTest, StreamTruncatedIncompleteFails)
    {
        bool successCalled{};
        bool failureCalled{};
        _queue->sendRequest(makeGetRequest("/ok", successCalled, failureCalled));
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 1u);

        _httpClient->simulateBodyData("0123"); // only 4 of the promised 10 bytes arrived
        pump();

        Wt::Http::Message truncatedMsg;
        truncatedMsg.setStatus(200);
        truncatedMsg.setHeader("Content-Length", "10");
        _httpClient->simulateDone(boost::asio::ssl::error::stream_truncated, truncatedMsg);
        pump();

        EXPECT_FALSE(successCalled);
        EXPECT_TRUE(failureCalled);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueueTest, StreamTruncatedWithNoContentLengthFails)
    {
        bool successCalled{};
        bool failureCalled{};
        _queue->sendRequest(makeGetRequest("/ok", successCalled, failureCalled));
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 1u);

        Wt::Http::Message msg;
        msg.setStatus(200); // no Content-Length header at all: can't verify completeness
        _httpClient->simulateDone(boost::asio::ssl::error::stream_truncated, msg);
        pump();

        EXPECT_FALSE(successCalled);
        EXPECT_TRUE(failureCalled);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueueTest, NetworkErrorFailsAtOnceAndSendsNext)
    {
        bool firstSuccessCalled{};
        bool firstFailureCalled{};
        std::optional<int> firstFailureHttpStatus{ 0 };
        _queue->sendRequest(makeGetRequest("/first", firstSuccessCalled, firstFailureCalled, &firstFailureHttpStatus));
        bool secondSuccessCalled{};
        bool secondFailureCalled{};
        _queue->sendRequest(makeGetRequest("/second", secondSuccessCalled, secondFailureCalled));
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 1u);

        _httpClient->simulateDone(boost::asio::error::connection_reset, Wt::Http::Message{});
        pump();

        EXPECT_FALSE(firstSuccessCalled);
        EXPECT_TRUE(firstFailureCalled);
        EXPECT_EQ(firstFailureHttpStatus, std::nullopt); // no HTTP response
        ASSERT_EQ(_httpClient->getCalls().size(), 2u);
        EXPECT_EQ(_httpClient->getCalls()[1].url, "http://example.com/second");
    }

    TEST_F(SendQueueTest, RateLimitedRequestSentAgain)
    {
        bool successCalled{};
        std::size_t attemptStartedCount{};
        std::string streamedBody;

        ClientGETRequestParameters params;
        params.relativeUrl = "/ok";
        params.onSuccessFunc = [&](const Wt::Http::Message&) { successCalled = true; };
        params.onAttemptStarted = [&] {
            ++attemptStartedCount;
            streamedBody.clear();
        };
        params.onChunkReceived = [&](std::span<const std::byte> chunk) {
            streamedBody.append(reinterpret_cast<const char*>(chunk.data()), chunk.size());
            return ClientRequestParameters::ChunckReceivedResult::Continue;
        };
        _queue->sendRequest(std::make_unique<ClientRequest>(std::move(params)));
        pump();

        _httpClient->simulateBodyData("slow down");
        pump();

        Wt::Http::Message rateLimitedMsg;
        rateLimitedMsg.setStatus(429);
        _httpClient->simulateDone({}, rateLimitedMsg);
        pump();
        ASSERT_EQ(_httpClient->getCalls().size(), 2u);

        _httpClient->simulateBodyData("0123456789");
        pump();

        Wt::Http::Message okMsg;
        okMsg.setStatus(200);
        _httpClient->simulateDone({}, okMsg);
        pump();

        EXPECT_TRUE(successCalled);
        EXPECT_EQ(attemptStartedCount, 2u);
        EXPECT_EQ(streamedBody, "0123456789");
    }

    TEST_F(SendQueueTest, DropIfRateLimitedNotSentAgainAfter429)
    {
        std::optional<int> failureHttpStatus;
        ClientGETRequestParameters params;
        params.relativeUrl = "/now";
        params.dropIfRateLimited = true;
        params.onFailureFunc = [&](std::optional<int> httpStatus) { failureHttpStatus = httpStatus; };
        _queue->sendRequest(std::make_unique<ClientRequest>(std::move(params)));
        pump();

        Wt::Http::Message rateLimitedMsg;
        rateLimitedMsg.setStatus(429);
        _httpClient->simulateDone({}, rateLimitedMsg);
        pump();

        EXPECT_EQ(failureHttpStatus, 429);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueuePausedTest, DropIfRateLimitedNotQueuedWhilePaused)
    {
        bool successCalled{};
        bool failureCalled{};
        _queue->sendRequest(makeGetRequest("/first", successCalled, failureCalled));
        pump();

        Wt::Http::Message rateLimitedMsg;
        rateLimitedMsg.setStatus(429);
        _httpClient->simulateDone({}, rateLimitedMsg);
        pump();

        std::optional<int> failureHttpStatus;
        ClientGETRequestParameters params;
        params.relativeUrl = "/now";
        params.dropIfRateLimited = true;
        params.onFailureFunc = [&](std::optional<int> httpStatus) { failureHttpStatus = httpStatus; };
        _queue->sendRequest(std::make_unique<ClientRequest>(std::move(params)));
        pump();

        EXPECT_EQ(failureHttpStatus, 429);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }

    TEST_F(SendQueuePausedTest, DropIfRateLimitedDroppedWhenPauseStarts)
    {
        bool successCalled{};
        bool failureCalled{};
        _queue->sendRequest(makeGetRequest("/first", successCalled, failureCalled));
        pump();

        std::optional<int> failureHttpStatus;
        ClientGETRequestParameters params;
        params.relativeUrl = "/now";
        params.dropIfRateLimited = true;
        params.onFailureFunc = [&](std::optional<int> httpStatus) { failureHttpStatus = httpStatus; };
        _queue->sendRequest(std::make_unique<ClientRequest>(std::move(params)));
        pump();
        ASSERT_FALSE(failureHttpStatus); // waits behind the request being sent

        Wt::Http::Message rateLimitedMsg;
        rateLimitedMsg.setStatus(429);
        _httpClient->simulateDone({}, rateLimitedMsg);
        pump();

        EXPECT_EQ(failureHttpStatus, 429);
        EXPECT_EQ(_httpClient->getCalls().size(), 1u);
    }
} // namespace lms::core::http::tests
