#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace rdvk {
/* Represent a tessellation register bank [control point][register] as one
 * [control point] variable per location. This preserves the Vulkan interface
 * and avoids nested interface arrays miscompiled by mobile drivers. Dynamic
 * register indexing and whole-bank pointer uses are deliberately left alone. */
inline unsigned flatten_tess_interfaces(std::vector<uint32_t>& code, uint32_t model) {
    if (model != 1 && model != 2) return 0;
    unsigned flattened = 0;
    for (;;) {
        using Words = std::vector<uint32_t>;
        std::vector<Words> ins;
        if (code.size() < 5 || code[0] != 0x07230203) return flattened;
        for (size_t at = 5; at < code.size();) {
            uint32_t len = code[at] >> 16;
            if (!len || len > code.size() - at) return flattened;
            ins.emplace_back(code.begin() + at, code.begin() + at + len);
            at += len;
        }
        std::unordered_map<uint32_t, Words> types;
        std::unordered_map<uint32_t, uint32_t> constants, locations;
        std::unordered_set<uint32_t> excluded;
        for (const auto& i : ins) {
            uint32_t op = i[0] & 65535;
            if (op >= 19 && op <= 33 && i.size() >= 2) types[i[1]] = i;
            if (op == 43 && i.size() == 4) constants[i[2]] = i[3];
            if (op == 71 && i.size() >= 3) {
                if (i[2] == 30 && i.size() == 4) locations[i[1]] = i[3];
                if (i[2] == 15 || i[2] == 11) excluded.insert(i[1]); // Patch / BuiltIn
            }
        }
        uint32_t variable = 0, element = 0, control_points = 0, slots = 0;
        const uint32_t storage = model == 1 ? 3 : 1;
        for (const auto& v : ins) {
            if ((v[0] & 65535) != 59 || v.size() != 4 || v[3] != storage ||
                !locations.count(v[2]) || excluded.count(v[2])) continue;
            auto pointer = types.find(v[1]);
            if (pointer == types.end() || pointer->second.size() != 4 || (pointer->second[0] & 65535) != 32) continue;
            auto outer = types.find(pointer->second[3]);
            if (outer == types.end() || outer->second.size() != 4 || (outer->second[0] & 65535) != 28) continue;
            auto inner = types.find(outer->second[2]);
            if (inner == types.end() || inner->second.size() != 4 || (inner->second[0] & 65535) != 28) continue;
            auto vector = types.find(inner->second[2]);
            if (vector == types.end() || vector->second.size() != 4 || (vector->second[0] & 65535) != 23 ||
                vector->second[3] < 2 || vector->second[3] > 4) continue;
            auto scalar = types.find(vector->second[2]);
            if (scalar == types.end() || scalar->second.size() < 3 || scalar->second[2] != 32 ||
                ((scalar->second[0] & 65535) != 21 && (scalar->second[0] & 65535) != 22)) continue;
            auto count = constants.find(inner->second[3]);
            if (count == constants.end() || count->second < 2 || count->second > 32) continue;
            bool safe = true;
            for (const auto& i : ins) {
                uint32_t op = i[0] & 65535;
                if ((op == 65 || op == 66) && i.size() >= 4 && i[3] == v[2]) {
                    auto index = i.size() >= 6 ? constants.find(i[5]) : constants.end();
                    if (index == constants.end() || index->second >= count->second) safe = false;
                }
                if ((op == 61 && i.size() >= 4 && i[3] == v[2]) ||
                    ((op == 62 || op == 63 || op == 64) && i.size() >= 2 && i[1] == v[2]) ||
                    ((op == 63 || op == 64) && i.size() >= 3 && i[2] == v[2]) ||
                    (op == 83 && i.size() >= 4 && i[3] == v[2])) safe = false;
                if ((op == 57 || op == 169 || op == 245) && i.size() > 3 &&
                    std::find(i.begin() + 3, i.end(), v[2]) != i.end()) safe = false;
            }
            if (!safe) continue;
            variable = v[2]; element = inner->second[2]; control_points = outer->second[3]; slots = count->second;
            break;
        }
        if (!variable) return flattened;
        uint32_t next = code[3], array = next++, pointer = next++, first = next;
        next += slots;
        Words result(code.begin(), code.begin() + 5);
        auto append = [&](const Words& i) { result.insert(result.end(), i.begin(), i.end()); };
        for (auto i : ins) {
            uint32_t op = i[0] & 65535;
            if (op == 5 && i[1] == variable) continue;
            if (op == 71 && i[1] == variable) {
                for (uint32_t slot = 0; slot < slots; ++slot) {
                    auto d = i; d[1] = first + slot;
                    if (d[2] == 30) d[3] += slot;
                    append(d);
                }
                continue;
            }
            if (op == 59 && i[2] == variable) {
                append({(4u << 16) | 28u, array, element, control_points});
                append({(4u << 16) | 32u, pointer, storage, array});
                for (uint32_t slot = 0; slot < slots; ++slot) append({(4u << 16) | 59u, pointer, first + slot, storage});
                continue;
            }
            if (op == 15) {
                size_t start = 3;
                while (start < i.size()) {
                    uint32_t w = i[start++];
                    if (!(w & 255) || !(w & 65280) || !(w & 16711680) || !(w & 4278190080u)) break;
                }
                auto at = std::find(i.begin() + start, i.end(), variable);
                if (at != i.end()) {
                    size_t offset = size_t(at - i.begin());
                    i.erase(at);
                    for (uint32_t slot = 0; slot < slots; ++slot) i.insert(i.begin() + offset + slot, first + slot);
                    i[0] = (uint32_t(i.size()) << 16) | op;
                }
            }
            if ((op == 65 || op == 66) && i.size() >= 6 && i[3] == variable) {
                i[3] = first + constants.at(i[5]);
                i.erase(i.begin() + 5);
                i[0] = (uint32_t(i.size()) << 16) | op;
            }
            append(i);
        }
        result[3] = next;
        code = std::move(result);
        ++flattened;
    }
}
} // namespace rdvk
