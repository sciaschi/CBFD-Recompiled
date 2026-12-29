// The ROMs the game plays, and switching between versions of them.
//
// The recompiled code comes from the US ROM's code (up to the end of .debugger), so any
// ROM whose code is the same plays: the US ROM itself, or a ROM hack that only changes
// the game's assets, such as one that restores the words the original bleeps. The runtime
// keeps the ROM in play in the data folder (<game id>.z64). Each ROM loaded is also kept
// in rom_versions/ there, so the launcher can switch between them by copying one over it.
//
// The code is compared as it runs, not as the ROM stores it. .game is compressed in the
// ROM (Rare's "rzip", see recomp/unpack_rom.py): a hack that changes .game's data has to
// recompress the segment, and its code then reads differently in the ROM though it's the
// same once unpacked. The Russian translation does so: its .game code is the US code word
// for word, and only 155 words of .game's data (which the game unpacks from the ROM as it
// runs) and its assets differ. So a ROM whose code region isn't the US ROM's byte for byte
// has .init compared as it is, and .game's code unpacked and compared with the US code the
// recompiled game was made from, embedded in the executable (as is .debugger's).
//
// Some translations show a boot screen of their own first: the Brazilian Portuguese one
// (issue #131) changes the ROM's entry point (ROM 0x1000, 16 bytes) into a jump to a loader it
// writes over a debug message in .init's data (ROM 0x2C6B0 to 0x2C700, "snd %d has been freed
// too early"), which shows the screen and then boots the game. The recompiled game never runs
// the ROM's boot code, only the US code it was made from, so the screen isn't shown and the rest
// plays as it is; the message is only ever printed on a sound error. .init is accepted with
// those two left out too.
//
// With CONKER_EU the European ROM plays too, on its own code (overlays_eu.cpp): the ROM itself, by its hash.

#include <algorithm>
#include <cctype>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"

// miniz, from librecomp (its raw inflate, for .game's compressed blocks).
#include "miniz.h"

#include "conker.hpp"

extern "C" {
    // RecompiledFuncs/tlb_pages.c: the US ROM's .game code and .debugger, unpacked, as words.
    extern const size_t conker_game_segment_size;
    extern const uint32_t conker_game_segment[];
    extern const size_t conker_debugger_segment_size;
    extern const uint32_t conker_debugger_segment[];
}

namespace {
    constexpr size_t code_start = 0x40;    // after the header, which a hack may rename
    constexpr size_t code_end = 0x1A37E0;  // the end of .debugger
    constexpr uint64_t us_code_hash = 0x3C7B12470FFFD01DULL; // XXH3-64 of the US ROM from code_start to code_end

    // Versions with a name of their own, by the XXH3-64 of the whole ROM (big-endian .z64).
    // Any other ROM the game accepts is a "ROM hack". Every one of them is the US version
    // (its code has to be the US ROM's), which the names say.
    struct KnownVersion {
        uint64_t hash;
        const char* slug;
        const char* name;
    };
    constexpr KnownVersion known_versions[] = {
        { conker::roms::us_rom_hash, "original", "US Original" },
        { 0xAC445026C8F77A94ULL, "uncensored", "US Uncensored" }, // the bleeped words restored
        { 0xB97E9AFFEA6ED925ULL, "russian", "US Russian" },       // the fan translation into Russian
        { 0xFA76F05BA7E6D7D9ULL, "german", "US German" },         // the German voices and text (ConkerDeutschMod 0.2.0, issue #129)
        { 0x140A66314ED14EE4ULL, "portuguese", "US Brazilian Portuguese" }, // the Brazilian Portuguese translation (1.0.1, issue #131)
        { 0x02D824D676A58D29ULL, "portuguese-uncensored", "US Brazilian Portuguese Uncensored" }, // its uncensored version
#if defined(CONKER_EU)
        { conker::roms::eu_rom_hash, "europe", "EU Original" },   // the European (PAL) version, with its own code
#endif
    };

    // Where the code is in the ROM (recomp/unpack_rom.py): .init as it is from code_start to
    // init_end (its CRC-32 in the US ROM below), .game compressed at game_rzip, a table of the
    // offsets of its blocks (from its second word, XORed with game_xor, a 0 ends it), each a
    // 4-byte length and a raw deflate stream of the code, and .debugger as it is.
    constexpr size_t init_end = 0x2D4B0;
    constexpr uint32_t us_init_crc = 0x35984403;
    // The same without a translation's boot screen (see above): the CRC-32 of .init with the entry point and
    // the debug message the loader is written over left out.
    struct Range {
        size_t start, end;
    };
    constexpr Range boot_screen_ranges[] = { { 0x1000, 0x1010 }, { 0x2C6B0, 0x2C700 } };
    constexpr uint32_t us_init_crc_without_boot_screen = 0xE6DD4A19;
    constexpr size_t game_rzip = 0x42450;
    constexpr uint32_t game_xor = 0x8039CCCA;
    constexpr size_t debugger_start = 0x19EA88;

    uint32_t read_word(std::span<const uint8_t> rom, size_t offset) {
        return (uint32_t(rom[offset]) << 24) | (uint32_t(rom[offset + 1]) << 16) | (uint32_t(rom[offset + 2]) << 8) | rom[offset + 3];
    }

    // Whether the ROM's code, unpacked, is the US code: .init, .game's code and .debugger.
    bool same_code_unpacked(std::span<const uint8_t> rom) {
        if (rom.size() < code_end) {
            return false;
        }
        if (mz_crc32(MZ_CRC32_INIT, rom.data() + code_start, init_end - code_start) != us_init_crc) {
            mz_ulong crc = MZ_CRC32_INIT;
            size_t at = code_start;
            for (const Range& range : boot_screen_ranges) {
                crc = mz_crc32(crc, rom.data() + at, range.start - at);
                at = range.end;
            }
            crc = mz_crc32(crc, rom.data() + at, init_end - at);
            if (crc != us_init_crc_without_boot_screen) {
                return false;
            }
        }
        for (size_t i = 0; i < conker_debugger_segment_size / 4; i++) {
            if (read_word(rom, debugger_start + i * 4) != conker_debugger_segment[i]) {
                return false;
            }
        }

        // .game's blocks, unpacked one after the other.
        std::vector<size_t> starts;
        for (size_t entry = game_rzip + 4; entry + 4 <= code_end; entry += 4) {
            const uint32_t word = read_word(rom, entry);
            if (word == 0) {
                break;
            }
            starts.push_back(game_rzip + (word ^ game_xor));
        }
        std::vector<uint8_t> code(conker_game_segment_size);
        size_t unpacked = 0;
        for (size_t i = 0; i + 1 < starts.size(); i++) {
            const size_t start = starts[i] + 4, end = starts[i + 1];
            if (end <= start || end > rom.size() || unpacked >= code.size()) {
                return false;
            }
            const size_t size = tinfl_decompress_mem_to_mem(code.data() + unpacked, code.size() - unpacked,
                rom.data() + start, end - start, 0);
            if (size == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) {
                return false;
            }
            unpacked += size;
        }
        if (unpacked != code.size()) {
            return false;
        }
        for (size_t i = 0; i < code.size() / 4; i++) {
            if (read_word(code, i * 4) != conker_game_segment[i]) {
                return false;
            }
        }
        return true;
    }

    std::filesystem::path stored_path;   // the runtime's ROM in play
    std::filesystem::path versions_dir;  // every version loaded, as <slug>.z64
    std::filesystem::file_time_type stored_time{};
    uintmax_t stored_size = 0;
    std::string current_slug;            // the version in play; empty with no ROM

    std::string slug_of(uint64_t hash) {
        for (const KnownVersion& known : known_versions) {
            if (known.hash == hash) {
                return known.slug;
            }
        }
        char slug[32];
        std::snprintf(slug, sizeof(slug), "hack-%016llx", (unsigned long long)hash);
        return slug;
    }

    std::string name_of(const std::string& slug) {
        for (const KnownVersion& known : known_versions) {
            if (slug == known.slug) {
                return known.name;
            }
        }
        // hack-<hash>: the hash's first 8 digits tell hacks apart.
        if (slug.rfind("hack-", 0) == 0 && slug.size() > 5) {
            return "US ROM hack (" + slug.substr(5, 8) + ")";
        }
        // A version another build of the program named (kept as <slug>.z64), which this one doesn't know: its
        // slug, its words capitalised ("portuguese-uncensored" is "US Portuguese Uncensored"). It was read as a
        // hash, and showed a slice of the name ("US ROM hack (guese-un)").
        std::string name = "US";
        bool word_start = true;
        for (char c : slug) {
            if (c == '-' || c == '_') {
                word_start = true;
                continue;
            }
            if (word_start) {
                name += ' ';
                c = (char)std::toupper((unsigned char)c);
                word_start = false;
            }
            name += c;
        }
        return name;
    }

    // The versions kept, named ones first in the order above, then hacks.
    std::vector<std::string> kept_slugs() {
        std::vector<std::string> slugs;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(versions_dir, error)) {
            if (entry.path().extension() == ".z64") {
                slugs.push_back(entry.path().stem().string());
            }
        }
        auto rank = [](const std::string& slug) {
            for (size_t i = 0; i < std::size(known_versions); i++) {
                if (slug == known_versions[i].slug) {
                    return i;
                }
            }
            return std::size(known_versions);
        };
        std::sort(slugs.begin(), slugs.end(), [&](const std::string& a, const std::string& b) {
            return rank(a) != rank(b) ? rank(a) < rank(b) : a < b;
        });
        return slugs;
    }

    std::vector<uint8_t> read_file(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
}

bool conker::roms::accept(std::span<const uint8_t> rom) {
    const uint64_t hash = XXH3_64bits(rom.data(), rom.size());
    if (hash == us_rom_hash) {
        return true;
    }
#if defined(CONKER_EU)
    if (hash == eu_rom_hash) {
        return true;
    }
#endif
    const bool same_code = rom.size() >= code_end && XXH3_64bits(rom.data() + code_start, code_end - code_start) == us_code_hash;
    if (!same_code && !same_code_unpacked(rom)) {
        return false;
    }
    static std::atomic<bool> reported{ false };
    if (!reported.exchange(true)) {
        std::printf("[host] The ROM's assets differ from the US ROM's (a ROM hack): playing with them.\n");
    }
    return true;
}

namespace {
    // Takes in the stored ROM if it changed. settle: wait until it's been left alone for a moment.
    bool refresh(bool settle);
}

void conker::roms::init(const std::filesystem::path& stored_rom) {
    stored_path = stored_rom;
    versions_dir = stored_rom.parent_path() / "rom_versions";
    // Nothing is writing the ROM at startup, so there's no need to wait for it.
    refresh(false);
}

bool conker::roms::update() {
    return refresh(true);
}

namespace {
    bool refresh(bool settle) {
        std::error_code error;
        uintmax_t size = std::filesystem::file_size(stored_path, error);
        if (error) {
            bool changed = !current_slug.empty();
            current_slug.clear();
            stored_size = 0;
            stored_time = {};
            return changed;
        }
        std::filesystem::file_time_type time = std::filesystem::last_write_time(stored_path, error);
        if (error || (time == stored_time && size == stored_size)) {
            return false;
        }
        // Load ROM writes the ROM on another thread: wait until it's been left alone for a moment.
        if (settle && std::filesystem::file_time_type::clock::now() - time < std::chrono::seconds(1)) {
            return false;
        }
        stored_time = time;
        stored_size = size;
        std::vector<uint8_t> rom = read_file(stored_path);
        if (!conker::roms::accept(rom)) {
            // The runtime refuses it too (and removes it) when the game starts.
            bool changed = !current_slug.empty();
            current_slug.clear();
            return changed;
        }
        std::string slug = slug_of(XXH3_64bits(rom.data(), rom.size()));
        std::filesystem::path kept = versions_dir / (slug + ".z64");
        if (!std::filesystem::exists(kept, error)) {
            std::filesystem::create_directories(versions_dir, error);
            std::filesystem::path partial = kept;
            partial += ".part";
            std::ofstream out(partial, std::ios::binary);
            out.write(reinterpret_cast<const char*>(rom.data()), (std::streamsize)rom.size());
            out.close();
            if (out) {
                std::filesystem::rename(partial, kept, error);
            } else {
                std::filesystem::remove(partial, error);
            }
        }
        bool changed = slug != current_slug;
        current_slug = slug;
        return changed;
    }
}

size_t conker::roms::version_count() {
    return kept_slugs().size();
}

std::string conker::roms::current_name() {
    return current_slug.empty() ? std::string() : name_of(current_slug);
}

std::string conker::roms::region_of(const std::filesystem::path& rom_path) {
    uint8_t header[0x40];
    std::ifstream file(rom_path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(header), sizeof(header))) {
        return {};
    }
    // The country code is at 0x3E in a big-endian .z64. Byteswapped (.v64) and
    // little-endian (.n64) ROMs have it elsewhere in the word, told by the first bytes.
    uint8_t code;
    if (header[0] == 0x80) {
        code = header[0x3E];
    } else if (header[0] == 0x37) {
        code = header[0x3F];
    } else if (header[0] == 0x40) {
        code = header[0x3D];
    } else {
        return {};
    }
    switch (code) {
        case 'E': return "US";
        case 'P': case 'X': case 'Y': return "European";
        case 'D': return "German";
        case 'F': return "French";
        case 'J': return "Japanese";
        case 'U': return "Australian";
        default: return {};
    }
}

bool conker::roms::switch_to_next() {
    std::vector<std::string> slugs = kept_slugs();
    if (slugs.size() < 2) {
        return false;
    }
    auto it = std::find(slugs.begin(), slugs.end(), current_slug);
    const std::string& next = (it == slugs.end() || it + 1 == slugs.end()) ? slugs.front() : *(it + 1);
    std::error_code error;
    std::filesystem::copy_file(versions_dir / (next + ".z64"), stored_path,
        std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        std::fprintf(stderr, "[host] Couldn't switch to the %s ROM: %s\n", name_of(next).c_str(), error.message().c_str());
        return false;
    }
    current_slug = next;
    stored_time = std::filesystem::last_write_time(stored_path, error);
    stored_size = std::filesystem::file_size(stored_path, error);
    return true;
}
