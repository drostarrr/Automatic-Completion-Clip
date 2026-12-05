#include "ObsClient.hpp"

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    using SocketHandle = SOCKET;
    static constexpr SocketHandle BAD_SOCKET = INVALID_SOCKET;
#else
    #include <netdb.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <sys/socket.h>
    #include <sys/time.h>
    #include <sys/types.h>
    #include <unistd.h>
    using SocketHandle = int;
    static constexpr SocketHandle BAD_SOCKET = -1;
#endif

#include <array>
#include <cerrno>
#include <cstring>
#include <random>

namespace obs {

// ---------------------------------------------------------------------------
// SHA-256 + base64 (needed for obs-websocket password authentication)
// ---------------------------------------------------------------------------

namespace {
    constexpr std::array<uint32_t, 64> K = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    };

    inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }
}

std::string sha256Raw(std::string const& input) {
    uint32_t h[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };

    std::string msg = input;
    uint64_t bitLen = static_cast<uint64_t>(input.size()) * 8;
    msg.push_back(static_cast<char>(0x80));
    while (msg.size() % 64 != 56) msg.push_back('\0');
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<char>((bitLen >> (i * 8)) & 0xff));

    for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            auto b = [&](int j) { return static_cast<uint32_t>(static_cast<uint8_t>(msg[chunk + i * 4 + j])); };
            w[i] = (b(0) << 24) | (b(1) << 16) | (b(2) << 8) | b(3);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    std::string out;
    out.reserve(32);
    for (uint32_t v : h) {
        out.push_back(static_cast<char>((v >> 24) & 0xff));
        out.push_back(static_cast<char>((v >> 16) & 0xff));
        out.push_back(static_cast<char>((v >> 8) & 0xff));
        out.push_back(static_cast<char>(v & 0xff));
    }
    return out;
}

std::string base64Encode(std::string const& data) {
    static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    while (i + 2 < data.size()) {
        uint32_t n = (static_cast<uint8_t>(data[i]) << 16) | (static_cast<uint8_t>(data[i + 1]) << 8) | static_cast<uint8_t>(data[i + 2]);
        out += table[(n >> 18) & 63]; out += table[(n >> 12) & 63]; out += table[(n >> 6) & 63]; out += table[n & 63];
        i += 3;
    }
    if (i + 1 == data.size()) {
        uint32_t n = static_cast<uint8_t>(data[i]) << 16;
        out += table[(n >> 18) & 63]; out += table[(n >> 12) & 63]; out += "==";
    }
    else if (i + 2 == data.size()) {
        uint32_t n = (static_cast<uint8_t>(data[i]) << 16) | (static_cast<uint8_t>(data[i + 1]) << 8);
        out += table[(n >> 18) & 63]; out += table[(n >> 12) & 63]; out += table[(n >> 6) & 63]; out += '=';
    }
    return out;
}

std::string makeAuthString(std::string const& password, std::string const& salt, std::string const& challenge) {
    auto secret = base64Encode(sha256Raw(password + salt));
    return base64Encode(sha256Raw(secret + challenge));
}

// ---------------------------------------------------------------------------
// Socket helpers
// ---------------------------------------------------------------------------

namespace {
    SocketHandle sock(intptr_t s) { return static_cast<SocketHandle>(s); }

    std::string lastSocketError() {
#ifdef _WIN32
        return "socket error " + std::to_string(WSAGetLastError());
#else
        return std::strerror(errno);
#endif
    }

    bool sendAll(SocketHandle s, char const* data, size_t len) {
        while (len > 0) {
            auto sent = ::send(s, data, static_cast<int>(len), 0);
            if (sent <= 0) return false;
            data += sent;
            len -= static_cast<size_t>(sent);
        }
        return true;
    }

    std::string randomBytes(size_t n) {
        std::random_device rd;
        std::string out(n, '\0');
        for (auto& c : out) c = static_cast<char>(rd() & 0xff);
        return out;
    }
}

Connection::~Connection() {
    if (m_socket != -1) {
        std::string ignored;
        this->sendFrame(0x8, "", ignored); // polite close frame
    }
    this->closeSocket();
}

void Connection::closeSocket() {
    if (m_socket == -1) return;
#ifdef _WIN32
    ::closesocket(sock(m_socket));
    WSACleanup();
#else
    ::close(sock(m_socket));
#endif
    m_socket = -1;
}

void Connection::setTimeout(std::chrono::milliseconds timeout) {
#ifdef _WIN32
    DWORD ms = static_cast<DWORD>(timeout.count());
    setsockopt(sock(m_socket), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char const*>(&ms), sizeof(ms));
#else
    timeval tv{};
    tv.tv_sec = static_cast<time_t>(timeout.count() / 1000);
    tv.tv_usec = static_cast<suseconds_t>((timeout.count() % 1000) * 1000);
    setsockopt(sock(m_socket), SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
}

bool Connection::fillBuffer(std::string& error) {
    char tmp[4096];
    auto got = ::recv(sock(m_socket), tmp, sizeof(tmp), 0);
    if (got == 0) {
        error = "OBS closed the connection";
        return false;
    }
    if (got < 0) {
        error = "timed out or lost connection to OBS (" + lastSocketError() + ")";
        return false;
    }
    m_buffer.append(tmp, static_cast<size_t>(got));
    return true;
}

bool Connection::recvExact(size_t n, std::string& out, std::string& error) {
    while (m_buffer.size() < n) {
        if (!this->fillBuffer(error)) return false;
    }
    out = m_buffer.substr(0, n);
    m_buffer.erase(0, n);
    return true;
}

bool Connection::sendFrame(uint8_t opcode, std::string const& payload, std::string& error) {
    std::string frame;
    frame.push_back(static_cast<char>(0x80 | opcode)); // FIN + opcode
    size_t len = payload.size();
    if (len < 126) {
        frame.push_back(static_cast<char>(0x80 | len)); // client frames must be masked
    }
    else if (len <= 0xffff) {
        frame.push_back(static_cast<char>(0x80 | 126));
        frame.push_back(static_cast<char>((len >> 8) & 0xff));
        frame.push_back(static_cast<char>(len & 0xff));
    }
    else {
        frame.push_back(static_cast<char>(0x80 | 127));
        for (int i = 7; i >= 0; --i) frame.push_back(static_cast<char>((static_cast<uint64_t>(len) >> (i * 8)) & 0xff));
    }
    auto mask = randomBytes(4);
    frame += mask;
    for (size_t i = 0; i < len; ++i) {
        frame.push_back(static_cast<char>(payload[i] ^ mask[i % 4]));
    }
    if (!sendAll(sock(m_socket), frame.data(), frame.size())) {
        error = "failed to send to OBS (" + lastSocketError() + ")";
        return false;
    }
    return true;
}

bool Connection::sendText(std::string const& text, std::string& error) {
    return this->sendFrame(0x1, text, error);
}

bool Connection::readMessage(std::string& out, std::string& error) {
    out.clear();
    while (true) {
        std::string header;
        if (!this->recvExact(2, header, error)) return false;
        bool fin = (static_cast<uint8_t>(header[0]) & 0x80) != 0;
        uint8_t opcode = static_cast<uint8_t>(header[0]) & 0x0f;
        bool masked = (static_cast<uint8_t>(header[1]) & 0x80) != 0;
        uint64_t len = static_cast<uint8_t>(header[1]) & 0x7f;

        std::string ext;
        if (len == 126) {
            if (!this->recvExact(2, ext, error)) return false;
            len = (static_cast<uint64_t>(static_cast<uint8_t>(ext[0])) << 8) | static_cast<uint8_t>(ext[1]);
        }
        else if (len == 127) {
            if (!this->recvExact(8, ext, error)) return false;
            len = 0;
            for (int i = 0; i < 8; ++i) len = (len << 8) | static_cast<uint8_t>(ext[i]);
        }
        if (len > 64ull * 1024 * 1024) {
            error = "OBS sent an unexpectedly large message";
            return false;
        }

        std::string mask;
        if (masked && !this->recvExact(4, mask, error)) return false;

        std::string payload;
        if (!this->recvExact(static_cast<size_t>(len), payload, error)) return false;
        if (masked) {
            for (size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(payload[i] ^ mask[i % 4]);
        }

        switch (opcode) {
            case 0x0: // continuation
            case 0x1: // text
            case 0x2: // binary
                out += payload;
                if (fin) return true;
                break;
            case 0x8: // close
                error = "OBS closed the connection";
                if (payload.size() > 2) error += ": " + payload.substr(2);
                return false;
            case 0x9: // ping -> pong
                if (!this->sendFrame(0xA, payload, error)) return false;
                break;
            default: // pong or unknown control frame: ignore
                break;
        }
    }
}

std::unique_ptr<Connection> Connection::open(Config const& config, uint32_t eventSubscriptions, std::string& error) {
    std::unique_ptr<Connection> conn(new Connection());

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        error = "could not initialise networking";
        return nullptr;
    }
#endif

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    auto portStr = std::to_string(config.port);
    if (getaddrinfo(config.host.c_str(), portStr.c_str(), &hints, &result) != 0 || !result) {
#ifdef _WIN32
        WSACleanup();
#endif
        error = "could not resolve OBS host '" + config.host + "'";
        return nullptr;
    }

    SocketHandle s = BAD_SOCKET;
    for (auto p = result; p; p = p->ai_next) {
        s = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (s == BAD_SOCKET) continue;
        if (::connect(s, p->ai_addr, static_cast<int>(p->ai_addrlen)) == 0) break;
#ifdef _WIN32
        ::closesocket(s);
#else
        ::close(s);
#endif
        s = BAD_SOCKET;
    }
    freeaddrinfo(result);

    if (s == BAD_SOCKET) {
#ifdef _WIN32
        WSACleanup();
#endif
        error = "couldn't connect to OBS at " + config.host + ":" + portStr +
            " - is OBS open with the WebSocket server enabled?";
        return nullptr;
    }
    conn->m_socket = static_cast<intptr_t>(s);
    conn->setTimeout(std::chrono::seconds(5));

    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char const*>(&one), sizeof(one));

    // --- HTTP upgrade handshake ---
    auto key = base64Encode(randomBytes(16));
    std::string req =
        "GET / HTTP/1.1\r\n"
        "Host: " + config.host + ":" + portStr + "\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: " + key + "\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Protocol: obswebsocket.json\r\n"
        "\r\n";
    if (!sendAll(s, req.data(), req.size())) {
        error = "failed to talk to OBS";
        return nullptr;
    }
    size_t headerEnd;
    while ((headerEnd = conn->m_buffer.find("\r\n\r\n")) == std::string::npos) {
        if (conn->m_buffer.size() > 16384) {
            error = "OBS sent an invalid handshake response";
            return nullptr;
        }
        if (!conn->fillBuffer(error)) return nullptr;
    }
    auto statusLine = conn->m_buffer.substr(0, conn->m_buffer.find("\r\n"));
    if (statusLine.find(" 101") == std::string::npos) {
        error = "OBS refused the WebSocket connection (" + statusLine + ")";
        return nullptr;
    }
    conn->m_buffer.erase(0, headerEnd + 4); // keep any bytes after the headers

    // --- obs-websocket Hello (op 0) ---
    std::string msg;
    if (!conn->readMessage(msg, error)) return nullptr;
    auto helloRes = matjson::Value::parse(msg);
    if (!helloRes) {
        error = "OBS sent invalid JSON";
        return nullptr;
    }
    auto hello = helloRes.unwrap();
    if (hello["op"].asInt().unwrapOr(-1) != 0) {
        error = "unexpected first message from OBS";
        return nullptr;
    }

    auto identifyData = matjson::makeObject({
        {"rpcVersion", 1},
        {"eventSubscriptions", static_cast<int64_t>(eventSubscriptions)},
    });
    auto& helloData = hello["d"];
    if (helloData.contains("authentication")) {
        auto challenge = helloData["authentication"]["challenge"].asString().unwrapOr("");
        auto salt = helloData["authentication"]["salt"].asString().unwrapOr("");
        if (config.password.empty()) {
            error = "OBS needs a WebSocket password - copy it from OBS (Tools > WebSocket Server Settings > Show Connect Info) into this mod's settings";
            return nullptr;
        }
        identifyData["authentication"] = makeAuthString(config.password, salt, challenge);
    }

    // --- Identify (op 1) ---
    auto identify = matjson::makeObject({{"op", 1}, {"d", identifyData}});
    if (!conn->sendText(identify.dump(matjson::NO_INDENTATION), error)) return nullptr;

    // --- Identified (op 2) ---
    if (!conn->readMessage(msg, error)) {
        if (error.find("4009") != std::string::npos || error.find("uthentication") != std::string::npos) {
            error = "OBS rejected the WebSocket password - check it in this mod's settings";
        }
        return nullptr;
    }
    auto identified = matjson::Value::parse(msg);
    if (!identified || identified.unwrap()["op"].asInt().unwrapOr(-1) != 2) {
        error = "OBS did not accept the connection";
        return nullptr;
    }

    return conn;
}

bool Connection::request(std::string const& type, matjson::Value const& data, Response& out, std::string& error) {
    auto id = std::to_string(m_nextRequestId++);
    auto d = matjson::makeObject({{"requestType", type}, {"requestId", id}});
    if (data.isObject() && data.size() > 0) d["requestData"] = data;
    auto msg = matjson::makeObject({{"op", 6}, {"d", d}});
    if (!this->sendText(msg.dump(matjson::NO_INDENTATION), error)) return false;

    this->setTimeout(std::chrono::seconds(10));
    while (true) {
        std::string text;
        if (!this->readMessage(text, error)) return false;
        auto parsed = matjson::Value::parse(text);
        if (!parsed) continue;
        auto value = parsed.unwrap();
        auto op = value["op"].asInt().unwrapOr(-1);
        if (op == 5) { // event that arrived while waiting
            m_pendingEvents.push_back(value["d"]);
            continue;
        }
        if (op != 7) continue;
        auto& rd = value["d"];
        if (rd["requestId"].asString().unwrapOr("") != id) continue;
        auto& status = rd["requestStatus"];
        out.ok = status["result"].asBool().unwrapOr(false);
        out.code = static_cast<int>(status["code"].asInt().unwrapOr(0));
        out.comment = status["comment"].asString().unwrapOr("");
        out.data = rd.contains("responseData") ? rd["responseData"] : matjson::Value(nullptr);
        return true;
    }
}

bool Connection::waitForEvent(std::string const& type, std::chrono::milliseconds timeout, matjson::Value& eventData, std::string& error) {
    for (auto it = m_pendingEvents.begin(); it != m_pendingEvents.end(); ++it) {
        if ((*it)["eventType"].asString().unwrapOr("") == type) {
            eventData = (*it)["eventData"];
            m_pendingEvents.erase(it);
            return true;
        }
    }

    auto deadline = std::chrono::steady_clock::now() + timeout;
    while (true) {
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining.count() <= 0) {
            error = "timed out waiting for OBS (" + type + ")";
            return false;
        }
        this->setTimeout(remaining);
        std::string text;
        if (!this->readMessage(text, error)) return false;
        auto parsed = matjson::Value::parse(text);
        if (!parsed) continue;
        auto value = parsed.unwrap();
        if (value["op"].asInt().unwrapOr(-1) != 5) continue;
        if (value["d"]["eventType"].asString().unwrapOr("") == type) {
            eventData = value["d"]["eventData"];
            return true;
        }
    }
}

} // namespace obs
