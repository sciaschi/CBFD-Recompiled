// The European (PAL) version's code, built in with CONKER_EU (recomp/recompile.py recompiles it into
// RecompiledFuncsEU/ when the European ROM is at conker/baserom.eu.z64): its sections registered in
// place of the US version's when its ROM is the one in play (overlays.cpp). Its functions are the US
// ones' names with eu_ in front, so both versions' code links into the one program.
//
// The same layout as the US version's, a little further on (recomp/make_eu_syms.py): .init at
// 0x10001000 (ROM 0x1000), .game at 0x15000000 (ROM 0x2D810 in the unpacked layout) and .debugger at
// 0x16000000 (ROM 0x256450).

#include <cstdio>

#include "librecomp/overlays.hpp"

#include "conker.hpp"
#include "overlays_shared.hpp"

extern "C" {
    // RecompiledFuncsEU/tlb_pages.c.
    extern const uint32_t conker_eu_game_segment_vram;
    extern const size_t conker_eu_game_segment_size;
    extern const uint32_t conker_eu_game_segment[];
    extern const uint32_t conker_eu_game_segment_rom;
    extern const uint32_t conker_eu_debugger_segment_vram;
    extern const size_t conker_eu_debugger_segment_size;
    extern const uint32_t conker_eu_debugger_segment[];
    extern const uint32_t conker_eu_debugger_segment_rom;
    extern const uint32_t conker_eu_code_rewrites[][2];
    extern const size_t conker_eu_code_rewrite_count;
    void eu_recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
}

// The EU version's section_table, num_sections and overlay_sections_by_index, by its path: the US
// version's folder is the one on the include path. Its funcs.h is found beside it.
#include "../../RecompiledFuncsEU/recomp_overlays.inl"

namespace conker::eu {
    void register_overlays() {
        const recomp::overlays::overlay_section_table_data_t sections{
            .code_sections = section_table,
            .num_code_sections = ARRLEN(section_table),
            .total_num_sections = num_sections,
        };
        const recomp::overlays::overlays_by_index_t overlays{
            .table = overlay_sections_by_index,
            .len = ARRLEN(overlay_sections_by_index),
        };
        recomp::overlays::register_overlays(sections, overlays);
    }

    void register_tlb_mapped_code() {
        load_overlays(0x00001000, 0x10001000, 0x00028400); // .init
        load_overlays(conker_eu_game_segment_rom, conker_eu_game_segment_vram, conker_eu_game_segment_size);
        load_overlays(conker_eu_debugger_segment_rom, conker_eu_debugger_segment_vram, conker_eu_debugger_segment_size);
    }

    void map_tlb_code_pages(uint8_t* rdram) {
        conker_map_segment(rdram, conker_eu_game_segment_vram, conker_eu_game_segment, conker_eu_game_segment_size);
        conker_map_segment(rdram, conker_eu_debugger_segment_vram, conker_eu_debugger_segment, conker_eu_debugger_segment_size);
    }

    std::vector<uint8_t> decompress_rom(std::span<const uint8_t> rom) {
        return conker_code_image(rom, {
            conker_eu_game_segment_rom, conker_eu_game_segment, conker_eu_game_segment_size,
            conker_eu_debugger_segment_rom, conker_eu_debugger_segment, conker_eu_debugger_segment_size,
            conker_eu_code_rewrites, conker_eu_code_rewrite_count,
        });
    }

    void entrypoint(uint8_t* rdram, recomp_context* ctx) {
        eu_recomp_entrypoint(rdram, ctx);
    }
}
