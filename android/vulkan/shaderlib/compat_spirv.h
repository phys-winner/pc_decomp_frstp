/* Offline lowering of instructions whose validation rules changed after SPIR-V 1.3.
 * Scalar-bool vector selects become equivalent vector-bool selects. NonWritable on a Private
 * constant array is redundant (and illegal before 1.4); storage-image/buffer decorations stay. */
#pragma once
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <vector>

inline void lower_compat_spirv(std::vector<uint32_t>& code) {
    std::unordered_map<uint32_t, uint32_t> widths, values;
    std::unordered_set<uint32_t> private_variables;
    std::array<uint32_t, 5> bool_vectors{};
    uint32_t boolean = 0;
    for (size_t at = 5; at < code.size(); at += code[at] >> 16) {
        auto* p = code.data() + at;
        uint32_t op = p[0] & 65535, n = p[0] >> 16;
        if (op == 20) boolean = p[1];
        if (op == 23) {
            widths[p[1]] = p[3];
            if (p[2] == boolean && p[3] <= 4) bool_vectors[p[3]] = p[1];
        }
        if (n >= 3 && (p[1] == boolean || widths.count(p[1]))) values[p[2]] = p[1];
        if (op == 59 && n >= 4 && p[3] == 6) private_variables.insert(p[2]);
    }
    std::array<bool, 5> needed{};
    for (size_t at = 5; at < code.size(); at += code[at] >> 16) {
        auto* p = code.data() + at;
        if ((p[0] & 65535) == 169 && widths.count(p[1]) && values[p[3]] == boolean)
            needed[widths[p[1]]] = true;
    }
    uint32_t next = code[3];
    std::vector<uint32_t> declarations;
    for (uint32_t n = 2; n <= 4; ++n) if (needed[n] && !bool_vectors[n]) {
        bool_vectors[n] = next++;
        declarations.insert(declarations.end(), {4u << 16 | 23u, bool_vectors[n], boolean, n});
    }
    std::vector<uint32_t> out(code.begin(), code.begin() + 5);
    for (size_t at = 5; at < code.size();) {
        auto* p = code.data() + at;
        uint32_t op = p[0] & 65535, n = p[0] >> 16;
        at += n;
        if (op == 71 && n == 3 && p[2] == 24 && private_variables.count(p[1])) continue;
        if (op == 54 && !declarations.empty()) {
            out.insert(out.end(), declarations.begin(), declarations.end()); declarations.clear();
        }
        if (op == 169 && widths.count(p[1]) && values[p[3]] == boolean) {
            uint32_t width = widths[p[1]], condition = next++;
            out.insert(out.end(), {(3 + width) << 16 | 80u, bool_vectors[width], condition});
            for (uint32_t i = 0; i < width; ++i) out.push_back(p[3]);
            out.insert(out.end(), p, p + n);
            out[out.size() - n + 3] = condition;
        } else out.insert(out.end(), p, p + n);
    }
    out[3] = next;
    code.swap(out);
}
