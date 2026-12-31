// Mods on the European version. A mod is built against the US version's code: it names the game's functions
// by their US addresses (the ones it hooks, replaces and calls), and its own code has the US addresses of the
// game's data in it, as nothing but numbers. So when the European version plays, each mod is translated as it's
// loaded, before the runtime reads it (the copy in memory, never the .nrm): the same mod works on both.
//
// - Its symbols (N64Recomp's mod symbol format, version 1: N64Recomp/src/mod_symbols.cpp): the hooks,
//   replacements and relocations against the game's sections, by the table of functions.
// - Its code: an address is built with a lui and the low half of what uses it (addiu, ori, a load or a store),
//   which can be far apart, share the lui with others, or have an index added in between. So each function's
//   registers are followed through it (Function), and what's added to the low half is how far that address moved.
//   A pointer to one of the game's functions is a number there too, and is moved likewise.
// - Its data: words that are the address of something in the game.
//
// The tables are made with the European code (recomp/eu_mod_map.py). What can't be placed for certain stops
// the mod with a message saying what, rather than let it write somewhere else in the game's memory.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "librecomp/mods.hpp"

#include "conker.hpp"

namespace {
    struct ModSection { uint32_t us_rom, us_vram, size, eu_rom, eu_vram; };
    // The same instructions, the same but for numbers in them (times counted in 50ths of a second, say), or not.
    enum class Code : uint8_t { Same, Numbers, Different };
    struct ModFunction { uint32_t us_vram, size, eu_vram; Code code; };
    struct ModData { uint32_t first, last; int32_t shift; };
#include "../../RecompiledFuncsEU/mod_map.inl"

    // The game's memory a mod can name: its data, then its heap (which has nothing at a fixed address).
    constexpr uint32_t data_start = 0x80020000;
    constexpr uint32_t data_end = 0x800F0000;
    constexpr uint32_t memory_end = 0x80400000;

    std::string hex(uint32_t value) {
        char text[16];
        std::snprintf(text, sizeof(text), "0x%08X", value);
        return text;
    }

    struct Refused { std::string why; };

    enum class Place { Elsewhere, Known, Unknown };

    Place find_data(uint32_t address, int32_t& shift) {
        if (address < data_start || address >= memory_end) {
            return Place::Elsewhere;
        }
        for (const ModData& range : mod_data) {
            if (address >= range.first && address <= range.last) {
                shift = range.shift;
                return Place::Known;
            }
        }
        return Place::Unknown;
    }

    [[noreturn]] void refuse_address(uint32_t address) {
        throw Refused{ "it uses the game's memory at " + hex(address) + ", whose place there isn't known" };
    }

    const ModFunction* find_function(uint32_t us_vram) {
        size_t low = 0, high = std::size(mod_functions);
        while (low < high) {
            const size_t middle = (low + high) / 2;
            if (mod_functions[middle].us_vram <= us_vram) {
                low = middle + 1;
            }
            else {
                high = middle;
            }
        }
        if (low == 0 || us_vram - mod_functions[low - 1].us_vram >= mod_functions[low - 1].size) {
            return nullptr;
        }
        return &mod_functions[low - 1];
    }

    // A function's address as a number: only a function's start is taken for one.
    bool find_function_start(uint32_t address, int32_t& shift) {
        const ModFunction* function = find_function(address);
        if (function == nullptr || function->us_vram != address || function->eu_vram == 0) {
            return false;
        }
        shift = (int32_t)(function->eu_vram - address);
        return true;
    }

    // A function, or somewhere in one with the same instructions.
    uint32_t eu_code(uint32_t us_vram) {
        const ModFunction* function = find_function(us_vram);
        if (function == nullptr || function->eu_vram == 0) {
            throw Refused{ "it uses the game's function at " + hex(us_vram) + ", which isn't there" };
        }
        const uint32_t offset = us_vram - function->us_vram;
        if (offset != 0 && function->code == Code::Different) {
            throw Refused{ "it uses the game's code at " + hex(us_vram) + ", which is different there" };
        }
        return function->eu_vram + offset;
    }

    const ModSection* find_section(uint32_t us_rom) {
        for (const ModSection& section : mod_sections) {
            if (section.us_rom == us_rom) {
                return &section;
            }
        }
        return nullptr;
    }

    // What's known of a register: an address of the game's being built (us, with the US version's numbers, once
    // shift has been added to it; raw until it's been moved to its place there), or with something added to it
    // that isn't known (indexed). Code: a function's address, the same way. Mixed: an address on one path to here
    // and something else on another.
    struct Value {
        enum Kind { Other, Address, Code, Mixed } kind = Other;
        uint32_t us = 0;
        int32_t shift = 0;
        bool raw = false;
        bool indexed = false;
        uint32_t lui = 0; // the lui it's from (its index in the function)
        bool operator==(const Value& o) const {
            return kind == o.kind && ((kind != Address && kind != Code) ||
                (us == o.us && shift == o.shift && raw == o.raw && indexed == o.indexed));
        }
    };

    bool unfinished(const Value& value) {
        return value.kind == Value::Mixed || (value.kind == Value::Address && value.raw);
    }

    Value joined(const Value& a, const Value& b) {
        if (a == b) {
            return a;
        }
        Value value;
        value.kind = (unfinished(a) || unfinished(b)) ? Value::Mixed : Value::Other;
        return value;
    }

    struct Registers {
        bool reached = false;
        bool aside = false; // in code that nothing seems to go to
        Value r[32];
    };

    // One function of a mod: its instructions, with those a relocation fills in (which aren't the game's
    // addresses as numbers) left out.
    class Function {
    public:
        // pointed_at: the addresses in the mod its data points at, which a switch's table is some of.
        Function(std::vector<uint32_t>& words, const std::vector<bool>& relocated, uint32_t vram, const std::set<uint32_t>& pointed_at)
            : words(words), relocated(relocated), vram(vram), pointed_at(pointed_at) {}

        void translate() {
            // A low half that no longer fits needs its lui one higher, for everything built on that lui: try again
            // with it so (once for each lui; they only get higher).
            while (true) {
                const size_t before = higher.size();
                follow();
                if (higher.size() == before) {
                    break;
                }
            }
            for (const auto& [index, low] : lows) {
                words[index] = (words[index] & 0xFFFF0000) | (uint16_t)low;
            }
            for (uint32_t index : higher) {
                words[index] += 1;
            }
        }

    private:
        std::vector<uint32_t>& words;
        const std::vector<bool>& relocated;
        uint32_t vram;
        const std::set<uint32_t>& pointed_at;
        std::set<uint32_t> higher;
        std::map<uint32_t, int32_t> lows; // the instructions' new low halves
        std::vector<Registers> before;
        std::vector<uint32_t> waiting;
        bool lost_switch = false; // there's a switch whose table isn't known
        Registers table;          // as the last such switch left them
        size_t unreached = 0;

        void reach(int64_t index, const Registers& registers) {
            if (index < 0 || index >= (int64_t)words.size()) {
                return; // a jump out of the function: a call that doesn't come back
            }
            Registers& there = before[(size_t)index];
            if (!there.reached) {
                there = registers;
                there.reached = true;
                waiting.push_back((uint32_t)index);
                return;
            }
            if (registers.aside && !there.aside) {
                return;
            }
            bool changed = false;
            for (int i = 1; i < 32; i++) {
                const Value value = joined(there.r[i], registers.r[i]);
                if (!(value == there.r[i])) {
                    there.r[i] = value;
                    changed = true;
                }
            }
            if (changed) {
                waiting.push_back((uint32_t)index);
            }
        }

        struct Jump {
            enum { None, Branch, Always, Call, Return, Table } kind = None;
            bool likely = false; // its delay slot only runs if it's taken
            int64_t target = -1;
        };

        Jump jump_at(size_t index) const {
            Jump jump;
            const uint32_t word = words[index];
            const uint32_t op = word >> 26, rs = (word >> 21) & 31, rt = (word >> 16) & 31;
            const int64_t near_target = (int64_t)index + 1 + (int16_t)word;
            if (op == 0 && (word & 63) == 0x08) {
                jump.kind = rs == 31 ? Jump::Return : Jump::Table;
            }
            else if ((op == 0 && (word & 63) == 0x09) || op == 0x03) {
                jump.kind = Jump::Call;
            }
            else if (op == 0x02) {
                jump.kind = Jump::Always;
                const uint32_t target = ((vram + (uint32_t)index * 4 + 4) & 0xF0000000) | ((word & 0x03FFFFFF) << 2);
                // Relocated, it goes to another function (or its number is the mod's own address, as here).
                jump.target = target >= vram ? (int64_t)((target - vram) / 4) : -1;
            }
            else if (op == 0x01) {
                jump.kind = (rt & 0x10) ? Jump::Call : Jump::Branch; // bltzal and the like: calls
                jump.likely = (rt & 0x02) != 0;
                jump.target = near_target;
            }
            else if ((op >= 0x04 && op <= 0x07) || (op >= 0x14 && op <= 0x17)) {
                jump.kind = (op == 0x04 && rs == rt) ? Jump::Always : Jump::Branch;
                jump.likely = op >= 0x14;
                jump.target = near_target;
            }
            else if (op == 0x11 && rs == 0x08) {
                jump.kind = Jump::Branch;
                jump.likely = (rt & 0x02) != 0;
                jump.target = near_target;
            }
            return jump;
        }

        // Something still to follow: then what nothing seems to go to. With a switch whose table isn't known, that's
        // where it goes. Without, it's code that never runs (compilers leave some), or is gone to from outside: it's
        // followed on its own, with nothing known.
        bool more() {
            for (; waiting.empty() && unreached < words.size(); unreached++) {
                if (!before[unreached].reached && words[unreached] != 0) {
                    Registers registers = table;
                    registers.aside = !lost_switch;
                    reach(unreached, registers);
                }
            }
            return !waiting.empty();
        }

        void follow() {
            unreached = 0;
            lost_switch = false;
            before.assign(words.size(), {});
            waiting.clear();
            reach(0, {});
            table = {};
            while (more()) {
                const uint32_t index = waiting.back();
                waiting.pop_back();
                Registers registers = before[index];
                step(index, registers, false);
                const Jump jump = jump_at(index);
                const Jump from = index > 0 ? jump_at(index - 1) : Jump{};
                switch (from.kind) { // with one before it, this is its delay slot
                    case Jump::None:
                        reach((int64_t)index + 1, registers);
                        if (jump.likely) {
                            reach((int64_t)index + 2, registers);
                        }
                        break;
                    case Jump::Branch:
                        reach(from.target, registers);
                        if (!from.likely) {
                            reach((int64_t)index + 1, registers);
                        }
                        break;
                    case Jump::Always:
                        reach(from.target, registers);
                        break;
                    case Jump::Call:
                        for (int i = 1; i < 32; i++) {
                            if (i <= 15 || i == 24 || i == 25 || i == 31) { // what a function called can change
                                registers.r[i] = {};
                            }
                        }
                        reach((int64_t)index + 1, registers);
                        break;
                    case Jump::Return:
                        break;
                    case Jump::Table:
                        lost_switch = true;
                        table = registers;
                        // A switch: to the places in here that the mod's data points at.
                        for (auto it = pointed_at.lower_bound(vram); it != pointed_at.end() && *it < vram + words.size() * 4; ++it) {
                            reach((*it - vram) / 4, registers);
                            lost_switch = false;
                        }
                        break;
                }
            }
            lows.clear();
            const size_t luis = higher.size();
            for (uint32_t index = 0; index < words.size() && higher.size() == luis; index++) {
                if (before[index].reached) {
                    Registers registers = before[index];
                    step(index, registers, true);
                }
            }
        }

        // The low half of an instruction that adds it to value, for the address they make there.
        void set_low(uint32_t index, const Value& value, int32_t low, int32_t shift, int32_t least, int32_t most) {
            const int32_t moved = low + shift - value.shift;
            if (moved < least || moved > most) {
                if (value.raw && moved > most && higher.insert(value.lui).second) {
                    return; // again, with the lui one higher
                }
                throw Refused{ "it builds the address " + hex(value.us + (uint32_t)low) + " in a way that can't be moved" };
            }
            if (moved != low) {
                lows[index] = moved;
            }
        }

        // The instruction at index: what it leaves in the registers, and with final its new low half.
        void step(uint32_t index, Registers& registers, bool final) {
            const uint32_t word = words[index];
            const uint32_t op = word >> 26, rs = (word >> 21) & 31, rt = (word >> 16) & 31, rd = (word >> 11) & 31;
            const int32_t low = (int16_t)word;
            Value* r = registers.r;
            const Value a = r[rs], b = r[rt];
            auto set = [&](uint32_t reg, const Value& value) {
                if (reg != 0) {
                    r[reg] = value;
                }
            };
            Value mixed;
            mixed.kind = Value::Mixed;
            const Value other;

            if (op == 0x0F) { // lui
                Value value;
                const uint32_t us = word << 16;
                if (!relocated[index] && us >= data_start && us < memory_end) {
                    value.kind = Value::Address;
                    value.us = us;
                    value.raw = true;
                    value.shift = higher.count(index) ? 0x10000 : 0;
                    value.lui = index;
                }
                else if (!relocated[index] && find_function(us) != nullptr) {
                    value.kind = Value::Code;
                    value.us = us;
                    value.raw = true;
                    value.shift = higher.count(index) ? 0x10000 : 0;
                    value.lui = index;
                }
                set(rt, value);
            }
            else if (op == 0x08 || op == 0x09 || op == 0x0D) { // addi, addiu, ori
                const bool is_or = op == 0x0D;
                if (!relocated[index] && a.kind == Value::Code) {
                    const int32_t added = is_or ? (int32_t)(word & 0xFFFF) : low;
                    const uint32_t us = a.us + (uint32_t)added;
                    int32_t shift = 0;
                    if (final && find_function_start(us, shift)) {
                        set_low(index, a, added, shift, is_or ? 0 : -0x8000, is_or ? 0xFFFF : 0x7FFF);
                    }
                    else if (final && a.shift != 0) {
                        refuse_address(us);
                    }
                    set(rt, other);
                    return;
                }
                if (relocated[index] || a.kind == Value::Other || (is_or && (a.kind != Value::Address || !a.raw || (a.us & 0xFFFF) != 0))) {
                    set(rt, (is_or && unfinished(a)) ? mixed : other);
                    return;
                }
                if (a.kind == Value::Mixed) {
                    set(rt, mixed);
                    return;
                }
                const int32_t added = is_or ? (int32_t)(word & 0xFFFF) : low;
                Value value = a;
                value.us += (uint32_t)added;
                int32_t shift = 0;
                switch (find_data(value.us, shift)) {
                    case Place::Known:
                        if (a.raw || !a.indexed) {
                            if (final) {
                                set_low(index, a, added, shift, is_or ? 0 : -0x8000, is_or ? 0xFFFF : 0x7FFF);
                            }
                            value.shift = shift;
                            value.raw = false;
                        }
                        break;
                    case Place::Unknown:
                        // Past the game's data, a number that only looks like an address (a colour, say).
                        if (a.raw && (value.us < data_end || a.shift != 0)) {
                            if (final) {
                                refuse_address(value.us);
                            }
                        }
                        else if (a.raw) {
                            value = other;
                        }
                        break;
                    case Place::Elsewhere:
                        break;
                }
                set(rt, value);
            }
            else if (op == 0) {
                const uint32_t function = word & 63;
                if (function == 0x20 || function == 0x21 || function == 0x25 || function == 0x23) { // add, addu, or, subu
                    const bool minus = function == 0x23;
                    if (rt == 0) {
                        set(rd, a);
                    }
                    else if (rs == 0 && !minus) {
                        set(rd, b);
                    }
                    else if (function != 0x25 && a.kind == Value::Address && !unfinished(b) && (minus || b.kind == Value::Other)) {
                        Value value = a;
                        value.indexed = true;
                        set(rd, (minus && b.kind == Value::Address) ? other : value);
                    }
                    else if (function != 0x25 && !minus && b.kind == Value::Address && a.kind == Value::Other) {
                        Value value = b;
                        value.indexed = true;
                        set(rd, value);
                    }
                    else {
                        set(rd, (unfinished(a) || unfinished(b)) ? mixed : other);
                    }
                }
                else if (function == 0x0A || function == 0x0B) { // movz, movn: moves it, or doesn't
                    set(rd, joined(r[rd], a));
                }
                else {
                    set(rd, (unfinished(a) || unfinished(b)) ? mixed : other);
                }
            }
            else if (op >= 0x20 && op != 0x2F) { // loads and stores (cache aside)
                const bool store = (op >= 0x28 && op <= 0x2E) || op >= 0x38;
                const bool general = op <= 0x2E || op == 0x30 || op == 0x38; // of a register here, not the FPU's
                if (final && store && general && b.kind == Value::Address && b.raw) {
                    refuse_address(b.us);
                }
                if (!relocated[index] && a.kind == Value::Mixed) {
                    if (final) {
                        throw Refused{ "its code at " + hex(vram + index * 4) + " can't be followed" };
                    }
                }
                else if (!relocated[index] && a.kind == Value::Address && final) {
                    const uint32_t us = a.us + (uint32_t)low;
                    int32_t shift = 0;
                    const Place place = find_data(us, shift);
                    if (place == Place::Known && (a.raw || !a.indexed)) {
                        set_low(index, a, low, shift, -0x8000, 0x7FFF);
                    }
                    else if (a.raw && (place == Place::Unknown || a.shift != 0)) {
                        refuse_address(us);
                    }
                }
                if (general && (!store || op == 0x38)) {
                    set(rt, other);
                }
            }
            else if (op == 0x10 || op == 0x11 || op == 0x12) {
                if (rs < 4) { // from the coprocessor's registers
                    set(rt, other);
                }
            }
            else if (op >= 0x0A && op <= 0x0E) { // slti, sltiu, andi, xori
                set(rt, unfinished(a) ? mixed : other);
            }
        }
    };

    // The mod's symbol file, read in order and changed in place.
    class Symbols {
    public:
        explicit Symbols(std::vector<char>& data) : data(data) {}

        uint32_t get(size_t at) const {
            if (at + 4 > data.size()) {
                throw Refused{ "its symbol file is cut short" };
            }
            uint32_t value;
            std::memcpy(&value, data.data() + at, 4);
            return value;
        }
        void put(size_t at, uint32_t value) {
            get(at);
            std::memcpy(data.data() + at, &value, 4);
        }

    private:
        std::vector<char>& data;
    };

    uint32_t read_word(const std::vector<char>& binary, size_t at) {
        if (at + 4 > binary.size()) {
            throw Refused{ "its code is cut short" };
        }
        const auto* bytes = reinterpret_cast<const uint8_t*>(binary.data() + at);
        return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | bytes[3];
    }

    void write_word(std::vector<char>& binary, size_t at, uint32_t word) {
        for (int i = 0; i < 4; i++) {
            binary[at + i] = (char)(word >> (24 - 8 * i));
        }
    }

    void translate_section(std::vector<char>& binary, uint32_t rom, uint32_t vram, uint32_t size,
        const std::vector<std::pair<uint32_t, uint32_t>>& functions, const std::set<uint32_t>& relocated,
        const std::set<uint32_t>& pointed_at)
    {
        std::vector<bool> code(size / 4, false);
        for (const auto& [offset, length] : functions) {
            std::vector<uint32_t> words(length / 4);
            std::vector<bool> filled(length / 4);
            for (size_t i = 0; i < words.size(); i++) {
                words[i] = read_word(binary, rom + offset + i * 4);
                filled[i] = relocated.count(offset + (uint32_t)i * 4) != 0;
                if (offset / 4 + i < code.size()) {
                    code[offset / 4 + i] = true;
                }
            }
            Function(words, filled, vram + offset, pointed_at).translate();
            for (size_t i = 0; i < words.size(); i++) {
                write_word(binary, rom + offset + i * 4, words[i]);
            }
        }
        // Between the functions, padding; in a section of data, its words.
        for (size_t i = 0; functions.empty() && i < code.size(); i++) {
            const uint32_t word = read_word(binary, rom + i * 4);
            int32_t shift = 0;
            if (relocated.count((uint32_t)i * 4) == 0 && find_data(word, shift) == Place::Known) {
                write_word(binary, rom + i * 4, word + (uint32_t)shift);
            }
        }
    }

    void translate(std::vector<char>& symbols, std::vector<char>& binary) {
        Symbols file(symbols);
        if (symbols.size() < 12 || std::memcmp(symbols.data(), "N64RSYMS", 8) != 0 || file.get(8) != 1) {
            throw Refused{ "its symbol file is of another version" };
        }
        // The counts: sections, dependencies, imports, dependency events, replacements, exports, callbacks,
        // events, hooks, then the size of the strings.
        uint32_t counts[10];
        for (int i = 0; i < 10; i++) {
            counts[i] = file.get(12 + (size_t)i * 4);
        }
        const size_t sections = 12 + 40 + (size_t)counts[9];
        constexpr uint32_t type_32 = 2; // N64Recomp::RelocType::R_MIPS_32: a whole address
        std::set<uint32_t> pointed_at;
        size_t at = sections;
        for (uint32_t section = 0; section < counts[0]; section++) {
            const uint32_t rom = file.get(at + 4), function_count = file.get(at + 20), relocation_count = file.get(at + 24);
            at += 28 + (size_t)function_count * 8;
            for (uint32_t i = 0; i < relocation_count; i++, at += 16) {
                if (file.get(at + 4) == type_32) {
                    pointed_at.insert(read_word(binary, (size_t)rom + file.get(at)));
                }
            }
        }
        at = sections;
        for (uint32_t section = 0; section < counts[0]; section++) {
            const uint32_t rom = file.get(at + 4), vram = file.get(at + 8), size = file.get(at + 12);
            const uint32_t function_count = file.get(at + 20), relocation_count = file.get(at + 24);
            at += 28;
            std::vector<std::pair<uint32_t, uint32_t>> functions;
            for (uint32_t i = 0; i < function_count; i++, at += 8) {
                functions.emplace_back(file.get(at), file.get(at + 4));
            }
            std::set<uint32_t> relocated;
            for (uint32_t i = 0; i < relocation_count; i++, at += 16) {
                relocated.insert(file.get(at) & ~3u);
                // The mod's own sections (the top bit), and the runtime's imports and events, aren't the game's.
                if (const ModSection* game = find_section(file.get(at + 12))) {
                    file.put(at + 8, eu_code(game->us_vram + file.get(at + 8)) - game->eu_vram);
                    file.put(at + 12, game->eu_rom);
                }
            }
            translate_section(binary, rom, vram, size, functions, relocated, pointed_at);
        }
        at += (size_t)counts[1] * 12 + (size_t)counts[2] * 12 + (size_t)counts[3] * 12;
        auto place = [&](size_t entry, bool replaces) {
            const uint32_t us_vram = file.get(entry + 8);
            if (const ModSection* game = find_section(file.get(entry + 4))) {
                const uint32_t eu_vram = eu_code(us_vram);
                if (replaces && find_function(us_vram)->code == Code::Different) {
                    throw Refused{ "it replaces the game's function at " + hex(us_vram) + ", which is different there" };
                }
                file.put(entry + 4, game->eu_rom);
                file.put(entry + 8, eu_vram);
            }
        };
        for (uint32_t i = 0; i < counts[4]; i++, at += 16) {
            place(at, true);
        }
        at += (size_t)counts[5] * 12 + (size_t)counts[6] * 8 + (size_t)counts[7] * 8;
        for (uint32_t i = 0; i < counts[8]; i++, at += 16) {
            place(at, false);
        }
    }
}

void conker::register_eu_mods() {
    recomp::mods::set_mod_code_translator([](std::vector<char>& symbols, std::vector<char>& binary) -> std::string {
        if (!conker::eu_version()) {
            return {};
        }
        try {
            translate(symbols, binary);
        }
        catch (const Refused& refused) {
            return refused.why;
        }
        return {};
    });
}
