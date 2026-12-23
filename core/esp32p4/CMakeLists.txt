# SYNWAVE-FIRMWARE ESP-IDF project: the controller basics on the Waveshare ESP32-P4-ETH. Not yet run on a board.
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.16)
# The firmware version is the project's: it is read from synwave.project.json.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../../synwave.project.json" SYNWAVE_MANIFEST)
string(REGEX MATCH "\"version\"[ \t]*:[ \t]*\"([0-9]+\\.[0-9]+\\.[0-9]+)\"" SYNWAVE_VERSION_MATCH "${SYNWAVE_MANIFEST}")
set(PROJECT_VER "${CMAKE_MATCH_1}")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(synwave_firmware)
