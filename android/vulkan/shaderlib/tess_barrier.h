#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace rdvk {
/* A control-point passthrough followed by a patch-constant phase does not need
 * an output barrier when the latter never reads outputs and writes different
 * output variables. Stage completion still orders all writes before TES reads.
 * Keep barriers for shared reads, overlapping writes, entry-point loops, pointer escapes,
 * atomics, image writes, and non-output memory classes. */
inline unsigned elide_unused_tess_barriers(std::vector<uint32_t>& code) {
    if (code.size() < 5 || code[0] != 0x07230203) return 0;
    struct Summary {
        bool reads = false, unsafe = false;
        std::unordered_set<uint32_t> writes;
        void merge(const Summary& s) { reads |= s.reads; unsafe |= s.unsafe; writes.insert(s.writes.begin(), s.writes.end()); }
    };
    std::vector<size_t> offsets;
    std::unordered_map<uint32_t, uint32_t> pointer_types, storage, roots, constants;
    std::unordered_map<uint32_t, std::vector<size_t>> functions;
    uint32_t entry = 0, current = 0;
    for (size_t at = 5; at < code.size();) {
        uint32_t len = code[at] >> 16, op = code[at] & 65535;
        if (!len || len > code.size() - at) return 0;
        offsets.push_back(at);
        const uint32_t* p = code.data() + at;
        if (op == 15 && len >= 4 && p[1] == 1) entry = p[2];
        if (op == 32 && len == 4) {
            if (p[2] == 4) return 0; // Workgroup storage
            pointer_types[p[1]] = p[2];
        }
        if (op == 43 && len == 4) constants[p[2]] = p[3];
        if (op == 54 && len >= 3) current = p[2];
        if (current) functions[current].push_back(at);
        if (op == 56) current = 0;
        if (op == 99 || op == 225 || (op >= 227 && op <= 242)) return 0;
        at += len;
    }
    if (!entry || !functions.count(entry)) return 0;
    for (size_t at : offsets) {
        const uint32_t* p = code.data() + at;
        uint32_t len = p[0] >> 16, op = p[0] & 65535;
        if (len >= 3 && pointer_types.count(p[1])) storage[p[2]] = pointer_types[p[1]];
        if (op == 59 && len >= 4) roots[p[2]] = p[2];
        if ((op == 65 || op == 66 || op == 83) && len >= 4) roots[p[2]] = roots[p[3]];
    }
    bool invalid_store = false;
    for (size_t at : offsets) {
        const uint32_t* p = code.data() + at;
        if ((p[0] & 65535) == 62 && (!storage.count(p[1]) ||
            (storage[p[1]] != 3 && storage[p[1]] != 6 && storage[p[1]] != 7))) invalid_store = true;
        if ((p[0] & 65535) == 63 || (p[0] & 65535) == 64) invalid_store = true;
    }
    if (invalid_store) return 0;
    std::unordered_map<uint32_t, Summary> cached;
    std::unordered_set<uint32_t> active;
    std::function<Summary(uint32_t)> summarize;
    auto instruction = [&](size_t at) {
        const uint32_t* p = code.data() + at;
        uint32_t op = p[0] & 65535;
        Summary s;
        if (op == 61) {
            if (!storage.count(p[3])) s.unsafe = true;
            else if (storage[p[3]] == 3) s.reads = true;
        }
        if (op == 62 && storage[p[1]] == 3) {
            uint32_t root = roots[p[1]];
            if (!root) s.unsafe = true;
            else s.writes.insert(root);
        }
        if (op == 57) s.merge(summarize(p[3]));
        return s;
    };
    summarize = [&](uint32_t function) {
        auto found = cached.find(function);
        if (found != cached.end()) return found->second;
        Summary s;
        if (!functions.count(function) || !active.insert(function).second) { s.unsafe = true; return s; }
        for (size_t at : functions[function]) s.merge(instruction(at));
        active.erase(function);
        cached.emplace(function, s);
        return s;
    };
    const auto& body = functions[entry];
    for (size_t at : body) if ((code[at] & 65535) == 246) return 0;
    std::unordered_set<size_t> remove;
    for (size_t index = 0; index < body.size(); ++index) {
        size_t at = body[index];
        const uint32_t* p = code.data() + at;
        if ((p[0] & 65535) != 224 || (p[0] >> 16) != 4 || !constants.count(p[1]) || !constants.count(p[2]) ||
            !constants.count(p[3]) || constants[p[1]] != 2 || constants[p[2]] != 2 ||
            (constants[p[3]] & 0x1fc0u) != 0x1000u) continue;
        Summary before, after;
        for (size_t j = 0; j < index; ++j) before.merge(instruction(body[j]));
        for (size_t j = index + 1; j < body.size(); ++j) after.merge(instruction(body[j]));
        if (before.unsafe || after.unsafe || after.reads) continue;
        bool overlap = false;
        for (uint32_t root : before.writes) overlap |= after.writes.count(root) != 0;
        if (!overlap) remove.insert(at);
    }
    if (remove.empty()) return 0;
    std::vector<uint32_t> result(code.begin(), code.begin() + 5);
    for (size_t at : offsets) if (!remove.count(at))
        result.insert(result.end(), code.begin() + at, code.begin() + at + (code[at] >> 16));
    code = std::move(result);
    return unsigned(remove.size());
}
} // namespace rdvk
