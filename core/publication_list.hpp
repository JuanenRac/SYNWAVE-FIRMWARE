// SYNWAVE-FIRMWARE - the list of publication keys, signed by a root key, with a number that only goes up.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// A node is built with the public halves of the root key and of the spare root, not with a publication key. The list
// says which publication keys are good; a key that is left out is revoked. A list with a lower number than the one in
// force is refused. No root key is in this repository: whoever builds the node gives them. The format is a proposal.
//
// 0 "SWPK", 4 version 1 (2), 6 number of keys (1 or 2), 7 zero, 8 number of the list (4), 12 zero (4), then for each
// key 36 bytes: its key number in the image header (1 or 2), three zeros and the 32 bytes of the key; last, the
// Ed25519 signature of everything before it (64).

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "boot_loader.hpp"

namespace synwave::firmware {

constexpr std::size_t kListHeaderBytes = 16;
constexpr std::size_t kListEntryBytes = 36;
constexpr std::size_t kListSignatureBytes = 64;
constexpr std::size_t kListMaxBytes = kListHeaderBytes + kImageKeys * kListEntryBytes + kListSignatureBytes;

struct PublicationList {
    std::uint32_t number = 0;
    PublicKeys keys;  // by key number; a slot that the list does not name stays empty
};

enum class ListCheck { kOk, kFormat, kSignature, kStale };

inline const char* list_check_name(ListCheck result) {
    static const char* names[] = {"ok", "bad_list", "bad_list_signature", "stale_list"};
    return names[static_cast<int>(result)];
}

// The length of the list that `data` begins with, or 0 when it does not begin with one that is whole.
inline std::size_t list_length(const std::uint8_t* data, std::size_t length) {
    if (length < kListHeaderBytes || std::memcmp(data, "SWPK", 4) != 0 || load_le(data + 4, 2) != 1) return 0;
    const unsigned count = data[6];
    if (count < 1 || count > kImageKeys) return 0;
    const std::size_t whole = kListHeaderBytes + count * kListEntryBytes + kListSignatureBytes;
    return whole <= length ? whole : 0;
}

// `roots` holds the root and, if there is one, its spare. `lowest` is the number of the list in force.
inline ListCheck read_list(const std::uint8_t* data, std::size_t length, const PublicKeys& roots, std::uint32_t lowest,
                           PublicationList& out) {
    if (length == 0 || list_length(data, length) != length || data[7] != 0 || load_le(data + 12, 4) != 0) return ListCheck::kFormat;
    const std::size_t body = length - kListSignatureBytes;
    bool signed_by_root = false;
    for (unsigned i = 0; i < roots.count && i < kImageKeys; ++i) {
        if (roots.has(i + 1) && ed25519::verify(data + body, data, body, roots.key[i])) signed_by_root = true;
    }
    if (!signed_by_root) return ListCheck::kSignature;
    PublicationList list;
    list.number = static_cast<std::uint32_t>(load_le(data + 8, 4));
    if (list.number == 0) return ListCheck::kFormat;
    for (unsigned i = 0; i < data[6]; ++i) {
        const std::uint8_t* entry = data + kListHeaderBytes + i * kListEntryBytes;
        const unsigned slot = entry[0];
        if (slot < 1 || slot > kImageKeys || entry[1] != 0 || entry[2] != 0 || entry[3] != 0 || list.keys.has(slot)) {
            return ListCheck::kFormat;
        }
        std::memcpy(list.keys.key[slot - 1], entry + 4, 32);
        if (slot > list.keys.count) list.keys.count = slot;
        if (!list.keys.has(slot)) return ListCheck::kFormat;  // a key of zeros is not a key
    }
    if (list.number < lowest) return ListCheck::kStale;
    out = list;
    return ListCheck::kOk;
}

}  // namespace synwave::firmware
