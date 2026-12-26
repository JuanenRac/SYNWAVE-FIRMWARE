// SYNWAVE-FIRMWARE - what an input module answers to the unit and to its own page, and what it keeps.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Nothing here opens a port: whoever holds the unit hands over each request. The contract says HTTPS; TLS is not
// written, so only the simulator on the local computer serves it. Everything but the identity and the pairing needs the
// key of the pairing. The stream and the update of the firmware are off from factory. The contract is a proposal.
//
//   GET      /v1/identity          no key
//   POST     /v1/pair              no key, inside the 60 s after a press of the button
//   GET      /v1/status
//   GET PUT  /v1/stream            enabled, destination, port, test_tone
//   GET PUT  /v1/input             gain_db, termination
//   GET PUT  /v1/firmware          enabled, and the state of the update
//   POST     /v1/firmware          a signed image, with a list of publication keys before it or without one
//   POST     /v1/firmware/confirm  keeps the image on trial

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "identity.hpp"
#include "input_node.hpp"
#include "publication_list.hpp"

namespace synwave::firmware {

constexpr std::size_t kMaxInputJson = 512;

struct ApiRequest {
    std::string method;
    std::string path;
    std::string content_type;
    std::string authorization;  // the whole Authorization header
    std::string body;           // bytes
};

struct ApiResponse {
    int status = 200;
    std::string body;  // JSON
};

// The values of a flat JSON object: texts without escapes, whole numbers, true and false. Nothing else is taken.
struct JsonValue {
    enum class Kind { kText, kNumber, kBool } kind = Kind::kText;
    std::string text;
    long number = 0;
    bool flag = false;
};

inline bool parse_flat_object(const std::string& body, std::map<std::string, JsonValue>& out) {
    if (body.size() > kMaxInputJson) return false;
    std::size_t at = 0;
    const auto skip = [&] {
        while (at < body.size() && (body[at] == ' ' || body[at] == '\t' || body[at] == '\r' || body[at] == '\n')) ++at;
    };
    const auto take = [&](char c) {
        skip();
        if (at >= body.size() || body[at] != c) return false;
        ++at;
        return true;
    };
    const auto text = [&](std::string& value) {
        if (!take('"')) return false;
        const std::size_t end = body.find('"', at);
        if (end == std::string::npos) return false;
        value = body.substr(at, end - at);
        at = end + 1;
        for (const char c : value) {
            if (c == '\\' || static_cast<unsigned char>(c) < 0x20) return false;
        }
        return true;
    };
    std::map<std::string, JsonValue> values;
    if (!take('{')) return false;
    if (!take('}')) {
        do {
            std::string key;
            JsonValue value;
            if (!text(key) || !take(':')) return false;
            skip();
            if (at < body.size() && body[at] == '"') {
                if (!text(value.text)) return false;
            } else if (body.compare(at, 4, "true") == 0 || body.compare(at, 5, "false") == 0) {
                value.kind = JsonValue::Kind::kBool;
                value.flag = body[at] == 't';
                at += value.flag ? 4 : 5;
            } else {
                value.kind = JsonValue::Kind::kNumber;
                const bool negative = at < body.size() && body[at] == '-';
                if (negative) ++at;
                int digits = 0;
                while (at < body.size() && body[at] >= '0' && body[at] <= '9' && digits < 7) {
                    value.number = value.number * 10 + (body[at++] - '0');
                    ++digits;
                }
                if (digits == 0 || digits == 7) return false;
                if (negative) value.number = -value.number;
            }
            if (!values.emplace(key, value).second) return false;
        } while (take(','));
        if (!take('}')) return false;
    }
    skip();
    if (at != body.size()) return false;
    out = values;
    return true;
}

// What the module keeps across a loss of power.
struct InputSettings {
    StreamSettings stream;
    int gain_db = 0;
    bool termination = true;
    bool firmware_enabled = false;  // no update is taken until somebody switches it on
    std::string pairing;            // SHA-256 of the key, or empty
    std::string publication;        // the list of publication keys in force, in hexadecimal, or empty
};

inline std::string to_hex(const std::string& bytes) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (const char c : bytes) {
        out += digits[static_cast<unsigned char>(c) >> 4];
        out += digits[static_cast<unsigned char>(c) & 0xf];
    }
    return out;
}

inline std::string from_hex_text(const std::string& hex) {
    std::string out;
    if (hex.size() % 2 != 0) return out;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        int byte = 0;
        for (std::size_t k = i; k < i + 2; ++k) {
            const char c = hex[k];
            const int value = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (value < 0) return std::string();
            byte = byte * 16 + value;
        }
        out += static_cast<char>(byte);
    }
    return out;
}

// Two copies, each with its revision and its SHA-256: a cut while one is written leaves the other.
class InputStore {
public:
    explicit InputStore(BlobStore& store) : store_(store) {}

    InputSettings load() {
        InputSettings best;
        revision_ = 0;
        newest_ = -1;
        for (int slot = 0; slot < 2; ++slot) {
            std::string text;
            InputSettings read;
            std::uint32_t revision = 0;
            if (store_.read(slot, text) && decode(text, read, revision) && (newest_ < 0 || revision > revision_)) {
                best = read;
                revision_ = revision;
                newest_ = slot;
            }
        }
        return best;
    }

    bool save(const InputSettings& settings) {
        const int slot = newest_ == 0 ? 1 : 0;
        std::string body = "SWINP 1\nrevision=" + std::to_string(revision_ + 1) + "\n";
        body += std::string("enabled=") + (settings.stream.enabled ? "1" : "0") + "\n";
        body += "destination=" + settings.stream.destination + "\n";
        body += "port=" + std::to_string(settings.stream.port) + "\n";
        body += std::string("test_tone=") + (settings.stream.test_tone ? "1" : "0") + "\n";
        body += "gain_db=" + std::to_string(settings.gain_db) + "\n";
        body += std::string("termination=") + (settings.termination ? "1" : "0") + "\n";
        body += std::string("firmware=") + (settings.firmware_enabled ? "1" : "0") + "\n";
        body += "pairing=" + settings.pairing + "\n";
        body += "publication=" + settings.publication + "\n";
        if (!store_.write(slot, body + "sha256=" + sha256_hex(body) + "\n")) return false;
        ++revision_;
        newest_ = slot;
        return true;
    }

private:
    static bool decode(const std::string& text, InputSettings& out, std::uint32_t& revision) {
        const std::size_t mark = text.rfind("sha256=");
        if (text.size() > kMaxConfigBytes || mark == std::string::npos) return false;
        const std::string body = text.substr(0, mark);
        if (body.rfind("SWINP 1\n", 0) != 0 || text.substr(mark) != "sha256=" + sha256_hex(body) + "\n") return false;
        std::map<std::string, std::string> values;
        for (std::size_t at = body.find('\n') + 1; at < body.size();) {
            const std::size_t end = body.find('\n', at);
            const std::size_t equals = body.find('=', at);
            if (end == std::string::npos || equals == std::string::npos || equals > end) return false;
            values[body.substr(at, equals - at)] = body.substr(equals + 1, end - equals - 1);
            at = end + 1;
        }
        const auto number = [&values](const char* key, long low, long high, long& result) {
            const std::string& value = values[key];
            const std::size_t first = !value.empty() && value[0] == '-' ? 1 : 0;
            if (value.size() <= first || value.size() > 10 || value.find_first_not_of("0123456789", first) != std::string::npos) return false;
            result = std::stol(value);
            return result >= low && result <= high;
        };
        long count = 0, port = 0, gain = 0;
        if (!number("revision", 1, 999999999, count) || !number("port", 1024, 65535, port) ||
            !number("gain_db", kGainMinDb, kGainMaxDb, gain)) {
            return false;
        }
        revision = static_cast<std::uint32_t>(count);
        out.stream.enabled = values["enabled"] == "1";
        out.stream.destination = values["destination"];
        out.stream.port = static_cast<std::uint16_t>(port);
        out.stream.test_tone = values["test_tone"] == "1";
        out.gain_db = static_cast<int>(gain);
        out.termination = values["termination"] == "1";
        out.firmware_enabled = values["firmware"] == "1";
        out.pairing = values["pairing"];
        out.publication = values["publication"];
        return stream_allowed(out.stream);
    }

    BlobStore& store_;
    std::uint32_t revision_ = 0;
    int newest_ = -1;
};

class InputPlatform {
public:
    virtual ~InputPlatform() = default;
    virtual void random(std::uint8_t* out, std::size_t length) = 0;  // from a generator fit for secrets
};

struct InputIdentity {
    std::string serial;
    std::string hw_revision;
    std::string version;
};

inline const char* input_type_name(Montage montage) {
    static const char* names[] = {"synwave-input-invalid", "synwave-input-mpx", "synwave-input-aes3", "synwave-input-audio"};
    return names[static_cast<int>(montage)];
}

// The service of the module on the local network and the texts of its record. Announcing it is not written.
constexpr const char* kInputService = "_synwave-input._tcp";

inline std::vector<std::string> input_service_txt(Montage montage, const InputIdentity& identity) {
    return {std::string("type=") + input_type_name(montage), "serial=" + identity.serial, "fw=" + identity.version, "api=1"};
}

class InputUnit {
public:
    // `loader` may be null: then no update is taken. `roots` empty: the loader keeps the keys it was built with and no
    // list is read.
    InputUnit(Montage montage, InputIdentity identity, BlobStore& blobs, InputPlatform& platform, BootLoader* loader = nullptr,
              const PublicKeys& roots = PublicKeys())
        : montage_(montage), identity_(std::move(identity)), store_(blobs), platform_(platform), loader_(loader), roots_(roots),
          node_(montage, 0, 0) {}

    // A start of the module: what was saved comes back, and the loader chooses the image.
    void start(std::uint32_t now_ms) {
        settings_ = store_.load();
        std::uint8_t random[6];
        platform_.random(random, sizeof(random));
        node_ = InputNode(montage_, static_cast<std::uint32_t>(load_le(random, 4)), static_cast<std::uint16_t>(load_le(random + 4, 2)));
        node_.set_calibration(calibration_);
        node_.set_stream(settings_.stream);
        node_.set_gain_db(settings_.gain_db);
        node_.restore_pairing(settings_.pairing);
        started_at_ = now_ms;
        reboot_wanted_ = false;
        if (loader_ == nullptr) return;
        PublicationList list;
        if (stored_list(list)) loader_->set_keys(list.keys);
        loader_->boot();
    }

    // The list of publication keys written at the factory.
    bool provision_list(const std::string& bytes) {
        PublicationList list;
        if (read_list(data_of(bytes), bytes.size(), roots_, list_number(), list) != ListCheck::kOk) return false;
        InputSettings next = settings_;
        next.publication = to_hex(bytes);
        return save(next);
    }

    void set_calibration(const Calibration& calibration) {
        calibration_ = calibration;
        node_.set_calibration(calibration);
    }

    void tick(std::uint32_t now_ms) {
        if (loader_ != nullptr && loader_->pending() && now_ms - started_at_ >= kConfirmMs) reboot_wanted_ = true;
    }
    // An image was activated, or the one on trial was not confirmed in time: the platform resets the chip.
    bool reboot_wanted() const { return reboot_wanted_; }

    void button(std::uint32_t held_ms, std::uint32_t now_ms) {
        node_.button(held_ms, now_ms);
        if (held_ms >= kPairEraseHoldMs) {
            InputSettings next = settings_;
            next.pairing.clear();
            save(next);
        }
    }

    std::optional<std::vector<std::uint8_t>> packet(const std::vector<std::int32_t>& samples, const InputReading& reading,
                                                    std::uint32_t now_ms) {
        last_ = reading;
        return node_.packet(samples, reading, now_ms);
    }

    const InputNode& node() const { return node_; }
    const InputSettings& settings() const { return settings_; }
    std::uint32_t list_number() const {
        PublicationList list;
        return stored_list(list) ? list.number : 0;
    }

    ApiResponse handle(const ApiRequest& request, std::uint32_t now_ms) {
        const std::string& path = request.path;
        const bool get = request.method == "GET";
        const bool put = request.method == "PUT";
        const bool post = request.method == "POST";
        if (path == "/v1/identity") return get ? ApiResponse{200, identity_json_text()} : error(405, "method");
        if (path == "/v1/pair") return post ? pair(request, now_ms) : error(405, "method");
        if (path != "/v1/status" && path != "/v1/stream" && path != "/v1/input" && path != "/v1/firmware" &&
            path != "/v1/firmware/confirm") {
            return error(404, "not_found");
        }
        if (request.authorization.rfind("Bearer ", 0) != 0 || !node_.authorised(request.authorization.substr(7))) {
            return error(401, "unauthorised");
        }
        if (path == "/v1/status") return get ? ApiResponse{200, status_text(now_ms)} : error(405, "method");
        if (path == "/v1/firmware/confirm") return post ? confirm() : error(405, "method");
        if (path == "/v1/firmware" && post) {
            if (request.content_type.rfind("application/octet-stream", 0) != 0) return error(415, "content_type");
            return upload(request.body);
        }
        if (!get && !put) return error(405, "method");
        if (put) {
            std::map<std::string, JsonValue> values;
            if (request.content_type.rfind("application/json", 0) != 0) return error(415, "content_type");
            if (!parse_flat_object(request.body, values)) return error(400, "bad_json");
            InputSettings next = settings_;
            if (!change(path, values, next)) return error(400, "not_accepted");
            if (path == "/v1/stream" && montage_ == Montage::Invalid) return error(409, "invalid_build");
            if (!save(next)) return error(500, "not_saved");
            node_.set_stream(settings_.stream);
            node_.set_gain_db(settings_.gain_db);
        }
        if (path == "/v1/stream") return {200, stream_text()};
        if (path == "/v1/input") return {200, input_text()};
        return {200, firmware_text()};
    }

private:
    static const std::uint8_t* data_of(const std::string& bytes) { return reinterpret_cast<const std::uint8_t*>(bytes.data()); }
    static ApiResponse error(int status, const char* name) { return {status, std::string("{\"error\":\"") + name + "\"}"}; }
    static const char* flag(bool value) { return value ? "true" : "false"; }

    bool save(const InputSettings& next) {
        if (!store_.save(next)) return false;
        settings_ = next;
        return true;
    }

    bool stored_list(PublicationList& out) const {
        const std::string bytes = from_hex_text(settings_.publication);
        return !bytes.empty() && read_list(data_of(bytes), bytes.size(), roots_, 0, out) == ListCheck::kOk;
    }

    static bool change(const std::string& path, const std::map<std::string, JsonValue>& values, InputSettings& next) {
        using Kind = JsonValue::Kind;
        for (const auto& [key, value] : values) {
            if (path == "/v1/stream" && key == "enabled" && value.kind == Kind::kBool) {
                next.stream.enabled = value.flag;
            } else if (path == "/v1/stream" && key == "destination" && value.kind == Kind::kText) {
                std::uint32_t address = 0;
                if (!value.text.empty() && !parse_ipv4(value.text, address)) return false;
                next.stream.destination = value.text;
            } else if (path == "/v1/stream" && key == "port" && value.kind == Kind::kNumber && value.number >= 1024 && value.number <= 65535) {
                next.stream.port = static_cast<std::uint16_t>(value.number);
            } else if (path == "/v1/stream" && key == "test_tone" && value.kind == Kind::kBool) {
                next.stream.test_tone = value.flag;
            } else if (path == "/v1/input" && key == "gain_db" && value.kind == Kind::kNumber && value.number >= kGainMinDb &&
                       value.number <= kGainMaxDb) {
                next.gain_db = static_cast<int>(value.number);
            } else if (path == "/v1/input" && key == "termination" && value.kind == Kind::kBool) {
                next.termination = value.flag;
            } else if (path == "/v1/firmware" && key == "enabled" && value.kind == Kind::kBool) {
                next.firmware_enabled = value.flag;
            } else {
                return false;
            }
        }
        return stream_allowed(next.stream);
    }

    ApiResponse pair(const ApiRequest& request, std::uint32_t now_ms) {
        // A page of another site cannot send this content type without being asked first, and nobody says yes.
        if (request.content_type.rfind("application/json", 0) != 0) return error(415, "content_type");
        std::uint8_t random[32];
        platform_.random(random, sizeof(random));
        const std::string key = to_hex(std::string(reinterpret_cast<const char*>(random), sizeof(random)));
        InputNode trial = node_;
        if (!trial.pair(key, now_ms)) return error(403, "no_window");
        InputSettings next = settings_;
        next.pairing = trial.pairing_digest();
        if (!save(next)) return error(500, "not_saved");
        node_ = trial;
        return {200, "{\"key\":\"" + key + "\"}"};
    }

    std::string identity_json_text() const {
        const Calibration& c = node_.calibration();
        std::string formats = "[]";
        if (montage_ == Montage::Mpx) formats = "[\"L24/192000/1\"]";
        if (montage_ == Montage::Aes3 || montage_ == Montage::Audio) formats = "[\"L24/48000/2\"]";
        return "{\"type\":" + json_string(input_type_name(montage_)) + ",\"serial\":" + json_string(identity_.serial) +
               ",\"hw_revision\":" + json_string(identity_.hw_revision) + ",\"fw_version\":" + json_string(identity_.version) +
               ",\"formats\":" + formats + ",\"key_fingerprint\":null,\"calibration\":" +
               (c.complete() ? "{\"fs_mv\":" + std::to_string(c.full_scale_mv) + ",\"dev75_mv\":" + std::to_string(c.dev75_mv) + "}"
                             : std::string("null")) +
               ",\"simulated\":true}";
    }

    std::string status_text(std::uint32_t now_ms) const {
        return std::string("{\"state\":\"") + (montage_ == Montage::Invalid ? "INVALID_BUILD" : node_.sending() ? "SENDING" : "IDLE") +
               "\",\"locked\":" + flag(last_.locked) + ",\"usable\":" + flag(node_.usable()) + ",\"signal\":" + flag(last_.signal) +
               ",\"peak\":" + std::to_string(node_.peak()) + ",\"clipped_packets\":" + std::to_string(node_.clipped_packets()) +
               ",\"packets\":" + std::to_string(node_.packets()) + ",\"temperature_c\":null,\"uptime_ms\":" +
               std::to_string(now_ms - started_at_) + ",\"simulated\":true}";
    }

    std::string stream_text() const {
        const StreamSettings& s = settings_.stream;
        return std::string("{\"enabled\":") + flag(s.enabled) + ",\"destination\":" + json_string(s.destination) +
               ",\"port\":" + std::to_string(s.port) + ",\"test_tone\":" + flag(s.test_tone) + "}";
    }

    std::string input_text() const {
        return "{\"gain_db\":" + std::to_string(settings_.gain_db) + ",\"termination\":" + flag(settings_.termination) + "}";
    }

    std::string firmware_text() const {
        return std::string("{\"enabled\":") + flag(settings_.firmware_enabled) +
               ",\"available\":" + flag(loader_ != nullptr) +
               ",\"pending_confirmation\":" + flag(loader_ != nullptr && loader_->pending()) +
               ",\"publication_number\":" + std::to_string(list_number()) + "}";
    }

    ApiResponse confirm() {
        if (loader_ == nullptr || !loader_->pending()) return error(409, "nothing_to_confirm");
        if (!loader_->confirm()) return error(500, "not_saved");
        return {200, firmware_text()};
    }

    ApiResponse upload(const std::string& body) {
        if (!settings_.firmware_enabled || loader_ == nullptr) return error(403, "disabled");
        if (settings_.stream.enabled) return error(409, "stream_on");
        if (loader_->pending() || reboot_wanted_) return error(409, "pending_confirmation");
        PublicKeys keys = loader_->keys();
        std::size_t list_bytes = 0;
        PublicationList list;
        if (roots_.count != 0) {
            if (body.compare(0, 4, "SWPK") == 0) {
                list_bytes = list_length(data_of(body), body.size());
                const ListCheck checked = read_list(data_of(body), list_bytes, roots_, list_number(), list);
                if (checked != ListCheck::kOk) return error(403, list_check_name(checked));
                // One number, one list: another content under the number in force is refused.
                if (list.number == list_number() && to_hex(body.substr(0, list_bytes)) != settings_.publication) {
                    return error(403, "stale_list");
                }
                keys = list.keys;
            } else if (list_number() == 0) {
                return error(403, "no_publication_list");
            }
        }
        const std::size_t image = body.size() - list_bytes;
        if (image == 0 && list_bytes == 0) return error(400, "empty");
        if (image > loader_->flash().capacity() || (image != 0 && image <= kImageHeaderBytes)) return error(413, "size");
        const PublicKeys before = loader_->keys();
        loader_->set_keys(keys);
        const auto refuse = [this, &before](int status, const char* name) {
            loader_->set_keys(before);
            return error(status, name);
        };
        ImageHeader header;
        // A list that leaves out the key of the image that is running would leave the module with nothing to start.
        if (list_bytes != 0 && loader_->running() >= 0 && loader_->check(loader_->running(), header) != ImageCheck::kOk) {
            return refuse(409, "list_without_the_running_key");
        }
        if (image != 0) {
            const int zone = loader_->target();
            if (!loader_->flash().erase(zone) || !loader_->flash().write(zone, 0, data_of(body) + list_bytes, image)) {
                return refuse(500, "flash");
            }
            switch (loader_->check(zone, header)) {
                case ImageCheck::kOk:
                    break;
                case ImageCheck::kSignature:
                    return refuse(403, "bad_signature");
                case ImageCheck::kFamily:
                    return refuse(403, "wrong_family");
                case ImageCheck::kOld:
                    return refuse(403, "old_image");
                default:
                    return refuse(400, "bad_image");
            }
            if (header.length + kImageHeaderBytes != image) return refuse(400, "size_mismatch");
        }
        if (list_bytes != 0) {
            InputSettings next = settings_;
            next.publication = to_hex(body.substr(0, list_bytes));
            if (!save(next)) return refuse(500, "not_saved");
        }
        if (image == 0) return {200, firmware_text()};
        if (!loader_->activate()) return error(500, "flash");
        reboot_wanted_ = true;
        return {202, "{\"activated\":true}"};
    }

    Montage montage_;
    InputIdentity identity_;
    InputStore store_;
    InputPlatform& platform_;
    BootLoader* loader_;
    PublicKeys roots_;
    InputNode node_;
    InputSettings settings_;
    Calibration calibration_;
    InputReading last_;
    std::uint32_t started_at_ = 0;
    bool reboot_wanted_ = false;
};

}  // namespace synwave::firmware
