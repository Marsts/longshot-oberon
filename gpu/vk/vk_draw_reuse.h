// (2026-12-16, DREUSE1) Draws reused between frames. Included once, by vk_draw.cpp, inside its unnamed namespace, after
// build_descriptors and before the draw: it is part of that file and uses its statics.
//
// A heavy frame draws 2,000-3,500 times, and nearly all of it is what the frame before drew: in test6.log 84-92 % of the draws came
// again with the same program, textures and storage buffers, most of them in runs of 8 and more in the same order; only the uniform
// buffers' addresses moved. Each still went the whole way: the program picked again, every texture handle resolved, every storage
// buffer looked up, the descriptor writes made one by one: ~1.6 us a draw, 4-5 ms of a heavy frame's 15.
//
// Here a draw that was built once leaves a record: what went in (the program as bound, its texture handles, its storage buffers'
// addresses and sizes) and what came out (the image and buffer descriptors, the textures behind them). The records are chained in the
// order they were used, so the next draw is guessed from the last one. A guess is only a guess: every input is compared with the
// state bound now, and everything the record leans on is checked by the generations the long way uses itself:
//  - the texture slots' versions (registrations_generation, then texture_slot_version of each slot),
//  - the textures' lives (texture_destroy_generation, then texture_kept_since),
//  - the samplers (sampler_registrations_generation, tex_memo_samp_frame),
//  - the buffer pools (memory_pool_generations) and the pool each storage buffer is in (memory_pool_use marks it used),
//  - once a submission each texture's age and contents (texture_touch_quick, else texture_touch), as texture_memo's hit does.
// Uniform buffers are not kept: they are bound anew for every draw, the plain ones by a shorter way (memory_read_range), any a stream
// update may lie over by uniform_range as before. What does not fit goes the long way and leaves its record then.
//
// (2026-12-17, DREUSE2, from test10.log: 70 % of the builds were reused at 0.8 us, but the other 30 % cost 7.5 us, and the descriptors
// came to 2.4 us a draw against 1.7 without any of this. The records took 1.8 KB each, an empty light table's 40 elements written
// out, and 6 MB of them was full every 11 frames, when all were let go; handle tables were read word by word for each program; and no
// uniform buffer ever took the short way, since the title's RX_VK_TASK_NOOCCL turned it off for all. Now a record holds an empty
// element once, what was not used lately goes first, a draw is kept the second time it is seen, a table read once serves every
// program of the submission that reads it the same way, and single storage buffers are bound anew like the uniform ones)
//
// Never kept: programs that write a storage buffer, or have storage images or texel buffers (their binding has effects of its own);
// a draw with a handle that resolved to nothing yet. Off while a parallel replay records, with RX_VK_MIRROR or RX_VK_UB_SNAPSHOT, and
// with the per-descriptor diagnostics. The records are at most kMaxBytes; past that those not
// used in the last frames go, and all of them if that is not enough.
// (2026-12-17) Off unless RX_VK_DRAW_REUSE=1: on the console the checks cost more than the calls they spare. Descriptors took 1.74-1.82 us
// a draw in six logs without it and 2.05-2.93 in eight with it; test21 against test22, the same places: 2.01 with, 1.75 without.
// RX_VK_DRAW_REUSE=1: on. =check: each reused draw is built the long way too and compared, the long way's result is used, and the
// differences are counted and the first 24 logged.
namespace dreuse {

constexpr size_t kMaxBytes = 8u << 20;
constexpr uint32_t kBuckets = 4096, kMaxImages = 512, kMaxStorage = 32;

int mode() {
    static const int m = [] {
        const char* e = getenv("RX_VK_DRAW_REUSE");
        if (!e || !*e) return 0;
        if (env_value_off(e)) return 0;
        return !strcmp(e, "check") || !strcmp(e, "2") ? 2 : 1;
    }();
    return m;
}

// ---- what a program reads, worked out once ----
enum class From : uint8_t { Value, State, StatePair, Asked, Run };
struct HandleSrc {            // (one texture descriptor's elements; Run: all its elements at once, read from a storage buffer)
    From from = From::Value;
    uint8_t shift = 0, shift2 = 0;
    uint16_t stage = 0, desc = 0;
    uint32_t n = 1, element = 0;
    uint32_t at = 0, at2 = 0;   // (where the handle words are in NvnState)
    uint32_t value = 0;
    uint64_t code = 0;          // (Run: its handle program, hashed)
};
struct StorageSrc {
    bool plain = false;       // (bound from its address and size alone, anew for each draw)
    bool state = false;       // (its address and size are s.ssbo's: at)
    bool next_word = false;   // (Info::native_global_bounds: the word after the size is asked too)
    uint16_t stage = 0;
    uint32_t cbuf = 0, offset = 0, at = 0;
};
struct BufferSrc {
    uint16_t stage = 0;
    int16_t storage = -1;     // (its place among the storage buffers; -1: a uniform buffer)
    uint16_t index = 0;       // (the constant bank)
    uint32_t want = 0;        // (the bytes the program reads of it; 0: not known)
};
struct WriteSrc {
    VkDescriptorType type;
    uint32_t count, first;
    bool image;
};
struct Table { uint32_t first, count; };   // (a texture descriptor of more than one element)
struct Plan {
    const Program* p = nullptr;
    const char* why_not = nullptr;   // (null: its draws can be kept)
    bool answers_seen = true;        // (the handles its variant was picked by are all among these)
    uint32_t images = 0, kept_storage = 0;   // (kept_storage: those not plain)
    std::vector<Table> tables;
    std::vector<HandleSrc> handles;
    std::vector<StorageSrc> storage;
    std::vector<BufferSrc> buffers;
    std::vector<WriteSrc> writes;
    uint32_t never = 0;
    int64_t fresh = 0;               // (draws of it not seen before, for the log)
};

// ---- a draw as it was built ----
struct StorageIn {
    uint64_t addr = 0, size = 0;
    bool operator==(const StorageIn& o) const { return addr == o.addr && size == o.size; }
};
struct Record {
    Record* next[2] = {};     // (the draws that came after it last)
    Record* chain = nullptr;  // (its bucket's)
    const Plan* plan = nullptr;
    uint32_t hash = 0, epoch = 0;
    uint64_t reg = 0, dgen = 0, sgen = 0, wgen = 0;
    uint32_t sframe = 0;
    uint32_t used = 0;        // (the frame it was used in last)
    uint32_t size = 0;
    uint64_t id = 0;          // (its images': DescWriter::kept_id)
    uint16_t textures = 0, depths = 0, written = 0, elements = 0;
    bool fragile = false, unbindable = false, dummy = false, picked = false, mesh = false, tonemap = false, dead = false;
    uint8_t set = 0;          // (the storage set used last)
    uint8_t types[8] = {};
    int nvattr = 0;
    nvn_prog prog{};
    uint32_t vattr[16] = {};
    uint64_t set_pools[2] = {};   // (the buffer pools' generations each storage set is from; 0: empty)
    uint64_t empty_fp = 0;    // (desc_fp's entry for handle 0)
    // (behind it in the same block)
    uint32_t* handles;                 // [images]
    uint32_t* at;                      // [elements]: which image; every one but a table's elements of handle 0
    uint64_t* fp;                      // [elements]: desc_fp's entries
    VkDescriptorImageInfo* imgs;       // [elements]
    VkDescriptorImageInfo* empty;      // [tables]: what the table's elements of handle 0 are
    Texture** texs;                    // [textures]: each once
    const Texture** wrote;             // [textures]: those a GPU write filled
    DescWriter::DepthSample* depth;    // [depths]
    StorageIn* in;                     // [2 x kept_storage]
    VkDescriptorBufferInfo* bufs;      // [2 x kept_storage]
    void** pools;                      // [2 x kept_storage]
};

struct Touched { const Texture* t; uint32_t epoch; };
/// The handles a storage buffer's table gave (a lit program's shadow maps): the same for every draw of a submission that reads the same
/// table, and read word by word for each. Kept while the constant words that lead to it say the same
struct RunMemo {
    uint64_t code = 0;        // (HandleSrc::code; 0: empty)
    uint32_t epoch = 0, words_n = 0, bases_n = 0;
    uint64_t lo = 0, hi = 0;  // (the memory it was read from)
    struct Word { uint32_t index, offset, value; } words[16];
    struct Base { uint32_t binding; uint64_t addr; } bases[4];
    std::vector<uint32_t> out;
};
struct Stats {
    int64_t draws = 0, guessed = 0, picked = 0, found = 0, made = 0, stale = 0, storage = 0, never = 0, unkept = 0, flushes = 0, first = 0, sweeps = 0;
    int64_t ns_hit = 0, n_hit = 0, ns_miss = 0, n_miss = 0, checked = 0, differ = 0, ub_fast = 0, ub_slow = 0, runs = 0, runs_kept = 0;
};
struct State {
    FlatMap<uint64_t, Plan*> plans;
    std::vector<Plan*> all;
    Record* buckets[kBuckets] = {};
    size_t bytes = 0, records = 0;
    uint64_t ids = 0;
    Record* prev = nullptr;        // (the last draw's)
    Record* pending = nullptr;     // (this draw's, already checked by program())
    const Program* picked = nullptr;   // (what program_for gave this draw)
    bool mesh = false;
    uint8_t types[8] = {};
    Touched touched[4096] = {};
    RunMemo runs[64][2];
    uint32_t once[16384] = {};     // (draws seen once: their hashes)
    uint32_t handles[kMaxImages];
    StorageIn storage[kMaxStorage];
    Stats st;
    uint64_t frame = 0, said = 0;
    std::vector<const Texture*> other;
};
thread_local State* g = nullptr;   // (the replay thread's: each thread that records draws has its own)
thread_local int mismatches = 0;                           // (build_descriptors: table elements bound as nothing for their format,
thread_local std::vector<const Texture*>* mismatched = nullptr;   // and the textures that decided it)

/// Whether draws are kept now, on this thread
inline bool usable() {
    static const bool on = [] {
        if (!mode()) return false;
        const char* why = nullptr;
        if (memory_mirrors_on()) why = "RX_VK_MIRROR";
        else if (ub_snapshot_wanted()) why = "RX_VK_UB_SNAPSHOT";
        else if (getenv("RX_VK_DRAW_STATS")) why = "RX_VK_DRAW_STATS";
        else if (slow_desc_timing() || getenv("RX_VK_TRACE_TEX") || getenv("RX_VK_LOG_IMG") || getenv("RX_VK_PEEK_PROG") ||
                 getenv("RX_VK_WATCH_PROG") || getenv("RX_VK_DRAW_STATS") || env_on("RX_VK_HANDLES_LIVE"))
            why = "a diagnostic that looks at each descriptor";
        if (why) {
            logf("vk: draws are not reused between frames: %s is on (DREUSE1)", why);
            return false;
        }
        logf("vk: draws that come again are reused between frames%s (DREUSE1, RX_VK_DRAW_REUSE=0: off)",
             mode() == 2 ? ", each compared with the long way" : "");
        return true;
    }();
    if (!on || par_active.load(std::memory_order_relaxed) || dump_on() || flash_diag::active() || !desc_slotgen_on()) return false;
    if (!g) [[unlikely]] g = new State;
    return true;
}

/// Room made: the records not used in the last 8 frames go, all of them if that leaves little
void make_room() {
    const uint32_t now = (uint32_t)texture_frame_no();
    const auto goes = [&](const Record* r, bool all) { return all || r->dead || now - r->used > 8; };
    size_t left = 0;
    for (Record* b : g->buckets)
        for (Record* r = b; r; r = r->chain)
            if (!goes(r, false)) left += r->size;
    const bool all = left > kMaxBytes / 4 * 3;
    all ? g->st.flushes++ : g->st.sweeps++;
    if (!all)
        for (Record* b : g->buckets)
            for (Record* r = b; r; r = r->chain)
                if (!goes(r, false))
                    for (Record*& n : r->next)
                        if (n && goes(n, false)) n = nullptr;
    if (g->prev && goes(g->prev, all)) g->prev = nullptr;
    g->pending = nullptr;
    for (Record*& b : g->buckets)
        for (Record** at = &b; *at;) {
            Record* r = *at;
            if (!goes(r, all)) {
                at = &r->chain;
                continue;
            }
            *at = r->chain;
            g->bytes -= r->size, g->records--;
            std::free(r);
        }
}

/// Where a graphics stage's constant word is in NvnState, if the word is a binding's (vk_bank.cpp driver_bank_word's layout): its
/// byte there, or ~0. Compared with driver_bank_word when a plan is made
uint32_t state_word(const NvnState& s, int bank, int stage, uint32_t offset) {
    if (stage < 0 || stage >= kNvnStages || stage == 5) return ~0u;
    const auto at = [&](const void* q) { return (uint32_t)((const uint8_t*)q - (const uint8_t*)&s); };
    if (bank == 2 && !(offset & 7)) {
        if (offset >= 0x568 && offset < 0x568 + 8 * 128) return at(&s.samp[stage][(offset - 0x568) / 8]);
        if (offset >= 0x168 && offset < 0x168 + 8 * 128) return at(&s.tex[stage][(offset - 0x168) / 8]);
        if (offset >= 0x120 && offset < 0x120 + 8 * 9) return at(&s.img[stage][(offset - 0x120) / 8]);
        if (offset >= 0x20 && offset < 0x20 + 8 * 32) return at(&s.tex[stage][(offset - 0x20) / 8]);
    }
    if (bank == 0) {
        static constexpr uint32_t kTable[kNvnStages] = {0x110, 0x510, 0x410, 0x210, 0x310, 0, 0x670, 0x770};
        const uint32_t base = kTable[stage];
        if (base && offset >= base && offset < base + 16 * 16 && !((offset - base) & 15)) return at(&s.ssbo[stage][(offset - base) / 16]);
    }
    return ~0u;
}
inline uint32_t word_at(const NvnState& s, uint32_t at) {
    uint32_t v;
    std::memcpy(&v, (const uint8_t*)&s + at, 4);
    return v;
}
bool word_is(const NvnState& s, int bank, int stage, uint32_t offset, uint32_t at) {
    return at != ~0u && word_at(s, at) == driver_bank_word(s, bank, stage, offset);
}

Plan* plan_make(const NvnState& s, const Program& p) {
    auto* pl = new Plan;
    pl->p = &p;
    auto refuse = [&](const char* why) { if (!pl->why_not) pl->why_not = why; };
    for (size_t si = 0; si < p.stages.size(); si++) {
        const Stage& st = p.stages[si];
        const Shader::Info& info = st.info;
        const int ns = st.nvn_stage;
        if (st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT && ns == 5) refuse("a compute program");
        if (!info.image_descriptors.empty()) refuse("storage images");
        if (!info.texture_buffer_descriptors.empty() || !info.image_buffer_descriptors.empty()) refuse("texel buffers");
        for (const auto& d : info.constant_buffer_descriptors) {
            pl->writes.push_back({VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, d.count, (uint32_t)pl->buffers.size(), false});
            for (uint32_t k = 0; k < d.count; k++) {
                BufferSrc b;
                b.stage = (uint16_t)si, b.index = (uint16_t)(d.index + k);
                if (b.index < Shader::Info::MAX_CBUFS) b.want = info.constant_buffer_used_sizes[b.index];
                if (info.uses_global_memory)   // (as uniform_range)
                    for (const auto& sb : info.storage_buffers_descriptors)
                        if (sb.cbuf_index == b.index) b.want = std::max(b.want, sb.cbuf_offset + sb.count * 16u);
                pl->buffers.push_back(b);
            }
        }
        for (const auto& d : info.storage_buffers_descriptors) {
            if (d.is_written) refuse("a storage buffer it writes");
            if (d.count == 1 && d.cbuf_index == 0 && d.cbuf_offset == 0xff0) refuse("the miss log's buffer");
            pl->writes.push_back({VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, d.count, (uint32_t)pl->buffers.size(), false});
            for (uint32_t k = 0; k < d.count; k++) {
                StorageSrc b;
                b.stage = (uint16_t)si, b.cbuf = d.cbuf_index, b.offset = d.cbuf_offset + k * 16;
                b.next_word = info.native_global_bounds && d.count == 1 && d.cbuf_index != 0;
                if (d.cbuf_index == 0) {
                    const uint32_t at = state_word(s, 0, ns, b.offset);
                    constexpr uint32_t kA = offsetof(nvn_p_bind_buf, addr), kS = offsetof(nvn_p_bind_buf, size);
                    if (at != ~0u && word_at(s, at + kA) == driver_bank_word(s, 0, ns, b.offset) &&
                        word_at(s, at + kA + 4) == driver_bank_word(s, 0, ns, b.offset + 4) &&
                        word_at(s, at + kS) == driver_bank_word(s, 0, ns, b.offset + 8))
                        b.state = true, b.at = at;
                }
                // (build_descriptors adds nothing to these but the alignment: no guessed size, no table's entry)
                static const bool widened_ones = env_on("RX_VK_SSBO_STRETCH") || getenv("RX_VK_SSBO_WIDE");
                b.plain = d.count == 1 && !info.native_global_bounds && !(d.cbuf_index == 0 && d.cbuf_offset == 0x880) && !widened_ones;
                if (!b.plain) pl->kept_storage++;
                BufferSrc v;
                v.stage = (uint16_t)si, v.storage = (int16_t)pl->storage.size();
                pl->buffers.push_back(v);
                pl->storage.push_back(b);
            }
        }
        for (size_t di = 0; di < info.texture_descriptors.size(); di++) {
            const auto& d = info.texture_descriptors[di];
            pl->writes.push_back({VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, d.count, pl->images, true});
            if (d.count > 1) pl->tables.push_back({pl->images, d.count});
            pl->images += d.count;
            HandleSrc h;
            h.stage = (uint16_t)si, h.desc = (uint16_t)di;
            if (d.handle_program != ~0U) {
                h.from = From::Run, h.n = d.count;
                h.code = 0xCBF29CE484222325ull ^ d.count;
                if (d.handle_program < info.handle_programs.size())
                    for (const uint32_t w : info.handle_programs[d.handle_program]) h.code = (h.code ^ w) * 0x100000001B3ull;
                h.code |= 1;
                pl->handles.push_back(h);
                continue;
            }
            static const bool all_stages = env_on("RX_VK_HANDLE_POINTER_ALL");
            for (uint32_t k = 0; k < d.count; k++) {
                HandleSrc e = h;
                e.element = k;
                const uint32_t step = 1u << d.size_shift;
                if ((all_stages || st.vk_stage == VK_SHADER_STAGE_FRAGMENT_BIT) && handle_is_storage_pointer(info, d, k)) {
                    e.from = From::Value, e.value = 0;   // (its handle is not one: nothing bound)
                    pl->answers_seen = false;            // (but the program's variant may have been picked by the word)
                } else if (d.cbuf_index == 1 && (!d.has_secondary || d.secondary_cbuf_index == 1)) {
                    e.from = From::Value, e.value = handle_of(s, st, d, k);
                } else {
                    const uint32_t o = d.cbuf_offset + k * step, at = d.cbuf_index == 2 ? state_word(s, 2, ns, o) : ~0u;
                    e.from = From::Asked;
                    if (word_is(s, 2, ns, o, at) && !d.has_secondary) {
                        e.from = From::State, e.at = at;
                    } else if (d.has_secondary && d.secondary_cbuf_index == 2 && word_is(s, 2, ns, o, at)) {
                        const uint32_t o2 = d.secondary_cbuf_offset + k * step, at2 = state_word(s, 2, ns, o2);
                        if (word_is(s, 2, ns, o2, at2))
                            e.from = From::StatePair, e.at = at, e.at2 = at2, e.shift = (uint8_t)d.shift_left,
                            e.shift2 = (uint8_t)d.secondary_shift_left;
                    }
                }
                pl->handles.push_back(e);
            }
        }
    }
    if (pl->images > kMaxImages || pl->storage.size() > kMaxStorage) refuse("too many descriptors");
    for (const Program::Answer& a : p.answers)   // (a table's element is read another way there: vk_shader.cpp stage_handle)
        if (a.image || p.stages[a.stage].info.texture_descriptors[a.desc].handle_program != ~0U) pl->answers_seen = false;
    return pl;
}
Plan* plan_of(const NvnState& s, const Program& p) {
    Plan*& pl = g->plans[(uint64_t)(uintptr_t)&p];
    if (!pl) pl = plan_make(s, p), g->all.push_back(pl);
    return pl;
}

/// No update of the stream lies over the range, asked so that the answer is known at once the next time
inline bool no_update_over(uint64_t addr, uint64_t n) {
    if (ub_no_update_over(addr, n)) return true;
    uint32_t v;
    (void)ub_read(addr, &v, 4);   // (finds the gap between updates the word is in, and keeps it)
    return ub_no_update_over(addr, n);
}
/// A descriptor's handles read from a storage buffer, as build_descriptors reads them
void run_handles(const NvnState& s, const Stage& st, const Shader::TextureDescriptor& d, uint64_t code_hash, uint64_t key, uint32_t* out) {
    if (!handle_align_fix_on() || storage_binding_align() <= 16 || d.handle_program >= st.info.handle_programs.size()) {
        if (d.count == 1) return void(out[0] = handle_of(s, st, d, 0));
        const uint32_t live = handle_table_live_count(s, st, d.handle_program, d.count, key);
        stage_handles_aligned(s, st, d.handle_program, live, out);
        std::fill(out + live, out + d.count, 0u);
        return;
    }
    RunMemo* set = g->runs[(code_hash * 0x9E3779B97F4A7C15ull) >> 58];
    const uint32_t epoch = texture_epoch();
    g->st.runs++;
    for (int i = 0; i < 2; i++) {
        RunMemo& m = set[i];
        if (m.code != code_hash || m.epoch != epoch || m.out.size() != d.count) continue;
        bool same = true;
        for (uint32_t b = 0; b < m.bases_n && same; b++) same = stage_storage_base_aligned(s, st, m.bases[b].binding) == m.bases[b].addr;
        for (uint32_t w = 0; w < m.words_n && same; w++) same = stage_cbuf_word(s, st, m.words[w].index, m.words[w].offset) == m.words[w].value;
        if (!same || (m.hi && !no_update_over(m.lo, m.hi - m.lo))) continue;
        g->st.runs_kept++;
        std::memcpy(out, m.out.data(), d.count * 4);
        if (i) std::swap(set[0], set[1]);
        return;
    }
    RunMemo& m = set[1];
    m.code = 0, m.words_n = m.bases_n = 0, m.lo = ~0ull, m.hi = 0;
    bool whole = true;
    const auto read_cbuf = [&](uint32_t index, uint32_t offset) -> uint32_t {
        for (uint32_t w = 0; w < m.words_n; w++)
            if (m.words[w].index == index && m.words[w].offset == offset) return m.words[w].value;
        const uint32_t v = stage_cbuf_word(s, st, index, offset);
        if (m.words_n < std::size(m.words)) m.words[m.words_n++] = {index, offset, v};
        else whole = false;
        return v;
    };
    const auto read_storage = [&](uint32_t binding, uint32_t offset) -> uint32_t {
        uint64_t base = 0;
        bool known = false;
        for (uint32_t b = 0; b < m.bases_n && !known; b++)
            if (m.bases[b].binding == binding) base = m.bases[b].addr, known = true;
        if (!known) {
            base = stage_storage_base_aligned(s, st, binding);
            if (m.bases_n < std::size(m.bases)) m.bases[m.bases_n++] = {binding, base};
            else whole = false;
        }
        if (base) m.lo = std::min(m.lo, base + offset), m.hi = std::max(m.hi, base + offset + 4);
        return stage_storage_word_aligned(base, offset);
    };
    const auto& code = st.info.handle_programs[d.handle_program];
    const uint32_t live = d.count > 1 ? handle_table_live_count(s, st, d.handle_program, d.count, key) : 1;
    for (uint32_t k = 0; k < live; k++) out[k] = Shader::EvaluateHandleProgram(code, read_cbuf, read_storage, k).value_or(0U);
    std::fill(out + live, out + d.count, 0u);
    if (d.count > 1 && live < 2) {   // (an empty table's elements were not read: what says it is empty is its header, by its first element)
        (void)Shader::EvaluateHandleProgram(code, read_cbuf, read_storage, 0);
    }
    if (m.hi) m.lo -= std::min<uint64_t>(m.lo, 256);   // (the table's header, which the count is from)
    if (!whole || (m.hi && (m.hi - m.lo > (1u << 20) || !no_update_over(m.lo, m.hi - m.lo)))) return;
    m.out.assign(out, out + d.count), m.epoch = epoch, m.code = code_hash;
    std::swap(set[0], set[1]);
}

/// The handles the plan's program reads now, into g->handles. against: stops at the first that differs from these
bool read_handles(const NvnState& s, const Plan& pl, const uint32_t* against) {
    uint32_t* out = g->handles;
    uint32_t n = 0;
    for (const HandleSrc& h : pl.handles) {
        uint32_t v;
        switch (h.from) {
        case From::Value: v = h.value; break;
        case From::State: v = word_at(s, h.at); break;
        case From::StatePair: v = word_at(s, h.at) << h.shift | word_at(s, h.at2) << h.shift2; break;
        case From::Asked: {
            const Stage& st = pl.p->stages[h.stage];
            v = handle_of(s, st, st.info.texture_descriptors[h.desc], h.element);
            break;
        }
        default: {
            const Stage& st = pl.p->stages[h.stage];
            run_handles(s, st, st.info.texture_descriptors[h.desc], h.code, pl.p->key, out + n);
            if (against && std::memcmp(out + n, against + n, h.n * 4)) return false;
            n += h.n;
            continue;
        }
        }
        if (against && against[n] != v) return false;
        out[n++] = v;
    }
    return true;
}
void read_storage(const NvnState& s, const Plan& pl) {
    for (size_t i = 0; i < pl.storage.size(); i++) {
        const StorageSrc& b = pl.storage[i];
        if (b.state) {
            nvn_p_bind_buf e;
            std::memcpy(&e, (const uint8_t*)&s + b.at, sizeof e);
            g->storage[i] = {(uint64_t)e.addr, (uint64_t)(uint32_t)e.size};
            continue;
        }
        const Stage& st = pl.p->stages[b.stage];
        g->storage[i].addr = stage_cbuf_word(s, st, b.cbuf, b.offset) | (uint64_t)stage_cbuf_word(s, st, b.cbuf, b.offset + 4) << 32;
        g->storage[i].size = stage_cbuf_word(s, st, b.cbuf, b.offset + 8) |
                             (b.next_word ? (uint64_t)stage_cbuf_word(s, st, b.cbuf, b.offset + 12) << 32 : 0);
    }
}

/// The record's textures are what a build now would find. False: build it
bool textures_stand(Record& r) {
    const uint32_t n = r.elements;
    if (r.sgen != sampler_registrations_generation() || r.sframe != tex_memo_samp_frame()) return false;
    const uint64_t reg = registrations_generation();
    if (r.reg != reg) {
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t v = texture_slot_version((int)(r.fp[i] & 0xFFFFF));
            if (v == (uint32_t)(r.fp[i] >> 20)) continue;
            if (r.handles[r.at[i]]) return false;
            r.fp[i] = (uint64_t)v << 20 | (r.fp[i] & 0xFFFFF);   // (nothing bound, whatever slot 0 holds)
        }
        r.empty_fp = (uint64_t)texture_slot_version(0) << 20;
        r.reg = reg;
    }
    const uint64_t dgen = texture_destroy_generation();
    if (r.dgen != dgen) {
        for (uint32_t i = 0; i < r.textures; i++)
            if (!texture_kept_since(r.texs[i], r.dgen, dgen)) return false;
        r.dgen = dgen;
    }
    const uint32_t epoch = texture_epoch();
    if (r.epoch != epoch) {
        upload_defer_ok = !draw_is_character && !r.plan->p->fallback;   // (as build_descriptors has it for a draw's textures)
        for (uint32_t i = 0; i < r.textures; i++) {
            Texture* t = r.texs[i];
            Touched& seen = g->touched[(((uintptr_t)t >> 6) * 0x9E3779B1u >> 20) & 4095];
            if (seen.t == t && seen.epoch == epoch) continue;
            if (!texture_touch_quick(t, true)) texture_touch(t, true);
            seen = {t, epoch};
        }
        upload_defer_ok = false;
        if (texture_destroy_generation() != dgen || registrations_generation() != reg) return false;   // (one was made again)
        r.epoch = epoch;
    }
    const uint64_t wgen = texture_written_generation();
    if (r.wgen != wgen) {
        r.written = 0;
        for (uint32_t i = 0; i < r.textures; i++)
            if (r.texs[i]->gpu_written) r.wrote[r.written++] = r.texs[i];
        r.wgen = wgen;
    }
    return true;
}

/// A user uniform buffer as uniform_range binds it, when no update of the stream lies over it and it is in a pool
inline bool uniform_plain(const NvnState& s, const Stage& st, const BufferSrc& b, VkDescriptorBufferInfo& out) {
    static const uint64_t align = std::max<uint64_t>(dev.props.limits.minUniformBufferOffsetAlignment, 16);
    static const uint64_t most = dev.props.limits.maxUniformBufferRange;
    // (the two that uniform_range may bind as a changed copy: the light lists' cap and the task stage's occlusion bit)
    static const bool light_cap = getenv("RX_VK_LIGHT_CAP") && strtoul(getenv("RX_VK_LIGHT_CAP"), nullptr, 0) != 0;
    static const bool no_occ = getenv("RX_VK_TASK_NOOCCL") && *getenv("RX_VK_TASK_NOOCCL");
    if (b.index < 3 || b.index >= 3 + 16 || (light_cap && b.index == 6 && st.nvn_stage == 1) ||
        (no_occ && b.index == 3 && st.nvn_stage == 6))
        return false;
    const nvn_p_bind_buf& u = s.ubo[std::clamp(st.nvn_stage, 0, kNvnStages - 1)][b.index - 3];
    if (!u.addr) return false;
    const uint64_t want = b.want ? std::max<uint64_t>(b.want, 16) : std::max<uint64_t>(u.size, 16);
    const uint64_t n = std::min<uint64_t>(std::min<uint64_t>(want, u.size ? std::max<uint64_t>(u.size, 16) : want), most);
    if (!ub_no_update_over(u.addr, n)) return false;
    BufferRef r;
    if (!memory_read_range(u.addr, n, &r) || (r.offset & (align - 1))) return false;
    out = {r.buffer, r.offset, n};
    return true;
}

/// A plain storage buffer, as build_descriptors binds it
inline VkDescriptorBufferInfo storage_plain(const StorageIn& in) {
    static const uint64_t align = storage_binding_align();
    if (in.addr) {
        const uint64_t base = in.addr & ~(align - 1);
        const uint64_t n = std::max<uint64_t>((((uint32_t)in.size + (in.addr - base)) + 3) & ~3ull, 16);
        BufferRef r;
        if (!memory_read_range(base, n, &r)) r = gpu_buffer_bind(base, n, false);
        if (r) return {r.buffer, r.offset, n};
    }
    return {dev.null_descriptor ? VK_NULL_HANDLE : zero_buffer, 0, dev.null_descriptor ? VK_WHOLE_SIZE : 16};
}

/// Which of r's storage sets the draw's storage buffers are, -1: neither
int storage_set(const Record& r) {
    const size_t ns = r.plan->storage.size(), nk = r.plan->kept_storage;
    if (!nk) return 0;
    const uint64_t pools = memory_pool_generations();
    for (int t = 0; t < 2; t++) {
        const int c = r.set ^ t;
        if (r.set_pools[c] != pools) continue;
        const StorageIn* in = r.in + c * nk;
        bool same = true;
        for (size_t i = 0, k = 0; i < ns && same; i++)
            if (!r.plan->storage[i].plain) same = in[k++] == g->storage[i];
        if (same) return c;
    }
    return -1;
}

enum class Served { Yes, Textures, Storage };
/// The descriptors of the draw from its record, as build_descriptors leaves them. Not Yes: nothing was changed, build them
Served serve(const NvnState& s, const Program& p, Record& r) {
    const Plan& pl = *r.plan;
    const size_t nk = pl.kept_storage;
    read_storage(s, pl);
    if (!textures_stand(r)) return g->st.stale++, Served::Textures;
    const int set = storage_set(r);
    if (set < 0) return g->st.storage++, Served::Storage;
    r.set = (uint8_t)set, r.used = (uint32_t)texture_frame_no();
    DescWriter& out = dw();
    const uint32_t nbuf = (uint32_t)pl.buffers.size(), nimg = pl.images;
    const bool kept = out.plan == &pl && out.prog == &p && out.writes.size() == pl.writes.size();
    const void* const b0 = out.bufs.data();
    const void* const i0 = out.imgs.data();
    out.bufs.resize(nbuf), out.imgs.resize(nimg);
    if (!kept || out.bufs.data() != b0 || out.imgs.data() != i0) {
        out.writes.resize(pl.writes.size());
        for (size_t i = 0; i < pl.writes.size(); i++) {
            const WriteSrc& w = pl.writes[i];
            VkWriteDescriptorSet v{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            v.dstBinding = (uint32_t)i, v.descriptorCount = w.count, v.descriptorType = w.type;
            if (w.image) v.pImageInfo = out.imgs.data() + w.first;
            else v.pBufferInfo = out.bufs.data() + w.first;
            out.writes[i] = v;
        }
    }
    out.views.clear(), out.depth_samples.clear();
    out.prog = &p, out.plan = &pl, out.unbindable_image = r.unbindable, out.kept_id = r.id;
    VkDescriptorImageInfo* const im = out.imgs.data();
    desc_fp().resize(nimg);
    uint64_t* const fp = desc_fp().data();
    for (size_t t = 0; t < pl.tables.size(); t++) {
        const Table& tb = pl.tables[t];
        std::fill(im + tb.first, im + tb.first + tb.count, r.empty[t]);
        std::fill(fp + tb.first, fp + tb.first + tb.count, r.empty_fp);
    }
    for (uint32_t i = 0; i < r.elements; i++) im[r.at[i]] = r.imgs[i], fp[r.at[i]] = r.fp[i];
    out.depth_samples.insert(out.depth_samples.end(), r.depth, r.depth + r.depths);
    const VkDescriptorBufferInfo* sb = r.bufs + set * nk;
    void* const* sp = r.pools + set * nk;
    size_t k = 0;
    for (uint32_t i = 0; i < nbuf; i++) {
        const BufferSrc& b = pl.buffers[i];
        if (b.storage >= 0) {
            if (pl.storage[b.storage].plain) {
                out.bufs[i] = storage_plain(g->storage[b.storage]);
                continue;
            }
            out.bufs[i] = sb[k];
            if (sp[k]) memory_pool_use(sp[k]);
            k++;
            continue;
        }
        const Stage& st = p.stages[b.stage];
        if (uniform_plain(s, st, b, out.bufs[i])) {
            g->st.ub_fast++;
        } else {
            out.bufs[i] = uniform_range(s, st, b.index);
            g->st.ub_slow++;
        }
    }
    desc_fp_on = true, desc_fp_dummy = r.dummy;
    desc_samp_seen = r.sgen, desc_destroy_seen = r.dgen;
    desc_texs().assign(r.texs, r.texs + r.textures), desc_texs_fragile = r.fragile;
    draw_sampled().assign(r.wrote, r.wrote + r.written);
    return Served::Yes;
}

/// What the long way bound for the storage buffers that are not plain, into r's less recent set. False: not to be kept
bool keep_storage(Record& r, uint64_t pools) {
    const Plan& pl = *r.plan;
    const DescWriter& out = dw();
    const size_t nk = pl.kept_storage;
    if (!nk) return true;
    if (memory_pool_generations() != pools) return false;
    const int set = r.set_pools[r.set] ? r.set ^ 1 : r.set;
    r.set_pools[set] = 0;
    size_t k = 0;
    for (size_t i = 0; i < pl.buffers.size(); i++) {
        const int at = pl.buffers[i].storage;
        if (at < 0 || pl.storage[at].plain) continue;
        const VkDescriptorBufferInfo& b = out.bufs[i];
        const StorageIn& in = g->storage[at];
        void* pool = nullptr;
        if (b.buffer && b.buffer != zero_buffer) {
            pool = memory_pool_holding(b.buffer, b.offset, b.range);
            if (!pool) return false;   // (a copy in the recording's stream)
            if (in.addr >= (1ull << 40)) return false;   // (a virtual pool's address: its memory may change under it)
        } else if (in.addr && host->gpu_guest(in.addr)) {
            return false;   // (it names memory and did not fit its pool at this moment: asked for again)
        }
        r.in[set * nk + k] = in, r.bufs[set * nk + k] = b, r.pools[set * nk + k] = pool;
        k++;
    }
    r.set_pools[set] = pools, r.set = (uint8_t)set;
    return true;
}

uint32_t hash_of(const Plan& pl, const uint32_t* handles) {
    uint64_t h = (uint64_t)(uintptr_t)&pl * 0x9E3779B97F4A7C15ull;
    for (uint32_t i = 0; i < pl.images; i++) h = (h ^ handles[i]) * 0x100000001B3ull, h ^= h >> 29;
    return (uint32_t)(h ^ h >> 32);
}

/// What the long way built, as a record (its handles and storage words are in g->handles, g->storage). Null: not to be kept
Record* keep(const Plan& pl, uint32_t hash, uint64_t reg, uint64_t dgen, uint32_t epoch, uint64_t pools, int nothing) {
    const DescWriter& out = dw();
    const uint32_t n = pl.images;
    const size_t nk = pl.kept_storage;
    if (out.imgs.size() != n || out.bufs.size() != pl.buffers.size() || desc_fp().size() != n || !desc_fp_on) return nullptr;
    if (nothing != mismatches) return nullptr;
    static thread_local std::vector<uint32_t> at;
    static thread_local std::vector<const Texture*> texs;
    at.clear(), texs.clear();
    const auto same = [](const VkDescriptorImageInfo& a, const VkDescriptorImageInfo& b) {
        return a.sampler == b.sampler && a.imageView == b.imageView && a.imageLayout == b.imageLayout;
    };
    static thread_local std::vector<VkDescriptorImageInfo> empty;
    empty.assign(pl.tables.size(), VkDescriptorImageInfo{});
    size_t tb = 0;
    uint32_t first_empty = ~0u;
    for (uint32_t i = 0; i < n; i++) {
        if ((uint32_t)(desc_fp()[i] & 0xFFFFF) != (g->handles[i] & 0xFFFFF)) return nullptr;
        if (g->handles[i] && !out.imgs[i].sampler) return nullptr;   // (a sampler that failed: asked for again)
        while (tb < pl.tables.size() && i >= pl.tables[tb].first + pl.tables[tb].count) tb++, first_empty = ~0u;
        const bool in_table = tb < pl.tables.size() && i >= pl.tables[tb].first;
        if (in_table && !g->handles[i]) {
            if (first_empty == ~0u) first_empty = i, empty[tb] = out.imgs[i];
            else if (!same(out.imgs[i], empty[tb])) return nullptr;
            continue;
        }
        at.push_back(i);
    }
    const auto add = [&](const Texture* t) {
        if (std::find(texs.begin(), texs.end(), t) == texs.end()) texs.push_back(t);
    };
    for (const Texture* t : desc_texs()) add(t);
    if (mismatched)
        for (const Texture* t : *mismatched) add(t);
    if (texs.size() > 0xFFFF || out.depth_samples.size() > 0xFFFF) return nullptr;

    const size_t ne = at.size(), nt = texs.size(), nd = out.depth_samples.size();
    size_t end = (sizeof(Record) + 15) & ~size_t{15};
    const auto room = [&](size_t bytes) { const size_t a = end; end = (end + bytes + 15) & ~size_t{15}; return a; };
    const size_t o_handles = room(n * 4), o_at = room(ne * 4), o_fp = room(ne * 8), o_imgs = room(ne * sizeof(VkDescriptorImageInfo)),
                 o_empty = room(empty.size() * sizeof(VkDescriptorImageInfo)), o_in = room(2 * nk * sizeof(StorageIn)),
                 o_bufs = room(2 * nk * sizeof(VkDescriptorBufferInfo)), o_pools = room(2 * nk * sizeof(void*)),
                 o_texs = room(nt * sizeof(void*)), o_wrote = room(nt * sizeof(void*)), o_depth = room(nd * sizeof(DescWriter::DepthSample));
    if (g->bytes + end > kMaxBytes) make_room();
    auto* m = static_cast<uint8_t*>(std::calloc(1, end));
    if (!m) return nullptr;
    auto* r = new (m) Record;
    r->plan = &pl, r->hash = hash, r->size = (uint32_t)end;
    r->handles = (uint32_t*)(m + o_handles), r->at = (uint32_t*)(m + o_at), r->fp = (uint64_t*)(m + o_fp);
    r->imgs = (VkDescriptorImageInfo*)(m + o_imgs), r->empty = (VkDescriptorImageInfo*)(m + o_empty);
    r->in = (StorageIn*)(m + o_in), r->bufs = (VkDescriptorBufferInfo*)(m + o_bufs), r->pools = (void**)(m + o_pools);
    r->texs = (Texture**)(m + o_texs), r->wrote = (const Texture**)(m + o_wrote), r->depth = (DescWriter::DepthSample*)(m + o_depth);
    if (!keep_storage(*r, pools)) return std::free(m), nullptr;
    std::copy(g->handles, g->handles + n, r->handles);
    for (size_t i = 0; i < ne; i++) r->at[i] = at[i], r->fp[i] = desc_fp()[at[i]], r->imgs[i] = out.imgs[at[i]];
    std::copy(empty.begin(), empty.end(), r->empty);
    for (size_t i = 0; i < nt; i++) r->texs[i] = const_cast<Texture*>(texs[i]);
    std::copy(out.depth_samples.begin(), out.depth_samples.end(), r->depth);
    r->elements = (uint16_t)ne, r->textures = (uint16_t)nt, r->depths = (uint16_t)nd;
    r->wgen = texture_written_generation() - 1;   // (worked out at its first use)
    r->reg = reg, r->dgen = dgen, r->sgen = desc_samp_seen, r->sframe = tex_memo_samp_frame(), r->epoch = epoch;
    r->empty_fp = (uint64_t)texture_slot_version(0) << 20;
    r->fragile = desc_texs_fragile, r->unbindable = out.unbindable_image, r->dummy = desc_fp_dummy;
    r->id = ++g->ids, r->used = (uint32_t)texture_frame_no();
    r->chain = g->buckets[hash & (kBuckets - 1)], g->buckets[hash & (kBuckets - 1)] = r;
    g->bytes += end, g->records++;
    return r;
}

/// r was this draw's: the one before it leads to it from now on
inline void follow(Record* r) {
    Record* q = g->prev;
    if (q && q->next[0] != r) q->next[1] = q->next[0], q->next[0] = r;
    g->prev = r;
    if (const Record* n = r->next[0]) {   // (its lines asked for while this draw is recorded)
        const char* c = (const char*)n;
        for (int i = 0; i < 12; i++) __builtin_prefetch(c + 64 * i);
    }
}
/// The program as bound when r was used: what program() compares
inline void note_program(Record& r, const NvnState& s) {
    r.picked = g->picked == r.plan->p && r.plan->answers_seen;
    if (!r.picked) return;
    r.prog = s.prog, r.mesh = g->mesh, r.tonemap = scene_tonemap_on(), r.nvattr = s.nvattr;
    std::memcpy(r.types, g->types, 8), std::memcpy(r.vattr, s.vattr, sizeof r.vattr);
}

void report() {
    const uint64_t f = texture_frame_no();
    if (f == g->frame) return;
    g->frame = f;
    if (f - g->said < 1200) return;
    Stats& t = g->st;
    g->said = f;
    if (t.draws < 1000) return;
    const double d = (double)t.draws;
    logf("vk: draw reuse (DREUSE2): of %lld descriptor builds %.1f%% reused (%.1f%% guessed from the draw before, %.1f%% with their program), "
         "%.1f%% new (%.1f%% seen for the first time), %.1f%% with other storage buffers, %.1f%% with a texture changed, %.1f%% never kept, %.1f%% not kept this time; "
         "%.2f us a reused one, %.2f us a built one; uniform buffers %lld short, %lld long; handle tables %lld read, %lld kept; "
         "%zu records, %zu KB, room made %lld times, all let go %lld times%s", (long long)t.draws, 100.0 * (double)(t.guessed + t.found) / d, 100.0 * (double)t.guessed / d,
         100.0 * (double)t.picked / d, 100.0 * (double)(t.made + t.first) / d, 100.0 * (double)t.first / d, 100.0 * (double)t.storage / d, 100.0 * (double)t.stale / d,
         100.0 * (double)t.never / d, 100.0 * (double)t.unkept / d, t.n_hit ? (double)t.ns_hit / (double)t.n_hit / 1000.0 : 0.0,
         t.n_miss ? (double)t.ns_miss / (double)t.n_miss / 1000.0 : 0.0, (long long)t.ub_fast, (long long)t.ub_slow,
         (long long)(t.runs - t.runs_kept), (long long)t.runs_kept, g->records, g->bytes >> 10, (long long)t.sweeps, (long long)t.flushes,
         mode() == 2 ? (t.differ ? "; CHECK: some differed" : "; check: all the same") : "");
    if (mode() == 2) logf("vk: draw reuse check: %lld compared, %lld differed", (long long)t.checked, (long long)t.differ);
    {   // (the programs whose draws were not seen before most often: what changes from frame to frame in them)
        std::vector<std::pair<int64_t, Plan*>> top;
        for (Plan* pl : g->all)
            if (pl && pl->fresh) top.push_back({pl->fresh, pl});
        std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::string line;
        for (size_t i = 0; i < top.size() && i < 6; i++) {
            int from[5]{};
            for (const HandleSrc& h : top[i].second->handles) from[(int)h.from]++;
            char b[160];
            snprintf(b, sizeof b, " %016llx %lld (textures bound %d, from memory %d, tables %d, %u elements)", (unsigned long long)top[i].second->p->key,
                     (long long)top[i].first, from[1] + from[2], from[3], from[4], top[i].second->images);
            line += b;
        }
        for (auto& [n, pl] : top) pl->fresh = 0;
        if (!line.empty()) logf("vk: draw reuse: draws seen for the first time, by program:%s", line.c_str());
    }
    t = {};
}
void differs(const Program& p, const char* what, long long a, long long b) {
    if (++g->st.differ <= 24) logf("vk: draw reuse (check): program %016llx: %s: reused %llx, built %llx", (unsigned long long)p.key, what, a, b);
}
/// (check) the record's result against the long way's, which is what is used
void compare(const NvnState& s, const Program& p) {
    const std::vector<VkDescriptorImageInfo> imgs = dw().imgs;
    const std::vector<VkDescriptorBufferInfo> bufs = dw().bufs;
    std::vector<const Texture*> sampled = draw_sampled();
    const size_t depths = dw().depth_samples.size();
    const bool unbindable = dw().unbindable_image;
    const Plan* pl = g->prev->plan;
    build_descriptors(s, p);
    g->st.checked++;
    const DescWriter& out = dw();
    if (imgs.size() != out.imgs.size() || bufs.size() != out.bufs.size() || out.writes.size() != pl->writes.size())
        return differs(p, "its descriptors' count", (long long)imgs.size(), (long long)out.imgs.size());
    for (size_t i = 0; i < out.writes.size(); i++)
        if (out.writes[i].descriptorType != pl->writes[i].type || out.writes[i].descriptorCount != pl->writes[i].count ||
            out.writes[i].dstBinding != i)
            return differs(p, "a write", (long long)i, (long long)out.writes[i].dstBinding);
    for (size_t i = 0; i < imgs.size(); i++)
        if (std::memcmp(&imgs[i], &out.imgs[i], sizeof imgs[i]))
            return differs(p, "an image", (long long)(uintptr_t)imgs[i].imageView, (long long)(uintptr_t)out.imgs[i].imageView);
    for (size_t i = 0; i < bufs.size(); i++) {
        if (bufs[i].range != out.bufs[i].range) return differs(p, "a buffer's range", (long long)bufs[i].range, (long long)out.bufs[i].range);
        if (bufs[i].buffer == cur->stream && out.bufs[i].buffer == cur->stream) continue;   // (a copy each)
        if (bufs[i].buffer != out.bufs[i].buffer || bufs[i].offset != out.bufs[i].offset)
            return differs(p, pl->buffers[i].storage >= 0 ? "a storage buffer" : "a uniform buffer", (long long)bufs[i].offset, (long long)out.bufs[i].offset);
    }
    std::vector<const Texture*> now = draw_sampled();
    for (auto* v : {&sampled, &now}) std::sort(v->begin(), v->end()), v->erase(std::unique(v->begin(), v->end()), v->end());
    if (sampled != now) return differs(p, "the GPU-written textures it samples", (long long)sampled.size(), (long long)now.size());
    if (depths != out.depth_samples.size()) return differs(p, "its depth textures", (long long)depths, (long long)out.depth_samples.size());
    if (unbindable != out.unbindable_image) return differs(p, "an unbindable image", unbindable, out.unbindable_image);
}

/// The draw's program, guessed from the draw before it: null when program_for has to pick it
const Program* program(const NvnState& s, bool mesh, const uint8_t types[8]) {
    if (!usable()) return nullptr;
    g->pending = nullptr, g->picked = nullptr;
    g->mesh = mesh, std::memcpy(g->types, types, 8);
    Record* q = g->prev;
    if (!q || !s.has_prog) return nullptr;
    for (Record* r : q->next) {
        if (!r || r->dead || !r->picked || r->mesh != mesh || r->prog.serial != s.prog.serial || std::memcmp(r->types, types, 8) || r->nvattr != s.nvattr ||
            std::memcmp(&r->prog, &s.prog, sizeof r->prog) || std::memcmp(r->vattr, s.vattr, sizeof r->vattr) || r->tonemap != scene_tonemap_on())
            continue;
        if (!read_handles(s, *r->plan, r->handles)) continue;
        if (r->reg != registrations_generation()) {   // (what the variant was picked by is the slots' textures too)
            bool same = true;
            for (uint32_t i = 0; i < r->elements && same; i++)
                same = !r->handles[r->at[i]] || texture_slot_version((int)(r->fp[i] & 0xFFFFF)) == (uint32_t)(r->fp[i] >> 20);
            if (!same) continue;
        }
        g->pending = r;
        return r->plan->p;
    }
    return nullptr;
}

/// build_descriptors for a draw, from its record where it has one
void build(const NvnState& s, const Program& p) {
    if (!usable()) return build_descriptors(s, p);
    Stats& t = g->st;
    const bool timed = !(t.draws++ & 63);
    const int64_t t0 = timed ? prof_now() : 0;
    Record* r = g->pending;
    g->pending = nullptr;
    const Plan* pl = r && r->plan->p == &p ? r->plan : nullptr;
    if (!pl) {
        r = nullptr;
        pl = plan_of(s, p);
        if (pl->why_not) {
            t.never++;
            if (const_cast<Plan*>(pl)->never++ == 0) {
                static int told;
                if (told++ < 40) logf("vk: draw reuse: program %016llx is never kept: %s", (unsigned long long)p.key, pl->why_not);
            }
            return build_descriptors(s, p), report();
        }
        if (g->prev)
            for (Record* c : g->prev->next)
                if (!r && c && !c->dead && c->plan == pl && read_handles(s, *pl, c->handles)) r = c;
    } else {
        t.picked++;
    }
    const bool guessed = r != nullptr;
    uint32_t hash = 0;
    if (!r) {
        read_handles(s, *pl, nullptr);
        hash = hash_of(*pl, g->handles);
        for (r = g->buckets[hash & (kBuckets - 1)]; r; r = r->chain)
            if (r->hash == hash && !r->dead && r->plan == pl && !std::memcmp(r->handles, g->handles, pl->images * 4)) break;
    }
    Served how = Served::Textures;
    if (r && (how = serve(s, p, *r)) == Served::Yes) {
        (guessed ? t.guessed : t.found)++;
        if (g->picked) note_program(*r, s);
        follow(r);
        if (timed) t.ns_hit += prof_now() - t0, t.n_hit++;
        if (mode() == 2) compare(s, p);
        return report();
    }
    // (built, and kept. What it leans on is read before it, so whatever changes meanwhile is seen at its next use)
    bool to_keep = true;
    if (!r) {   // (one not seen before may never come again: kept the second time)
        uint32_t& once = g->once[(hash >> 12) & 16383];
        to_keep = once == hash, once = hash;
        if (!to_keep) t.first++, const_cast<Plan*>(pl)->fresh++;
        else read_storage(s, *pl);
    } else if (guessed) {
        hash = r->hash;   // (g->handles are its own: what it was found by)
    }
    if (!to_keep) {
        build_descriptors(s, p);
        if (timed) t.ns_miss += prof_now() - t0, t.n_miss++;
        return report();
    }
    const uint64_t reg = registrations_generation(), dgen = texture_destroy_generation(), pools = memory_pool_generations();
    const uint32_t epoch = texture_epoch();
    g->other.clear(), mismatched = &g->other, mismatches = 0, desc_nothing = 0;   // (counted by desc_tex_note)
    build_descriptors(s, p);
    Record* now = nullptr;
    if (r && how == Served::Storage) {   // (its textures stand: its other storage buffers beside the ones it had)
        if (keep_storage(*r, pools)) now = r, r->used = (uint32_t)texture_frame_no();
    } else {
        if (r) r->dead = true, r->picked = false;
        now = keep(*pl, hash, reg, dgen, epoch, pools, desc_nothing);
        if (now) t.made += !r;
    }
    mismatched = nullptr;
    if (now) {
        if (g->picked) note_program(*now, s);
        follow(now);
    } else {
        t.unkept++;
    }
    if (timed) t.ns_miss += prof_now() - t0, t.n_miss++;
    report();
}

/// A draw whose program is picked the usual way: nothing is guessed for it, but what program_for gives is kept with its record
const Program* no_guess(bool mesh, const uint8_t types[8]) {
    if (!usable()) return nullptr;
    g->pending = nullptr, g->picked = nullptr;
    g->mesh = mesh, std::memcpy(g->types, types, 8);
    return nullptr;
}
void note_picked(const Program* p) {
    if (g && usable()) g->picked = p;
}
void check_program(const Program* guessed, const Program* picked) {
    g->st.checked++;
    if (guessed != picked) differs(*guessed, "its program's variant", (long long)guessed->variant, picked ? (long long)picked->variant : 0);
}

}   // namespace dreuse
void dreuse_mismatch(const Texture* tex) {
    if (!dreuse::mismatched) return;
    dreuse::mismatches++;
    auto& v = *dreuse::mismatched;
    if (std::find(v.begin(), v.end(), tex) == v.end()) v.push_back(tex);
}
