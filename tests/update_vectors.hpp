// SYNWAVE-FIRMWARE - signature vectors made with a key that was thrown away after making them.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
// The image is 5000 bytes, byte i being (i * 7) mod 256.

#pragma once

constexpr const char* kTestKeyHex =
    R"(5cbbb57de086c3dfa185758c9ddacff407ee9c823d991363073a110c48088313)";
constexpr const char* kGood =
    R"({"schema":"synwave-fw-update/1","component":"synwave-test","board":"sim","version":"0.2.0","size":5000,"sha256":"b0abe1fc3221488396cb845b73dad2a0838923837dfd67247b06e596fff3f2c3","signature":"f01ca4d804e3031083da6d510330ed910e3ddec49f5a8d146d370f550bdc8e2b30f6cf4d710080bd6c957d7cebcc14fd29fbeb8a976e0a8de8e8f716be58850d"})";
constexpr const char* kOlder =
    R"({"schema":"synwave-fw-update/1","component":"synwave-test","board":"sim","version":"0.0.9","size":5000,"sha256":"b0abe1fc3221488396cb845b73dad2a0838923837dfd67247b06e596fff3f2c3","signature":"a90fd617999b2bf0d4486e2d6162871fbf8f5eaec5f59987e51e3107167557d3e5ba10b7a65af0f4b7d7731c450d579a0f0d1b02f33a76f98c2402b3d44a100c"})";
constexpr const char* kOtherComponent =
    R"({"schema":"synwave-fw-update/1","component":"synwave-other","board":"sim","version":"0.2.0","size":5000,"sha256":"b0abe1fc3221488396cb845b73dad2a0838923837dfd67247b06e596fff3f2c3","signature":"9f286adc145802d54694f59748182cc2f7174559f81ab4458092e580e25fe112dafe62340075a1c742063de61ca3c249b880e84c9f7261168bc0bed09afa690d"})";
constexpr const char* kOtherBoard =
    R"({"schema":"synwave-fw-update/1","component":"synwave-test","board":"other","version":"0.2.0","size":5000,"sha256":"b0abe1fc3221488396cb845b73dad2a0838923837dfd67247b06e596fff3f2c3","signature":"f7442c19fe66e5eaddbf4338819d6ab0020fa6246362d38cd2c411695947b1441adff6b9fc8febae9d6e7f21b0b05d44155f9f61bbc41eea138895a8209f4609"})";
