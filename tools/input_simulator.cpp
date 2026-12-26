// SYNWAVE-FIRMWARE - the SIMULATED input module on a PC: the same core a module will carry, with invented signal, flash
// and keys.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
//   input_simulator                          a whole story without a network: pair, stream, update, confirm
//   input_simulator --listen PORT [options]  its page and requests on 127.0.0.1 (Linux), plain HTTP
//
//   --montage mpx|aes3|audio   what the board is (mpx)
//   --demo DIR                 writes DIR/update.swfw, a signed image to try from the page
//   --send                     sends the RTP packets over UDP to the destination that was set
//   --web DIR                  where the files of the page are
//
// The button and the signal of a real module are the requests POST /sim/button (a short press), POST /sim/erase (held
// 10 s), POST /sim/signal_off and POST /sim/signal_on, which only this program has.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "input_api.hpp"
#include "sim_platform.hpp"
#include "sim_update.hpp"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <chrono>
#endif

using namespace synwave::firmware;

namespace {

constexpr std::uint32_t kZoneBytes = 64 * 1024;

struct SimRandom : InputPlatform {
    void random(std::uint8_t* out, std::size_t length) override {
        for (std::size_t i = 0; i < length; ++i) out[i] = static_cast<std::uint8_t>(device());
    }
    std::random_device device;
};

std::string list_of(std::uint32_t number, const SimKey& root, const SimKey& publication) {
    std::vector<std::uint8_t> list(kListHeaderBytes + kListEntryBytes + kListSignatureBytes, 0);
    std::memcpy(list.data(), "SWPK", 4);
    store_le(list.data() + 4, 2, 1);
    list[6] = 1;
    store_le(list.data() + 8, 4, number);
    list[kListHeaderBytes] = 1;
    std::memcpy(list.data() + kListHeaderBytes + 4, publication.open, 32);
    const std::size_t body = list.size() - kListSignatureBytes;
    root.sign(list.data(), body, list.data() + body);
    return std::string(list.begin(), list.end());
}

SimImage image_spec(std::uint16_t counter) {
    SimImage spec;
    spec.family = Family::kInput;
    spec.minor = static_cast<std::uint8_t>(counter);
    spec.security_counter = counter;
    return spec;
}

struct Module {
    SimKey root;
    SimKey publication;
    SimStore blobs;
    SimRecords records;
    SimFlash flash{nullptr, kZoneBytes};
    SimRandom random;
    BootLoader loader{flash, records, Family::kInput, 1, PublicKeys()};
    InputUnit unit;
    InputReading reading;
    Montage montage;

    Module(Montage which, const std::string& version)
        : unit(which, {"SIM-0001", "1", version}, blobs, random, &loader, root.keys()), montage(which) {
        const std::vector<std::uint8_t> factory = sim_image(image_spec(1), publication);
        flash.write(0, 0, factory.data(), factory.size());
        reading.locked = true;
        reading.signal = true;
    }

    bool start() {
        unit.start(0);
        if (!unit.provision_list(list_of(1, root, publication))) return false;
        unit.start(0);
        if (montage == Montage::Mpx) unit.set_calibration({2000, 1500});
        return loader.running() >= 0;
    }

    std::string update() const {
        const std::vector<std::uint8_t> image = sim_image(image_spec(2), publication);
        return std::string(image.begin(), image.end());
    }

    // One millisecond of an invented tone of 1 kHz.
    std::vector<std::int32_t> samples(std::uint32_t ms) const {
        std::vector<std::int32_t> out(samples_per_packet(montage));
        const std::size_t per_ms = montage == Montage::Mpx ? 192 : 48;
        const std::size_t channels = montage == Montage::Mpx ? 1 : 2;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const double at = (ms * per_ms + i / channels) / static_cast<double>(per_ms);
            out[i] = static_cast<std::int32_t>(std::sin(at * 6.283185307179586) * 4000000.0);
        }
        return out;
    }
};

int story(Module& module) {
    const std::string json = "application/json";
    module.unit.button(100, 10);
    const ApiResponse paired = module.unit.handle({"POST", "/v1/pair", json, "", "{}"}, 20);
    if (paired.status != 200 || paired.body.size() < 74) return 1;
    const std::string bearer = "Bearer " + paired.body.substr(8, 64);
    const auto ask = [&](const char* method, const char* path, const std::string& type, const std::string& body) {
        const ApiResponse answer = module.unit.handle({method, path, type, bearer, body}, 100);
        std::printf("%s %s -> %d %s\n", method, path, answer.status, answer.body.c_str());
        return answer.status;
    };
    if (ask("PUT", "/v1/firmware", json, "{\"enabled\":true}") != 200) return 1;
    if (ask("POST", "/v1/firmware", "application/octet-stream", module.update()) != 202) return 1;
    if (!module.unit.reboot_wanted()) return 1;
    module.unit.start(200);
    if (ask("POST", "/v1/firmware/confirm", "", "") != 200) return 1;
    if (ask("PUT", "/v1/stream", json, "{\"enabled\":true,\"destination\":\"127.0.0.1\"}") != 200) return 1;
    for (std::uint32_t ms = 0; ms < 10; ++ms) {
        if (!module.unit.packet(module.samples(ms), module.reading, 300 + ms)) return 1;
    }
    if (ask("GET", "/v1/status", "", "") != 200) return 1;
    std::printf("SIMULATED module: done\n");
    return 0;
}

#ifndef _WIN32

std::string header_of(const std::string& head, const std::string& name) {
    std::istringstream lines(head);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.size() <= name.size() || line[name.size()] != ':') continue;
        std::size_t same = 0;
        while (same < name.size() && std::tolower(static_cast<unsigned char>(line[same])) == std::tolower(static_cast<unsigned char>(name[same]))) ++same;
        if (same != name.size()) continue;
        const std::size_t from = line.find_first_not_of(' ', name.size() + 1);
        const std::size_t to = line.find_last_not_of("\r ");
        return from == std::string::npos || to < from ? std::string() : line.substr(from, to - from + 1);
    }
    return {};
}

bool read_request(int client, ApiRequest& request) {
    constexpr std::size_t kMost = kZoneBytes + kListMaxBytes + 8192;
    std::string data;
    std::size_t end = std::string::npos;
    std::size_t length = 0;
    char buffer[4096];
    for (;;) {
        if (end == std::string::npos && (end = data.find("\r\n\r\n")) != std::string::npos) {
            const std::string text = header_of(data.substr(0, end), "Content-Length");
            if (text.size() > 7 || text.find_first_not_of("0123456789") != std::string::npos) return false;
            length = text.empty() ? 0 : static_cast<std::size_t>(std::stoul(text));
            if (length > kMost) return false;
        }
        if (end != std::string::npos && data.size() >= end + 4 + length) break;
        const ssize_t got = recv(client, buffer, sizeof(buffer), 0);
        if (got <= 0 || data.size() > kMost) return false;
        data.append(buffer, static_cast<std::size_t>(got));
    }
    const std::string head = data.substr(0, end);
    std::istringstream first(head);
    first >> request.method >> request.path;
    request.content_type = header_of(head, "Content-Type");
    request.authorization = header_of(head, "Authorization");
    request.body = data.substr(end + 4, length);
    return !request.path.empty();
}

void answer(int client, int status, const std::string& type, const std::string& body) {
    const std::string text = "HTTP/1.1 " + std::to_string(status) + " -\r\nContent-Type: " + type +
                             "\r\nContent-Length: " + std::to_string(body.size()) +
                             "\r\nContent-Security-Policy: default-src 'self'; frame-ancestors 'none'\r\n"
                             "X-Content-Type-Options: nosniff\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body;
    for (std::size_t sent = 0; sent < text.size();) {
        const ssize_t count = send(client, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
        if (count <= 0) return;
        sent += static_cast<std::size_t>(count);
    }
}

int serve(Module& module, int port, const std::string& web, bool send_packets) {
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    const int udp = socket(AF_INET, SOCK_DGRAM, 0);
    const int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in here{};
    here.sin_family = AF_INET;
    here.sin_port = htons(static_cast<std::uint16_t>(port));
    here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this computer only
    if (server < 0 || udp < 0 || bind(server, reinterpret_cast<const sockaddr*>(&here), sizeof(here)) != 0 || listen(server, 4) != 0) {
        std::fprintf(stderr, "port %d cannot be opened\n", port);
        return 1;
    }
    for (const std::string& text : input_service_txt(module.montage, {"SIM-0001", "1", SYNWAVE_VERSION})) {
        std::printf("%s %s (not announced)\n", kInputService, text.c_str());
    }
    std::printf("SIMULATED input module: http://127.0.0.1:%d/  (plain HTTP, this computer only)\n", port);
    std::printf("press the button: curl -X POST http://127.0.0.1:%d/sim/button\n", port);
    std::fflush(stdout);
    const auto started = std::chrono::steady_clock::now();
    const auto clock = [&started] {
        return static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    };
    std::uint32_t made = 0;
    for (;;) {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(server, &ready);
        timeval wait{0, 10000};
        const int waiting = select(server + 1, &ready, nullptr, nullptr, &wait);
        const std::uint32_t now = clock();
        if (now - made > 100) made = now - 100;  // never more than 100 ms behind
        for (; made < now; ++made) {
            const auto packet = module.unit.packet(module.samples(made), module.reading, made);
            if (!packet || !send_packets) continue;
            sockaddr_in there{};
            there.sin_family = AF_INET;
            there.sin_port = htons(module.unit.settings().stream.port);
            if (inet_pton(AF_INET, module.unit.settings().stream.destination.c_str(), &there.sin_addr) == 1) {
                sendto(udp, packet->data(), packet->size(), 0, reinterpret_cast<const sockaddr*>(&there), sizeof(there));
            }
        }
        module.unit.tick(now);
        if (module.unit.reboot_wanted()) {
            std::printf("SIMULATED restart\n");
            std::fflush(stdout);
            module.unit.start(now);
        }
        if (waiting <= 0) continue;
        const int client = accept(server, nullptr, nullptr);
        if (client < 0) continue;
        const timeval limit{2, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
        ApiRequest request;
        if (read_request(client, request)) {
            const std::string name = request.path == "/" ? "input.html" : request.path.substr(1);
            if (request.method == "GET" && (name == "input.html" || name == "input.js" || name == "input.css")) {
                std::ifstream file(web + "/" + name, std::ios::binary);
                std::ostringstream content;
                content << file.rdbuf();
                const std::string type = name == "input.html" ? "text/html" : name == "input.js" ? "text/javascript" : "text/css";
                if (file) {
                    answer(client, 200, type + "; charset=utf-8", content.str());
                } else {
                    answer(client, 404, "text/plain", "the page is not there: see --web\n");
                }
            } else if (request.method == "POST" && request.path.rfind("/sim/", 0) == 0) {
                if (request.path == "/sim/button") module.unit.button(100, now);
                if (request.path == "/sim/erase") module.unit.button(kPairEraseHoldMs, now);
                if (request.path == "/sim/signal_off") module.reading.locked = module.reading.signal = false;
                if (request.path == "/sim/signal_on") module.reading.locked = module.reading.signal = true;
                answer(client, 200, "application/json", "{\"simulated\":true}");
            } else {
                const ApiResponse response = module.unit.handle(request, now);
                answer(client, response.status, "application/json", response.body);
            }
        }
        close(client);
    }
}

#endif

}  // namespace

int main(int argc, char** argv) {
    Montage montage = Montage::Mpx;
    int port = 0;
    bool send_packets = false;
    std::string demo;
    std::string web = SYNWAVE_PAGE_DIR;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--send") {
            send_packets = true;
            continue;
        }
        const std::string value = i + 1 < argc ? argv[++i] : "";
        if (option == "--listen") {
            port = value.size() <= 5 && !value.empty() && value.find_first_not_of("0123456789") == std::string::npos ? std::stoi(value) : -1;
        } else if (option == "--montage" && (value == "mpx" || value == "aes3" || value == "audio")) {
            montage = value == "mpx" ? Montage::Mpx : value == "aes3" ? Montage::Aes3 : Montage::Audio;
        } else if (option == "--demo" && !value.empty()) {
            demo = value;
        } else if (option == "--web" && !value.empty()) {
            web = value;
        } else {
            port = -1;
        }
        if (port < 0 || port > 65535) {
            std::fprintf(stderr, "usage: input_simulator [--listen PORT] [--montage mpx|aes3|audio] [--demo DIR] [--send] [--web DIR]\n");
            return 2;
        }
    }
    Module module(montage, SYNWAVE_VERSION);
    if (!module.start()) return 1;
    if (!demo.empty()) {
        std::ofstream file(demo + "/update.swfw", std::ios::binary);
        const std::string image = module.update();
        file.write(image.data(), static_cast<std::streamsize>(image.size()));
        if (!file) {
            std::fprintf(stderr, "the demo image could not be written\n");
            return 1;
        }
    }
    if (port == 0) return story(module);
#ifndef _WIN32
    return serve(module, port, web, send_packets);
#else
    std::fprintf(stderr, "--listen works on Linux (or in WSL)\n");
    static_cast<void>(send_packets);
    return 2;
#endif
}
