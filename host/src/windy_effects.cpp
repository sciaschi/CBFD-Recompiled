// Windy's motion blur and plants. The game leaves both out of scene 6 (Windy, and the intro's end there) unless
// D_80038080 is set, a flag from its development for a console with 8MB, always 0 in the retail game:
// - func_151D66F0, which sets the motion blur's strength, does nothing there. The intro asks for it (220) as Conker
//   looks at the NICE and NASTY signs.
// - func_1500BEC0, which places a level's plants (grass and flowers) as it's loaded, returns first.
// It was to save memory: with the blur's copy of the frame (292 x 216 pixels, 123KB) in the game's heap, the intro
// ran short of it, and characters lost their voices and text boxes (func_10003C6C refuses what can do without when
// less than 0x7800 bytes are left). The plants' vertices and textures can't be refused: without memory the game stops.
//
// Hooks in conker.toml let both through, and what they allocate goes in the 4MB the game doesn't use instead: a hook
// at each call says what's asked for, then func_10003C6C gives a place kept for it. The game's own code decides when,
// and frees them (func_10004074 at once, func_100043B4 in some frames), which does nothing for these. Nothing about
// them is kept outside the game's memory, so save states and netplay have it all.
//
// Not when the game's heap is itself extended past 4MB (more_bots.cpp, 16 characters): it has the room.

#include <cstdint>

#include "recomp.h"
#include "conker.hpp"

namespace {
    constexpr conker::GameGpr scene_in_play{ 0x800BE9F0 }; // D_800BE9F0
    constexpr conker::GameGpr frame_buffer{ 0x800BE9C0 };  // D_800BE9C0: which of the two display lists is being made
    constexpr conker::GameGpr heap_end{ 0x80038098 };      // D_80038098
    constexpr int32_t scene_windy = 6;

    // The places, from the end of the game's 4MB.
    constexpr uint32_t spare_start = 0x80400000;
    constexpr uint32_t blur_place = spare_start;            // a frame of 16 bit pixels
    constexpr uint32_t records_place = 0x80420000;          // 14 bytes each
    constexpr uint32_t vertices_place = 0x80430000;         // 64 bytes for each drawn, for each display list
    constexpr uint32_t packed_place = 0x80450000;           // for each of the level's types of plant
    constexpr uint32_t texture_place = 0x80550000;
    constexpr uint32_t spare_end = 0x80650000;
    constexpr uint32_t blur_size = records_place - blur_place;
    constexpr uint32_t place_size = 0x10000;                // each of the others
    constexpr uint32_t plant_types = 15;

    // The place the next allocation gets (0: the heap's). Set just before the call, on the same thread.
    thread_local uint32_t next_place = 0;
    thread_local uint32_t next_size = 0;

    bool heap_in_4mb(uint8_t* rdram) {
        return (uint32_t)MEM_W(0, (gpr)heap_end) <= spare_start;
    }

    void give(uint8_t* rdram, uint32_t place, uint32_t size) {
        if (MEM_W(0, (gpr)scene_in_play) == scene_windy && heap_in_4mb(rdram)) {
            next_place = place;
            next_size = size;
        }
    }

    void give_type(uint8_t* rdram, recomp_context* ctx, uint32_t place) {
        const uint32_t type = (uint32_t)ctx->r20;
        if (type < plant_types) {
            give(rdram, place + type * place_size, place_size);
        }
    }
}

extern "C" void conker_windy_spare_blur(uint8_t* rdram, recomp_context* ctx) {
    give(rdram, blur_place, blur_size);
}

extern "C" void conker_windy_spare_records(uint8_t* rdram, recomp_context* ctx) {
    give(rdram, records_place, place_size);
}

extern "C" void conker_windy_spare_vertices(uint8_t* rdram, recomp_context* ctx) {
    give(rdram, vertices_place + (MEM_BU(0, (gpr)frame_buffer) & 1) * place_size, place_size);
}

extern "C" void conker_windy_spare_packed(uint8_t* rdram, recomp_context* ctx) {
    give_type(rdram, ctx, packed_place);
}

extern "C" void conker_windy_spare_texture(uint8_t* rdram, recomp_context* ctx) {
    give_type(rdram, ctx, texture_place);
}

// func_10003C6C, at its start ($a0, the size): whether it's given a place ($v0). One too small is left to the heap.
extern "C" int conker_windy_allocate(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t place = next_place;
    next_place = 0;
    if (place == 0 || (uint32_t)ctx->r4 > next_size) {
        return 0;
    }
    ctx->r2 = (gpr)(int32_t)place;
    return 1;
}

// func_10004074 and func_100043B4, at their start ($a0, the block): whether it's one of these, not the heap's.
extern "C" int conker_windy_is_spare(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t block = (uint32_t)ctx->r4;
    return block >= spare_start && block < spare_end && heap_in_4mb(rdram);
}
