// SPDX-License-Identifier: GPL-3.0-only
// (2026-12-24, TURBO11) The translated shaders made leaner on their way to the driver, their results the same.
//
// The translator (eden/) is pinned: what it writes is what the kept programs are named by. This works on the finished SPIR-V, where the driver is given it.
//
// kPointers (GM1): a load through a pointer comes as a function that tests the address against every storage buffer the stage has, 2 to 70 of them, and looks it
//   up in guest memory's page table only if none holds it (spirv_emit_context.cpp DefineGlobalMemoryFunctions). The console's GPU just loads. The driver
//   writes the function out at every call: a vertex shader that reads the ambient light's probes (8 probes, 72 loads) came to 45,806 instructions, 218 KB, for an
//   instruction cache of 32 KB, and a draw of a few triangles took 0.2 ms (the guard room's broken pots). ~2,700 of the game's programs have such a
//   stage, the mesh fallback's and the culling's among them. Here the function's body is the page table alone. The page of an address is the memory the
//   storage buffer lies in (gpu_buffer_bind binds the same import the table names), so the bytes are the same ones. An entry that maps nothing leads to a page of
//   zeros, as a miss read 0 before, and entry kMiss, past the table's windows, is one for good: no branch is left (vk_memory.cpp memory_guest_pages).
// kOwnBuffer (GM2): the pixel shaders' lights: the address is one storage buffer's own plus an offset, and the function above looked for that buffer again
//   at each of the five loads a light: read from it at once.
// kSigns (SL1): a sign flipped or dropped with a bit operation, 200-300 a lit pixel shader: as the float instruction, which the GPU has for free.
// kPerspective (SL2): an attribute times 1/w, times w: the attribute.
//
// Only pixel shaders' arithmetic is touched: a vertex position stays bit for bit what it was, so that a scene drawn twice (depth first) meets itself.
// Rules only, no Vulkan
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace spirv_lean {

enum Pass : uint32_t { kPointers = 1, kOwnBuffer = 2, kSigns = 4, kPerspective = 8, kAll = 15 };
constexpr uint32_t kVersion = 2;           // (counted up with every change of what comes out: the pipelines kept on the disk are made for it. 2: TW1)
constexpr uint32_t kKept = 1;              // (LK1: the version before, whose kept pipelines still stand but for the programs vk_progcache.cpp spirv_lean_changed names)
constexpr uint32_t kPushOffset = 48;       // (emit_spirv.h GUEST_PAGES_PUSH_OFFSET)
constexpr uint32_t kPushRecords = 72;      // (its MESH_FALLBACK_RECORDS_PUSH_OFFSET)
constexpr uint32_t kLow = 4, kHigh = 0xf;  // (page_table_census.h kPageWindows, in steps of 4 GB: two from kLow, one at kHigh. TW1: 0x7f was the PC's)
constexpr uint32_t kMiss = 3u << 20;       // (its kPageTableEntries: the entry after the last window's)

struct Info {
    uint32_t done = 0;                     // (the passes that changed something)
    int loads = 0, tests = 0;              // (GM1: functions made anew; the buffers they tested)
    int own = 0, left = 0;                 // (GM2: a pixel shader's loads that read their buffer; the others)
    int signs = 0, perspective = 0;        // (SL1, SL2)
    int dropped = 0;                       // (functions nothing calls any more, left out)
};

namespace detail {
enum Op : uint32_t {
    kName = 5, kExtInstImport = 11, kExtInst = 12, kMemoryModel = 14, kEntryPoint = 15, kTypeBool = 20, kTypeInt = 21, kTypeFloat = 22, kTypeVector = 23,
    kTypeArray = 28, kTypeRuntimeArray = 29, kTypeStruct = 30, kTypePointer = 32, kTypeFunction = 33, kConstant = 43, kFunction = 54, kParameter = 55,
    kFunctionEnd = 56, kCall = 57, kVariable = 59, kLoad = 61, kStore = 62, kAccessChain = 65, kArrayLength = 68, kDecorate = 71, kMemberDecorate = 72,
    kConstruct = 80, kExtract = 81, kCopyObject = 83, kConvertFToU = 109, kConvertFToS = 110, kUConvert = 113, kFConvert = 115, kConvertUToPtr = 120,
    kBitcast = 124, kFNegate = 127, kIAdd = 128, kFAdd = 129, kISub = 130, kFSub = 131, kFMul = 133, kFDiv = 136, kIAddCarry = 149, kIsNan = 156, kIsInf = 157,
    kLogicalOr = 166, kSelect = 169, kIEqual = 170, kULessThan = 176, kFOrdEqual = 180, kFUnordGreaterThanEqual = 191, kShr = 194, kShl = 196, kOr = 197, kXor = 198,
    kAnd = 199, kAtomicFirst = 227, kAtomicLast = 242, kLabel = 248, kReturnValue = 254, kAtomicFAdd = 6035
};
constexpr uint32_t kPushConstantClass = 9, kPhysicalStorageBuffer = 5349, kPhysicalStorageBuffer64 = 5348, kFragmentModel = 4, kComputeModel = 5;

struct Fn { size_t begin, end; uint32_t id, type, param, bytes; int tests; bool helper, called; };
struct Tested { uint32_t cbuf, offset, buffer, element; };   // (GM2: binding + 1, byte offset; the buffer's variable, its element's pointer type)
struct Physical { uint32_t type, block, member; };
} // namespace detail

/// What a rewrite works in, kept by the thread from one to the next: no new blocks for every module
struct Scratch {
    std::vector<uint32_t> def, binding, stride, fn_of, member48, deco, types, body, aligns;
    std::vector<uint8_t> member72, other, gone;
    std::vector<detail::Fn> fns;
    std::vector<std::pair<uint32_t, uint32_t>> c32, fresh32;
    std::vector<detail::Physical> physicals;
    std::vector<std::vector<uint32_t>> bodies;
    std::vector<std::vector<detail::Tested>> tested;
    std::vector<size_t> todo;
};

namespace detail {
struct Module {
    Scratch& s;
    const uint32_t* w = nullptr;
    size_t n = 0;
    uint32_t bound = 0;
    std::vector<uint32_t>& def = s.def;                 // (by id: where its instruction is; 0: not one kept here)
    std::vector<uint32_t>&binding = s.binding, &stride = s.stride;     // (by id: a variable's binding + 1, an array's stride)
    uint32_t model = ~0u, glsl = 0, frag_coord = 0;
    uint32_t t_bool = 0, t_u32 = 0, t_u64 = 0, t_f32 = 0, t_v2 = 0, t_v4 = 0, p_push_u64 = 0, push_var = 0, push_member = ~0u;
    bool physical = false, fallback = false;   // (fallback: the mesh fallback's compute stage: it pushes its records' address)
    size_t first_type = 0, first_fn = 0;
    std::vector<Fn>& fns = s.fns;
    std::vector<uint32_t>& fn_of = s.fn_of;               // (by id: the function's place in fns + 1)
    std::vector<std::pair<uint32_t, uint32_t>>& c32 = s.c32;   // (32-bit unsigned constants: value, id)
    explicit Module(Scratch& scratch_) : s(scratch_) {}

    uint32_t op(size_t i) const { return w[i] & 0xffff; }
    size_t len(size_t i) const { return w[i] >> 16; }
    const uint32_t* of(uint32_t id, uint32_t o) const {   // (the instruction that makes id, where it is an o)
        const uint32_t at = id < def.size() ? def[id] : 0;
        return at && (w[at] & 0xffff) == o ? w + at : nullptr;
    }
    bool value(uint32_t id, uint32_t& v) const {          // (a 32-bit constant's)
        const uint32_t* c = of(id, kConstant);
        if (!c || (c[0] >> 16) != 4) return false;
        return v = c[3], true;
    }
    bool parse() {
        if (n < 6 || w[0] != 0x07230203 || w[2] || !w[3] || w[3] > (1u << 24)) return false;   // (w[2]: whose module; the translator's says 0)
        bound = w[3];
        def.assign(bound, 0), binding.assign(bound, 0), stride.assign(bound, 0), fn_of.assign(bound, 0), fns.clear(), c32.clear();
        auto& member48 = s.member48;
        auto& member72 = s.member72;
        member48.assign(bound, ~0u), member72.assign(bound, 0);
        const auto ok = [&](uint32_t id) { return id < bound; };
        for (size_t i = 5; i < n; i += len(i)) {
            const size_t l = len(i);
            if (!l || i + l > n) return false;
            const uint32_t* a = w + i + 1;
            const uint32_t o = op(i);
            if (!first_type && ((o >= 19 && o <= 39) || (o >= 41 && o <= 52) || o == kVariable || o == 1)) first_type = i;
            if (o == kFunction) {
                first_fn = i;
                break;
            }
            switch (o) {
            case kExtInstImport:
                if (l >= 6 && !std::strncmp((const char*)(a + 1), "GLSL.std.450", 13)) glsl = a[0];
                break;
            case kEntryPoint:
                if (model != ~0u) return false;   // (one entry point, as the translator writes)
                model = a[0];
                break;
            case kMemoryModel: physical = a[0] == kPhysicalStorageBuffer64; break;
            case kDecorate:
                if (!ok(a[0])) return false;
                if (l == 4 && a[1] == 33) binding[a[0]] = a[2] + 1;
                if (l == 4 && a[1] == 6) stride[a[0]] = a[2];
                if (l == 4 && a[1] == 11 && a[2] == 15) frag_coord = a[0];
                break;
            case kMemberDecorate:
                if (!ok(a[0])) return false;
                if (l == 5 && a[2] == 35 && a[3] == kPushOffset) member48[a[0]] = a[1];
                if (l == 5 && a[2] == 35 && a[3] == kPushRecords) member72[a[0]] = 1;
                break;
            case kTypeBool: t_bool = a[0]; break;
            case kTypeInt:
                if (a[1] == 32 && !a[2]) t_u32 = a[0];
                if (a[1] == 64 && !a[2]) t_u64 = a[0];
                break;
            case kTypeFloat:
                if (a[1] == 32) t_f32 = a[0];
                break;
            case kTypeVector:
                if (a[1] == t_u32 && t_u32) (a[2] == 2 ? t_v2 : a[2] == 4 ? t_v4 : unused) = a[0];
                break;
            case kTypePointer:
                if (a[1] == kPushConstantClass && a[2] == t_u64 && t_u64) p_push_u64 = a[0];
                break;
            case kConstant:
                if (l == 4 && a[0] == t_u32 && t_u32) c32.push_back({a[2], a[1]});
                break;
            case kVariable:
                if (a[2] == kPushConstantClass) push_var = a[1];
                break;
            }
            uint32_t id = 0;
            if (o >= 19 && o <= 39) id = a[0];
            else if ((o >= 41 && o <= 52) || o == kVariable) id = a[1];
            if (id) {
                if (!ok(id)) return false;
                def[id] = (uint32_t)i;
            }
        }
        if (!first_fn || !first_type || model == ~0u) return false;
        if (push_var)
            if (const uint32_t* v = of(push_var, kVariable))
                if (const uint32_t* p = of(v[1], kTypePointer)) push_member = member48[p[3]], fallback = member72[p[3]] != 0;
        // ---- the functions, and what their bodies make ----
        for (size_t i = first_fn; i < n;) {
            if (op(i) != kFunction || len(i) != 5) return false;
            Fn f{i, 0, w[i + 2], w[i + 1], 0, 0, 0, false, false};
            const uint32_t type = w[i + 4];
            int params = 0;
            bool plain = true;   // (nothing but loads: no store but to its own variables, no atomic, no call)
            size_t k = i + 5;
            for (; k < n && op(k) != kFunctionEnd; k += len(k)) {
                const size_t l = len(k);
                if (!l || k + l > n) return false;
                const uint32_t o = op(k);
                switch (o) {
                case kParameter: params++, f.param = w[k + 2]; break;
                case kArrayLength: f.tests++; break;
                case kStore: {
                    const uint32_t* v = of(w[k + 1], kVariable);
                    plain &= v && v[3] == 7;   // (Function)
                    break;
                }
                case kCall: plain = false; break;
                default: plain &= !(o >= kAtomicFirst && o <= kAtomicLast) && o != kAtomicFAdd;
                }
                switch (o) {   // (those looked at below)
                case kParameter: case kCall: case kVariable: case kLoad: case kAccessChain: case kArrayLength: case kConstruct: case kExtract: case kBitcast: case kIAdd:
                case kISub: case kIAddCarry: case kFMul: case kFDiv: case kXor: case kAnd: case kUConvert: case kSelect:
                    if (!ok(w[k + 2])) return false;
                    def[w[k + 2]] = (uint32_t)k;
                }
            }
            if (k >= n) return false;
            f.end = k + 1;
            const uint32_t* t = of(type, kTypeFunction);
            if (plain && f.tests && params == 1 && t && len(def[type]) == 4 && t[2] == f.type && t[3] == t_u64 && t_u64)
                f.bytes = f.type == t_u32 ? 4 : f.type == t_v2 && t_v2 ? 8 : f.type == t_v4 && t_v4 ? 16 : 0;
            f.helper = f.tests && params;
            if (!ok(f.id)) return false;
            fn_of[f.id] = (uint32_t)fns.size() + 1;
            fns.push_back(f);
            i = f.end;
        }
        return true;
    }
    uint32_t unused = 0;
};

/// The new module's parts, and the ids they take
struct Writer {
    const Module& m;
    uint32_t bound;
    std::vector<uint32_t>&deco, &types, &body;
    std::vector<std::pair<uint32_t, uint32_t>>& fresh32;
    std::vector<Physical>& physicals;
    uint32_t p_push = 0;
    Writer(const Module& mod, Scratch& s)
        : m(mod), bound(mod.bound), deco(s.deco), types(s.types), body(s.body), fresh32(s.fresh32), physicals(s.physicals), p_push(mod.p_push_u64) {
        deco.clear(), types.clear(), body.clear(), fresh32.clear(), physicals.clear();
    }
    static void put(std::vector<uint32_t>& to, uint32_t o, std::initializer_list<uint32_t> a) {
        to.push_back((uint32_t)(a.size() + 1) << 16 | o);
        to.insert(to.end(), a);
    }
    uint32_t make(uint32_t o, uint32_t type, std::initializer_list<uint32_t> a) {   // (an instruction with a result)
        const uint32_t id = bound++;
        body.push_back((uint32_t)(a.size() + 3) << 16 | o), body.push_back(type), body.push_back(id);
        body.insert(body.end(), a);
        return id;
    }
    uint32_t konst(uint32_t v) {
        for (const auto& [value, id] : m.c32)
            if (value == v) return id;
        for (const auto& [value, id] : fresh32)
            if (value == v) return id;
        const uint32_t id = bound++;
        put(types, kConstant, {m.t_u32, id, v});
        fresh32.push_back({v, id});
        return id;
    }
    uint32_t push_pointer() {
        if (!p_push) p_push = bound++, put(types, kTypePointer, {p_push, kPushConstantClass, m.t_u64});
        return p_push;
    }
    /// A pointer to a laid-out block in memory and one to its member (0: the table's own, which nothing writes)
    Physical physical(uint32_t type) {
        for (const Physical& p : physicals)
            if (p.type == type) return p;
        const uint32_t s = bound++, block = bound++, member = bound++, value = type ? type : m.t_u64;
        put(deco, kDecorate, {s, 2});
        put(deco, kMemberDecorate, {s, 0, 35, 0});
        if (!type) put(deco, kMemberDecorate, {s, 0, 24});
        put(types, kTypeStruct, {s, value});
        put(types, kTypePointer, {block, kPhysicalStorageBuffer, s});
        put(types, kTypePointer, {member, kPhysicalStorageBuffer, value});
        return physicals.emplace_back(Physical{type, block, member});
    }
};

/// (GM1) A load function's body: guest memory's page table alone
inline void pointer_load(const Module& m, Writer& o, const Fn& f) {
    const auto I = [&](uint32_t op, uint32_t type, std::initializer_list<uint32_t> a) { return o.make(op, type, a); };
    const uint32_t u = m.t_u32, v2 = m.t_v2, b = m.t_bool;
    o.body.insert(o.body.end(), m.w + f.begin, m.w + f.begin + 5);
    o.put(o.body, kParameter, {m.t_u64, f.param});
    o.put(o.body, kLabel, {o.bound++});
    const uint32_t v = I(kBitcast, v2, {f.param}), lo = I(kExtract, u, {v, 0}), hi = I(kExtract, u, {v, 1});
    // (the table's windows, 4 GB a step: 16 and 20 GB, and 60 GB: page_table_census.h kPageWindows)
    const uint32_t a = I(kISub, u, {hi, o.konst(kLow)}), high = I(kIEqual, b, {hi, o.konst(kHigh)});
    const uint32_t step = I(kSelect, u, {high, o.konst(2), a});
    const uint32_t low = I(kULessThan, b, {a, o.konst(2)}), in = I(kLogicalOr, b, {low, high});
    const uint32_t upper = I(kShl, u, {step, o.konst(20)}), lower = I(kShr, u, {lo, o.konst(12)}), page_no = I(kOr, u, {upper, lower});
    const uint32_t entry = I(kSelect, u, {in, page_no, o.konst(kMiss)});
    const uint32_t table = I(kLoad, m.t_u64, {I(kAccessChain, o.push_pointer(), {m.push_var, o.konst(m.push_member)})});
    const uint32_t offset = I(kUConvert, m.t_u64, {I(kShl, u, {entry, o.konst(3)})}), slot = I(kIAdd, m.t_u64, {table, offset});
    const Physical ps = o.physical(0), pt = o.physical(f.type);
    const uint32_t page = I(kLoad, m.t_u64, {I(kAccessChain, ps.member, {I(kConvertUToPtr, ps.block, {slot}), o.konst(0)}), 2, 8});
    // (a load of 8 or 16 bytes is aligned to them, as the console's is: it lies in one page. The storage buffers' elements were taken so too)
    const uint32_t pv = I(kBitcast, v2, {page}), at = I(kAnd, u, {lo, o.konst(0x1000 - f.bytes)});
    const uint32_t p0 = I(kExtract, u, {pv, 0}), p1 = I(kExtract, u, {pv, 1}), tl = I(kOr, u, {p0, at});
    const uint32_t target = I(kBitcast, m.t_u64, {I(kConstruct, v2, {tl, p1})});
    o.put(o.body, kReturnValue, {I(kLoad, f.type, {I(kAccessChain, pt.member, {I(kConvertUToPtr, pt.block, {target}), o.konst(0)}), 2, 4})});
    o.put(o.body, kFunctionEnd, {});
}

/// (GM2) The storage buffers a load function tests, by the place of their address in the constant buffers
inline void tested_of(const Module& m, const Fn& f, std::vector<Tested>& out) {
    out.clear();
    uint32_t cbuf = 0, offset = 0;
    for (size_t k = f.begin; k < f.end; k += m.len(k)) {
        const uint32_t* i = m.w + k;
        if (m.op(k) == kArrayLength) {
            if (cbuf && m.of(i[3], kVariable)) out.push_back({cbuf, offset, i[3], 0});
            cbuf = 0;
        }
        if (m.op(k) != kAccessChain || m.len(k) != 6) continue;
        if (!out.empty() && i[3] == out.back().buffer) out.back().element = i[1];
        const uint32_t* var = m.of(i[3], kVariable);
        uint32_t index = 0;
        if (cbuf || !var || !m.binding[i[3]] || !m.value(i[5], index)) continue;
        // (variable -> pointer -> block -> array -> its stride: 8, the words of an address)
        const uint32_t* p = m.of(var[1], kTypePointer);
        const uint32_t* t = p ? m.of(p[3], kTypeStruct) : nullptr;
        if (t && m.stride[t[2]] == 8) cbuf = m.binding[i[3]], offset = index * 8;
    }
}
/// Whose address a word of a pointer comes from: the constant buffer word at the end of its sums
inline bool root_of(const Module& m, uint32_t id, uint32_t& cbuf, uint32_t& offset, uint32_t* word, int depth = 0) {
    if (depth > 24) return false;
    const auto word_at = [&](const uint32_t* load, uint32_t comp) {
        const uint32_t* a = load ? m.of(load[3], kAccessChain) : nullptr;
        if (!a || (a[0] >> 16) < 6 || !m.binding[a[3]]) return false;
        const uint32_t* var = m.of(a[3], kVariable);
        const uint32_t* p = var ? m.of(var[1], kTypePointer) : nullptr;
        const uint32_t* s = p ? m.of(p[3], kTypeStruct) : nullptr;
        uint32_t index = 0, sub = 0;
        if (!s || !m.stride[s[2]] || !m.value(a[5], index)) return false;
        if ((a[0] >> 16) == 7 && !m.value(a[6], sub)) return false;
        cbuf = m.binding[a[3]], offset = index * m.stride[s[2]] + 4 * (comp + sub);
        return true;
    };
    if (const uint32_t* i = m.of(id, kLoad)) {
        if (!word_at(i, 0)) return false;
        if (word) *word = id;
        return true;
    }
    if (const uint32_t* i = m.of(id, kExtract)) {
        if ((i[0] >> 16) != 5) return false;
        if (const uint32_t* c = m.of(i[3], kIAddCarry)) {
            if (i[4]) return false;   // (the carry itself)
            return root_of(m, c[3], cbuf, offset, word, depth + 1) || root_of(m, c[4], cbuf, offset, word, depth + 1);
        }
        if (!word_at(m.of(i[3], kLoad), i[4])) return false;
        if (word) *word = id;
        return true;
    }
    if (const uint32_t* i = m.of(id, kIAdd)) return root_of(m, i[3], cbuf, offset, word, depth + 1) || root_of(m, i[4], cbuf, offset, word, depth + 1);
    return false;
}
/// (GM2) A call of a load function whose address is a tested buffer's own plus an offset, as a load from that buffer. False: not one
inline bool own_buffer_load(const Module& m, Writer& o, const uint32_t* call, const Fn& f, const std::vector<Tested>& tested, uint32_t align) {
    uint32_t id = call[4], add = 0;
    while (const uint32_t* s = m.of(id, kIAdd)) {   // (a constant added to the whole address)
        const uint32_t* c = m.of(s[4], kConstant);
        if (s[1] != m.t_u64 || !c || (c[0] >> 16) != 5 || c[4]) return false;
        add += c[3], id = s[3];
    }
    const uint32_t* bits = m.of(id, kBitcast);
    const uint32_t* pair = bits ? m.of(bits[3], kConstruct) : nullptr;
    if (!pair || (pair[0] >> 16) != 5 || pair[1] != m.t_v2) return false;
    uint32_t c0 = 0, at0 = 0, c1 = 0, at1 = 0, low = 0;
    if (!root_of(m, pair[3], c0, at0, &low) || !root_of(m, pair[4], c1, at1, nullptr) || c0 != c1 || at1 != at0 + 4) return false;
    for (const Tested& t : tested) {
        if (t.cbuf != c0 || t.offset != at0 || !t.element) continue;
        const uint32_t base = o.make(kAnd, m.t_u32, {low, o.konst(~(align - 1))});
        uint32_t off = o.make(kISub, m.t_u32, {pair[3], base});
        if (add) off = o.make(kIAdd, m.t_u32, {off, o.konst(add)});
        const uint32_t index = o.make(kShr, m.t_u32, {off, o.konst(f.bytes == 4 ? 2 : f.bytes == 8 ? 3 : 4)});
        const uint32_t p = o.make(kAccessChain, t.element, {t.buffer, o.konst(0), index});
        o.put(o.body, kLoad, {call[1], call[2], p});
        return true;
    }
    return false;
}
/// The alignment the load functions take the buffers' addresses down to: the mask they use
inline uint32_t align_of(const Module& m, const Fn& f) {
    for (size_t k = f.begin; k < f.end; k += m.len(k))
        if (m.op(k) == kAnd && m.w[k + 1] == m.t_u64)
            if (const uint32_t* c = m.of(m.w[k + 4], kConstant); c && (c[0] >> 16) == 5 && c[4] == ~0u) return ~c[3] + 1;
    return 0;
}

// (SL1) what uses a float as a number: its sign bit and nothing else of a flipped one's bits
inline bool arithmetic(uint32_t o) {
    return (o >= kFNegate && o <= 141 && o != kIAdd && o != kISub && o != 132 && o != 134 && o != 135 && o != 137 && o != 138 && o != 139) || o == kIsNan || o == kIsInf ||
           (o >= kFOrdEqual && o <= kFUnordGreaterThanEqual) || o == kConvertFToU || o == kConvertFToS;
}
inline bool arithmetic_ext(uint32_t e) {   // (GLSL.std.450)
    return (e >= 1 && e <= 4) || (e >= 8 && e <= 10) || (e >= 13 && e <= 32) || e == 37 || e == 40 || e == 43 || e == 46 || e == 50 || (e >= 79 && e <= 81);
}
} // namespace detail

/// The module made leaner, in out. False: nothing to do, or a form not known: out is not touched
inline bool rewrite(const uint32_t* words, size_t n, uint32_t passes, std::vector<uint32_t>& out, Scratch& s, Info* info = nullptr) {
    using namespace detail;
    Module m(s);
    m.w = words, m.n = n;
    if (!m.parse()) return false;
    const bool pixel = m.model == kFragmentModel;
    Info got{};
    // (a pixel shader's too, where the loads of a buffer of its own go there: what is left are the ambient light's, in one program)
    const bool pointers = (!pixel || (passes & kOwnBuffer)) && (passes & kPointers) && m.physical && m.t_bool && m.t_u32 && m.t_u64 && m.t_v2 && m.push_var && m.push_member != ~0u;
    const bool own = pixel && (passes & kOwnBuffer) && m.t_u32 && m.t_u64 && m.t_v2;
    const bool maths = pixel || (m.model == kComputeModel && !m.fallback);   // (no vertex comes out of them)
    const bool signs = maths && (passes & kSigns) && m.t_f32 && m.t_u32 && m.glsl;
    const bool perspective = pixel && (passes & kPerspective) && m.t_f32 && m.frag_coord;
    if (!pointers && !own && !signs && !perspective) return false;
    Writer o(m, s);
    o.body.reserve(n - m.first_fn + 1024);
    // ---- SL1: which floats are used as numbers alone ----
    auto& other = s.other;
    if (signs) {
        other.assign(m.bound, 0);
        for (const Fn& f : m.fns) {
            if (f.helper) continue;
            for (size_t k = f.begin; k < f.end; k += m.len(k)) {
                const uint32_t p = m.op(k);
                const size_t l = m.len(k);
                if (arithmetic(p)) continue;
                size_t from = 1;
                if (p == kExtInst && l > 5) {
                    if (words[k + 3] == m.glsl && arithmetic_ext(words[k + 4])) continue;
                    from = 5;
                } else if (p == kBitcast) from = 3;
                for (size_t j = from; j < l; j++)
                    if (words[k + j] < m.bound && !(from == 1 && j == 2 && p != kStore)) other[words[k + j]] = 1;
            }
        }
    }
    // (a value's bits as a float, its sign's operations as the float ones)
    const auto as_float = [&](const auto& self, uint32_t id, int depth) -> uint32_t {
        if (const uint32_t* b = m.of(id, kBitcast)) {
            // (a float's bits: that float. Its type is known where it is made by an instruction kept in def; the others' by the bitcast's use alone)
            const uint32_t* s = b[3] < m.bound && m.def[b[3]] ? m.w + m.def[b[3]] : nullptr;
            if (s && s[1] == m.t_f32) return b[3];
        }
        if (depth < 4) {
            uint32_t c = 0;
            if (const uint32_t* a = m.of(id, kAnd); a && a[1] == m.t_u32) {
                if (m.value(a[4], c) && c == 0x7fffffff) return o.make(kExtInst, m.t_f32, {m.glsl, 4, self(self, a[3], depth + 1)});
                if (m.value(a[3], c) && c == 0x7fffffff) return o.make(kExtInst, m.t_f32, {m.glsl, 4, self(self, a[4], depth + 1)});
            }
            if (const uint32_t* x = m.of(id, kXor); x && x[1] == m.t_u32) {
                if (m.value(x[4], c) && c == 0x80000000) return o.make(kFNegate, m.t_f32, {self(self, x[3], depth + 1)});
                if (m.value(x[3], c) && c == 0x80000000) return o.make(kFNegate, m.t_f32, {self(self, x[4], depth + 1)});
            }
        }
        return o.make(kBitcast, m.t_f32, {id});
    };
    const auto w_load = [&](uint32_t id) {   // (gl_FragCoord.w)
        const uint32_t* l = m.of(id, kLoad);
        const uint32_t* a = l ? m.of(l[3], kAccessChain) : nullptr;
        uint32_t c = 0;
        return a && (a[0] >> 16) == 5 && a[3] == m.frag_coord && m.value(a[4], c) && c == 3;
    };
    const auto w_inverse = [&](uint32_t id) {
        const uint32_t* d = m.of(id, kFDiv);
        uint32_t c = 0;
        return d && m.value(d[3], c) && c == 0x3f800000 && w_load(d[4]);
    };
    auto& tested = s.tested;
    auto& aligns = s.aligns;
    if (own && tested.size() < m.fns.size()) tested.resize(m.fns.size());
    aligns.assign(m.fns.size(), 0);
    for (size_t i = 0; own && i < m.fns.size(); i++)
        if (m.fns[i].bytes) tested_of(m, m.fns[i], tested[i]), aligns[i] = align_of(m, m.fns[i]);
    // ---- the functions, the ones not called after ----
    auto& bodies = s.bodies;
    if (bodies.size() < m.fns.size()) bodies.resize(m.fns.size());
    // (a pixel shader's load functions last: they are made anew only where a call of one is left)
    for (size_t turn = 0; turn < 2 * m.fns.size(); turn++) {
        const size_t fi = turn % m.fns.size();
        Fn& f = m.fns[fi];
        if ((turn >= m.fns.size()) != (pixel && f.bytes)) continue;
        o.body.clear();
        if (pointers && f.bytes && (!pixel || got.left)) {
            pointer_load(m, o, f);
            if (!pixel) got.done |= kPointers;
        } else if (f.helper || (!pixel && !signs)) {
            o.body.insert(o.body.end(), words + f.begin, words + f.end);
        } else {
            for (size_t k = f.begin; k < f.end; k += m.len(k)) {
                const uint32_t* i = words + k;
                const uint32_t p = m.op(k);
                if (own && p == kCall && m.len(k) == 5 && i[3] < m.bound && m.fn_of[i[3]]) {
                    const size_t h = m.fn_of[i[3]] - 1;
                    if (m.fns[h].bytes) {
                        if (aligns[h] && own_buffer_load(m, o, i, m.fns[h], tested[h], aligns[h])) {
                            got.own++, got.done |= kOwnBuffer;
                            continue;
                        }
                        got.left++;
                        if (pointers) got.done |= kPointers;
                    }
                }
                if (signs && p == kBitcast && i[1] == m.t_f32 && !other[i[2]]) {
                    uint32_t c = 0;
                    const uint32_t* x = m.of(i[3], kXor);
                    const uint32_t* a = x ? nullptr : m.of(i[3], kAnd);
                    if (x && x[1] == m.t_u32 && ((m.value(x[4], c) && c == 0x80000000) || (m.value(x[3], c) && c == 0x80000000))) {
                        const uint32_t s = as_float(as_float, m.value(x[4], c) && c == 0x80000000 ? x[3] : x[4], 0);
                        o.put(o.body, kFNegate, {i[1], i[2], s});
                        got.signs++, got.done |= kSigns;
                        continue;
                    }
                    if (a && a[1] == m.t_u32 && ((m.value(a[4], c) && c == 0x7fffffff) || (m.value(a[3], c) && c == 0x7fffffff))) {
                        const uint32_t s = as_float(as_float, m.value(a[4], c) && c == 0x7fffffff ? a[3] : a[4], 0);
                        o.put(o.body, kExtInst, {i[1], i[2], m.glsl, 4, s});
                        got.signs++, got.done |= kSigns;
                        continue;
                    }
                }
                if (perspective && p == kFMul && i[1] == m.t_f32) {
                    const uint32_t* x = w_inverse(i[3]) ? m.of(i[4], kFMul) : w_inverse(i[4]) ? m.of(i[3], kFMul) : nullptr;
                    const uint32_t a = !x ? 0 : w_load(x[4]) ? x[3] : w_load(x[3]) ? x[4] : 0;
                    if (a) {
                        o.put(o.body, kCopyObject, {i[1], i[2], a});
                        got.perspective++, got.done |= kPerspective;
                        continue;
                    }
                }
                o.body.insert(o.body.end(), i, i + m.len(k));
            }
        }
        bodies[fi].assign(o.body.begin(), o.body.end());
    }
    if (!got.done) return false;
    // ---- what is called: from the entry point, the last function, which nothing calls ----
    auto& todo = s.todo;
    todo.clear();
    uint32_t entry = 0;
    for (size_t i = 5; i < m.first_type; i += m.len(i))
        if (m.op(i) == kEntryPoint) entry = words[i + 2];
    if (entry >= m.bound || !m.fn_of[entry]) return false;
    todo.push_back(m.fn_of[entry] - 1), m.fns[todo[0]].called = true;
    while (!todo.empty()) {
        const size_t f = todo.back();
        todo.pop_back();
        const auto& b = bodies[f];
        for (size_t k = 0; k < b.size(); k += b[k] >> 16)
            if ((b[k] & 0xffff) == kCall)
                if (const uint32_t c = b[k + 3] < m.bound ? m.fn_of[b[k + 3]] : 0; c && !m.fns[c - 1].called) m.fns[c - 1].called = true, todo.push_back(c - 1);
    }
    auto& gone = s.gone;
    gone.assign(m.bound, 0);   // (ids made in functions left out: their names go too)
    for (const Fn& f : m.fns) {
        if (f.called) {
            if (pointers && f.bytes) got.loads++, got.tests += f.tests;
            continue;
        }
        got.dropped++;
        gone[f.id] = 1;
        for (size_t k = f.begin; k < f.end; k += m.len(k))
            if (m.len(k) > 2 && words[k + 2] < m.bound && m.def[words[k + 2]] == k) gone[words[k + 2]] = 1;
    }
    out.clear();
    out.reserve(n + o.types.size() + o.deco.size());
    out.insert(out.end(), words, words + 5);
    for (size_t i = 5; i < m.first_type; i += m.len(i)) {
        if ((m.op(i) == kName || m.op(i) == kDecorate) && words[i + 1] < m.bound && gone[words[i + 1]]) continue;
        out.insert(out.end(), words + i, words + i + m.len(i));
    }
    out.insert(out.end(), o.deco.begin(), o.deco.end());
    out.insert(out.end(), words + m.first_type, words + m.first_fn);
    out.insert(out.end(), o.types.begin(), o.types.end());
    for (size_t f = 0; f < m.fns.size(); f++)
        if (m.fns[f].called) out.insert(out.end(), bodies[f].begin(), bodies[f].end());
    out[3] = o.bound;
    if (info) *info = got;
    return true;
}

} // namespace spirv_lean
