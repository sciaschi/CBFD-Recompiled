// What overlays.cpp and overlays_eu.cpp (the European version's code, with CONKER_EU) share.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// A version's TLB-mapped code segments and code rewrites, as recomp/emit_tlb_pages.py writes them.
struct ConkerCodeArrays {
    uint32_t game_rom;
    const uint32_t* game;
    size_t game_size;
    uint32_t debugger_rom;
    const uint32_t* debugger;
    size_t debugger_size;
    const uint32_t (*rewrites)[2];
    size_t rewrite_count;
};

// Makes a segment's part of the runtime's memory readable and copies the segment's words there.
bool conker_map_segment(uint8_t* rdram, uint32_t vram, const uint32_t* words, size_t size);
// The ROM with the segments (and rewrites) written at their uncompressed ROM addresses, for mods' hooks.
std::vector<uint8_t> conker_code_image(std::span<const uint8_t> rom, const ConkerCodeArrays& code);
