#pragma once

// A tiny, dependency-free (apart from matjson) client for obs-websocket v5.
// Deliberately does NOT include any Geode headers so that it can include
// platform socket headers without clashing with Geode's Windows includes.

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <matjson.hpp>

namespace obs {

    struct Config {
        std::string host = "127.0.0.1";
        int port = 4455;
        std::string password;
    };

    // Event subscription bits from the obs-websocket protocol
    enum EventSubscription : uint32_t {
        None = 0,
        Outputs = 1u << 6,
    };

    struct Response {
        bool ok = false;          // requestStatus.result
        int code = 0;             // requestStatus.code (100 = success, 500 = output already running, ...)
        std::string comment;      // requestStatus.comment (error text from OBS)
        matjson::Value data;      // responseData (may be null)
    };

    class Connection {
    public:
        // Connects, performs the WebSocket handshake and the obs-websocket
        // Hello/Identify exchange. On failure returns nullptr and fills `error`.
        static std::unique_ptr<Connection> open(Config const& config, uint32_t eventSubscriptions, std::string& error);

        ~Connection();
        Connection(Connection const&) = delete;
        Connection& operator=(Connection const&) = delete;

        // Sends a request and waits for its response. Returns false on a
        // network/protocol failure (with `error` set). An OBS-side failure
        // still returns true; check `out.ok` / `out.code`.
        bool request(std::string const& type, matjson::Value const& data, Response& out, std::string& error);

        // Waits for an event of the given type. Returns false on timeout or
        // network failure.
        bool waitForEvent(std::string const& type, std::chrono::milliseconds timeout, matjson::Value& eventData, std::string& error);

    private:
        Connection() = default;

        bool sendText(std::string const& text, std::string& error);
        bool sendFrame(uint8_t opcode, std::string const& payload, std::string& error);
        // Reads the next complete text message. Handles ping/pong/close.
        bool readMessage(std::string& out, std::string& error);
        bool recvExact(size_t n, std::string& out, std::string& error);
        bool fillBuffer(std::string& error);
        void setTimeout(std::chrono::milliseconds timeout);
        void closeSocket();

        intptr_t m_socket = -1;
        std::string m_buffer; // bytes received but not consumed yet
        std::vector<matjson::Value> m_pendingEvents;
        uint64_t m_nextRequestId = 1;
    };

    // Exposed for testing
    std::string sha256Raw(std::string const& data);
    std::string base64Encode(std::string const& data);
    std::string makeAuthString(std::string const& password, std::string const& salt, std::string const& challenge);
}
