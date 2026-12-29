#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""AMD FSR 4.1.2 Lite's shaders made over for a GPU without a dot product instruction (gfx10.1: the base PS5), into lite_sets.bin.

    python3 make_sets.py <beamng-fsr4-linux's assets/lite> [lite_sets.bin]      (needs SPIRV-Tools' spirv-dis, -as, -opt, -val and python's zstandard)

In: the SPIR-V programs and the weights of github.com/Mob1K7105/beamng-fsr4-linux, assets/lite/t1080_m0 (AMD's own, taken from the FSR SDK
2.4.0's amd_fidelityfx_upscaler_dx12.dll, which AMD's SDK notice lists under its MIT terms: AMD-SDK-LICENSE.md, NOTICE.md).

The network is AMD's, and so is every number it works out: the sums below are the same integers, and the made-over sets give the same picture
bit for bit (checked against the originals on a software Vulkan driver). What changes is how they are worked out:

  1. its 4 x 8-bit dot products (up to 2112 for a pixel of a layer) become sums of packed 16-bit products. gfx10.1 has no dot product
     instruction, and the driver's stand-in for one takes ten times as long; it does have a packed multiply-add that does two products at once.
     The products are put in as many groups as the weights ask for, so that no group can leave 16 bits whatever the picture holds, and the
     groups are added in 32 bits;
  2. the loops are laid out and the weights a program always reads from the same place are written into it (the groups come from them);
  3. the two layers that look at a pixel's neighbours tested for the picture's edge and had a second, slower road for it. The edge cells are
     zeroed before each of them, and a product with 0 adds nothing: the first road alone gives the same sums;
  4. a set for outputs up to 2560x1440 beside AMD's 1920x1080 and 3840x2160 (the sizes are a function of the output's: for 3840x2160 the
     function gives AMD's own set). At 1440p it takes 42 MB for the network's layers instead of the 95 MB of the 4K set;
  5. the depth is taken with the near plane at 1, as the renderer's other passes have it (AMD's build of these programs has it at 0).
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

M32 = 0xffffffff
SIZES = ((1920, 1080), (2560, 1440), (3840, 2160))
WHOLE = ("spd",)                                                                                      # (as AMD's, the same for every size)
SIZED = ("prepass_portable", "pass0_post", "pass1_post", "pass1_post_b", "pass2_post", "pass3_post")   # (as AMD's, for the size)
LAYERS = ("pass1", "pass2", "pass3", "postpass")                                                      # (made over)
TOK = re.compile(r'"(?:[^"\\]|\\.)*"|\S+')


def run(*a):
    r = subprocess.run(a, capture_output=True, text=True)
    if r.returncode:
        sys.exit("%s: %s" % (" ".join(a[:2]), r.stderr[:2000]))
    return r.stdout


# ---- a module as lists of [result, op, operands] ----

class I:
    __slots__ = ("r", "op", "a")

    def __init__(self, r, op, a):
        self.r, self.op, self.a = r, op, a

    def text(self):
        return ("%s = " % self.r if self.r else "") + self.op + (" " + " ".join(self.a) if self.a else "")


class Mod:
    """head: all before the first function; fns: the functions, blocks of [label, ..., terminator]"""

    def __init__(self, path):
        ins = []
        for line in run("spirv-dis", "--raw-id", "--no-color", "--no-header", path).splitlines():
            k = TOK.findall(line)
            if k:
                ins.append(I(k[0], k[2], k[3:]) if len(k) > 2 and k[1] == "=" else I(None, k[0], k[1:]))
        self.next = max(int(i.r[1:]) for i in ins if i.r) + 1
        n = next(n for n, i in enumerate(ins) if i.op == "OpFunction")
        self.head, self.fns = ins[:n], []
        for i in ins[n:]:
            if i.op == "OpFunction":
                self.fns.append({"head": [i], "blocks": []})
            elif i.op == "OpLabel":
                self.fns[-1]["blocks"].append([i])
            elif i.op == "OpFunctionEnd":
                self.fns[-1]["end"] = i
            elif self.fns[-1]["blocks"]:
                self.fns[-1]["blocks"][-1].append(i)
            else:
                self.fns[-1]["head"].append(i)

    def new(self):
        self.next += 1
        return "%%%d" % (self.next - 1)

    def save(self, path):
        out = list(self.head)
        for f in self.fns:
            out += f["head"] + [i for b in f["blocks"] for i in b] + [f["end"]]
        with open(path + ".asm", "w") as f:
            f.write("\n".join(i.text() for i in out) + "\n")
        run("spirv-as", "--target-env", "spv1.3", "--preserve-numeric-ids", "-o", path, path + ".asm")

    def add(self, op, *a):
        a = [str(x) for x in a]
        for i in self.head:
            if i.op == op and i.a == a:
                return i.r
        self.head.append(I(self.new(), op, a))
        return self.head[-1].r

    def capability(self, c):
        if not any(i.op == "OpCapability" and i.a == [c] for i in self.head):
            self.head.insert(0, I(None, "OpCapability", [c]))

    def uint(self):
        return next(i.r for i in self.head if i.op == "OpTypeInt" and i.a == ["32", "0"])

    def constants(self):
        u = self.uint()
        return {i.r: int(i.a[1]) & M32 for i in self.head if i.op == "OpConstant" and i.a[0] == u}

    def variables(self, name):
        names = {i.a[0]: i.a[1].strip('"') for i in self.head if i.op == "OpName"}
        v = {i.r for i in self.head if i.op == "OpVariable"}
        return {k for k, n in names.items() if n.startswith(name) and k in v}

    def builtins(self):
        return {i.a[0]: i.a[2] for i in self.head if i.op == "OpDecorate" and len(i.a) > 2 and i.a[1] == "BuiltIn"}

    def rename(self, ren):
        if ren:
            for f in self.fns:
                for b in f["blocks"]:
                    for i in b:
                        i.a = [ren.get(x, x) for x in i.a]


# ---- 4: the sizes ----

def size_words(w, h):
    a, b = (w // 2 + 2) * 16, (w // 4 + 2) * 16            # (the rows of the two layer sizes, a cell of border around each layer)
    big, small = a * (h // 2 + 2), b * (h // 4 + 2)        # (the layers)
    t = {}
    for name, v in (("w", w), ("h", h)):
        for k in (2, 4):
            for d in (-1, 0, 1):
                t[name, k, d] = v // k + d
    t["a"], t["b"] = a, b
    for k in range(0, 16, 4):
        t["big", k], t["2 big", k], t["small", k], t["2 big + small", k] = big + k, 2 * big + k, small + k, 2 * big + small + k
    return t


def resize(src, dst, w, h):
    """the 1920x1080 program for another largest output"""
    here, there = size_words(1920, 1080), size_words(w, h)
    m = {}
    for k, v in here.items():
        if m.setdefault(v, there[k]) != there[k]:
            sys.exit("two meanings for %d" % v)
    mod = Mod(src)
    u = mod.uint()
    for i in mod.head:
        if i.op == "OpConstant" and i.a[0] == u and i.a[1].isdigit() and int(i.a[1]) in m:
            i.a[1] = str(m[int(i.a[1])])
    mod.save(dst)


# ---- 5: the depth's direction ----

def nearest_is_one(m):
    """the program that looks for the nearest of nine depths takes the largest, not the smallest: the renderer's depth is 1 at the near plane"""
    image = {i.r for f in m.fns for b in f["blocks"] for i in b if i.op == "OpLoad" and i.a[1] in m.variables("r_depth")}
    depth, n = set(), 0
    for f in m.fns:
        for b in f["blocks"]:
            for i in b:
                if i.op == "OpImageFetch" and i.a[1] in image or i.op in ("OpCompositeExtract", "OpSelect") and any(x in depth for x in i.a[1:]):
                    depth.add(i.r)
                if i.op == "OpFOrdLessThan" and i.a[1] in depth and i.a[2] in depth:
                    i.op, n = "OpFOrdGreaterThan", n + 1
    if n != 8:
        sys.exit("the depths compared %d times, not 8" % n)


# ---- 3: the borders' second road ----

def first_road(m):
    at = {b[0].r: b for b in m.fns[0]["blocks"]}
    for b in m.fns[0]["blocks"]:
        t = b[-1]
        if t.op == "OpBranchConditional" and sum(i.op == "OpSDot" for i in at[t.a[1]]) >= 576:
            t.a[0] = m.add("OpConstantTrue", m.add("OpTypeBool"))


# ---- 2: loops laid out, weights written in ----

def zero_z(m):
    """the dispatches have one group in z: the z of the group and of the thread is 0"""
    b, c = m.builtins(), m.constants()
    want = {k for k, v in b.items() if v in ("GlobalInvocationId", "WorkgroupId", "LocalInvocationId")}
    zero, chains, ren = m.add("OpConstant", m.uint(), 0), set(), {}
    for f in m.fns:
        for bl in f["blocks"]:
            for i in list(bl):
                if i.op == "OpAccessChain" and i.a[1] in want and c.get(i.a[2]) == 2:
                    chains.add(i.r)
                if i.op == "OpLoad" and i.a[1] in chains:
                    ren[i.r] = zero
                    bl.remove(i)
                if i.op == "OpLoad" and i.a[1] in want:
                    sys.exit("an id read whole")
    m.rename(ren)


def unroll(m):
    """loops with a constant count and one path through them, laid out one turn after the other"""
    val = m.constants()
    fold = {"OpIAdd": lambda x, y: (x + y) & M32, "OpIMul": lambda x, y: (x * y) & M32, "OpIEqual": lambda x, y: int(x == y),
            "OpINotEqual": lambda x, y: int(x != y), "OpULessThan": lambda x, y: int(x < y), "OpUGreaterThanEqual": lambda x, y: int(x >= y),
            "OpShiftLeftLogical": lambda x, y: (x << (y & 31)) & M32}
    for f in m.fns:
        while True:
            blocks = f["blocks"]
            at = {b[0].r: b for b in blocks}
            heads = [b for b in blocks if any(i.op == "OpLoopMerge" for i in b)]
            if not heads:
                break
            for h in heads[::-1]:
                merge = next(i for i in h if i.op == "OpLoopMerge").a[0]
                path, cur, leave, plain = [], h, None, True
                while plain:
                    path.append(cur)
                    t = cur[-1]
                    if t.op == "OpBranch":
                        nx = t.a[0]
                    elif t.op == "OpBranchConditional" and merge in t.a[1:3] and leave is None:
                        nx = t.a[2] if t.a[1] == merge else t.a[1]
                        leave = (cur[0].r, t.a[1] == merge)
                    else:
                        plain = False
                        break
                    if nx == h[0].r:
                        break
                    cur = at[nx]
                    if cur in path or any(i.op in ("OpLoopMerge", "OpSelectionMerge", "OpPhi") for i in cur):
                        plain = False
                before = [b for b in blocks if b not in path and h[0].r in b[-1].a]
                if not plain or leave is None or len(before) != 1:
                    continue
                phis = [i for i in h if i.op == "OpPhi"]
                came = lambda p, label: next(p.a[k] for k in range(1, len(p.a), 2) if p.a[k + 1] == label)
                flat, ren, cv, turn, out = [], {}, dict(val), 0, False
                while not out:
                    now = {p.r: came(p, before[0][0].r) if not turn else ren.get(came(p, path[-1][0].r), came(p, path[-1][0].r)) for p in phis}
                    ren.update(now)
                    for x, y in now.items():
                        cv.pop(x, None)
                        if y in cv:
                            cv[x] = cv[y]
                    for b in path:
                        for i in b[1:]:
                            if i.op in ("OpPhi", "OpLoopMerge", "OpBranch"):
                                continue
                            if i.op == "OpBranchConditional":
                                out = bool(cv[ren.get(i.a[0], i.a[0])]) == leave[1]
                                continue
                            a, r = [ren.get(x, x) for x in i.a], None
                            if i.r:
                                r = ren[i.r] = m.new()
                                if i.op in fold and len(a) == 3 and a[1] in cv and a[2] in cv:
                                    cv[r] = fold[i.op](cv[a[1]], cv[a[2]])
                            flat.append(I(r, i.op, a))
                        if out:
                            break
                    turn += 1
                    if turn > 4096:
                        sys.exit("a loop without an end")
                h[1:] = flat + [I(None, "OpBranch", [merge])]
                f["blocks"] = [b for b in blocks if b is h or b not in path]
                for b in f["blocks"]:
                    if b is not h:
                        for i in b:
                            i.a = [ren.get(h[0].r if i.op == "OpPhi" and x == leave[0] else x, h[0].r if i.op == "OpPhi" and x == leave[0] else x)
                                   for x in i.a]
                break
            else:
                sys.exit("a loop is left")
            join_blocks(f)


def join_blocks(f):
    while True:
        blocks, preds = f["blocks"], {}
        for b in blocks:
            for x in b[-1].a:
                preds.setdefault(x, []).append(b)
        merges = {x for b in blocks for i in b if i.op in ("OpSelectionMerge", "OpLoopMerge") for x in i.a[:2]}
        for b in blocks:
            if b[-1].op != "OpBranch":
                continue
            t = next(x for x in blocks if x[0].r == b[-1].a[0])
            if t[0].r in merges or len(preds[t[0].r]) != 1 or t is b or any(i.op == "OpLoopMerge" for i in t):
                continue
            ren = {i.r: i.a[1] for i in t if i.op == "OpPhi"}
            b[-1:] = [i for i in t[1:] if i.op != "OpPhi"]
            blocks.remove(t)
            for x in blocks:
                for i in x:
                    i.a = [b[0].r if y == t[0].r and i.op == "OpPhi" else ren.get(y, y) for y in i.a]
            break
        else:
            return


def weights_in(m, words):
    """a load from the weights at a constant place: the constant"""
    init, c, u, ty, chains, ren = m.variables("InitializerBuffer"), m.constants(), m.uint(), {i.r: i for i in m.head}, {}, {}
    for f in m.fns:
        for bl in f["blocks"]:
            for i in list(bl):
                if i.op == "OpAccessChain" and i.a[1] in init:
                    chains[i.r] = i.a
                if i.op == "OpLoad" and i.a[1] in chains and chains[i.a[1]][3] in c:
                    at = c[chains[i.a[1]][3]]
                    if ty[i.a[0]].op == "OpTypeInt":
                        ren[i.r] = m.add("OpConstant", u, words[at])
                    else:
                        ren[i.r] = m.add("OpConstantComposite", i.a[0], *[m.add("OpConstant", u, words[4 * at + k]) for k in range(4)])
                    bl.remove(i)
    m.rename(ren)


# ---- 1: the dot products ----

def bytes_of(w):
    return [((w >> (8 * k)) & 255) - (((w >> (8 * k)) & 128) << 1) for k in range(4)]


def fits(ws):
    """whether the sum of these weights' products stays in 16 bits for every input from -128 to 127"""
    return sum(127 * w if w > 0 else -128 * w for w in ws) <= 32767 and sum(128 * w if w > 0 else -127 * w for w in ws) <= 32768


def value(m, defs, const, x, ids):
    """what an address comes to for one thread"""
    if x in const:
        return const[x]
    i = defs[x]
    if i.op == "OpLoad":
        ac = defs[i.a[1]]
        return ids[m.builtins()[ac.a[1]]][const[ac.a[2]]]
    a = [value(m, defs, const, y, ids) for y in i.a[1:]]
    signed = lambda v: v - (1 << 32) if v >> 31 else v
    if i.op in ("OpSDiv", "OpSRem"):
        p, q = signed(a[0]), signed(a[1])
        d = abs(p) // abs(q) * (-1 if (p < 0) != (q < 0) else 1)
        return (d if i.op == "OpSDiv" else p - d * q) & M32
    return {"OpIAdd": lambda: a[0] + a[1], "OpIMul": lambda: a[0] * a[1], "OpShiftLeftLogical": lambda: a[0] << a[1],
            "OpShiftRightLogical": lambda: a[0] >> a[1], "OpBitwiseOr": lambda: a[0] | a[1], "OpBitwiseAnd": lambda: a[0] & a[1]}[i.op]() & M32


# (pass 1's last layer: each of four threads works out other channels, so its weights are read, not written in. A second copy of those words lies
# behind the file's own, taken apart already: two words of 16-bit pairs for each)
READ_FROM, READ_TO = 1216, 1728


def packed(m, words):
    """every sum of dot products as groups of packed 16-bit products; returns the numbers for the log"""
    m.capability("Int16")
    u, s16, s32 = m.uint(), m.add("OpTypeInt", 16, 1), m.add("OpTypeInt", 32, 1)
    v2 = m.add("OpTypeVector", s16, 2)
    const, init = m.constants(), m.variables("InitializerBuffer")
    pair = lambda a, b: m.add("OpConstantComposite", v2, m.add("OpConstant", s16, a), m.add("OpConstant", s16, b))
    word = lambda v: m.add("OpConstant", u, v & M32)
    eight, n = pair(8, 8), dict(dots=0, sums=0, products=0, groups=0)
    sys.setrecursionlimit(100000)
    for f in m.fns:
        defs, users, where = {}, {}, {}
        for bl in f["blocks"]:
            for i in bl:
                if i.r:
                    defs[i.r], where[i.r] = i, bl[0].r
                for x in i.a:
                    users[x] = users.get(x, 0) + 1
        for bi, bl in enumerate(f["blocks"]):
            here = bl[0].r
            single = {x for i in bl if i.op == "OpIAdd" and i.a[0] == u for x in i.a[1:] if users.get(x) == 1 and where.get(x) == here}
            known = {}

            def has_dots(r):
                if r not in known:
                    known[r] = False
                    i = defs.get(r)
                    if i is not None and where[r] == here:
                        known[r] = i.op == "OpSDot" or i.op == "OpIAdd" and i.a[0] == u and any(x in single and has_dots(x) for x in i.a[1:])
                return known[r]

            def gather(r, dots, rest, inner):
                for x in defs[r].a[1:]:
                    if x in single and defs[x].op == "OpSDot":
                        dots.append(x)
                        inner.add(x)
                    elif x in single and has_dots(x):
                        inner.add(x)
                        gather(x, dots, rest, inner)
                    else:
                        rest.append(x)

            sums, gone = {}, set()
            for i in bl:
                if i.op == "OpIAdd" and i.a[0] == u and has_dots(i.r) and i.r not in single:
                    d, rest = [], []
                    gather(i.r, d, rest, gone)
                    sums[i.r] = (d, rest)
                elif i.op == "OpSDot" and i.r not in single:
                    sums[i.r] = ([i.r], [])
            if not sums:
                continue
            new, halves = [], {}

            def put(op, *a):
                new.append(I(m.new(), op, [str(x) for x in a]))
                return new[-1].r

            def split(x):   # (a word of four bytes: bytes 0 and 2, bytes 1 and 3, each as two 16-bit numbers)
                if x not in halves:
                    v = put("OpBitcast", v2, x)
                    odd = put("OpShiftRightArithmetic", v2, v, eight)
                    halves[x] = (put("OpShiftRightArithmetic", v2, put("OpShiftLeftLogical", v2, v, eight), eight), odd)
                return halves[x]

            for i in bl:
                if i.r in gone and i.r not in sums:
                    continue
                if i.r not in sums:
                    new.append(i)
                    continue
                dots, rest = sums[i.r]
                n["sums"] += 1
                n["dots"] += len(dots)
                acc = None

                def total(x):
                    nonlocal acc
                    acc = x if acc is None else put("OpIAdd", u, acc, x)

                def close(group, lanes):
                    s = None
                    for x, w in group:
                        p = put("OpIMul", v2, x, w)
                        s = p if s is None else put("OpIAdd", v2, p, s)
                        n["products"] += 1
                    n["groups"] += 1
                    for lane in lanes:
                        total(put("OpBitcast", u, put("OpSConvert", s32, put("OpCompositeExtract", s16, s, lane))))

                for x in rest:
                    total(x)
                terms, read = [], []
                for d in dots:
                    a, b = defs[d].a[1:3]
                    if a in const:
                        a, b = b, a
                    if b not in const:
                        read.append((a, b))
                        continue
                    w = bytes_of(const[b])
                    terms += [(len(terms) + k, a, k, w[k], w[k + 2]) for k in (0, 1) if w[k] or w[k + 2]]
                groups = []
                for t in sorted(terms, key=lambda t: -max(abs(t[3]), abs(t[4]))):
                    for g in groups:
                        if fits([x[3] for x in g] + [t[3]]) and fits([x[4] for x in g] + [t[4]]):
                            g.append(t)
                            break
                    else:
                        groups.append([t])
                for g in groups:
                    close([(split(t[1])[t[2]], pair(t[3], t[4])) for t in sorted(g)], [k for k in (0, 1) if any(t[3 + k] for t in g)])
                if read:
                    if len(words) == words.file:   # (the second copy, once)
                        for k in range(READ_FROM, READ_TO):
                            w = bytes_of(words[k])
                            words.append(w[0] & 0xffff | (w[2] & 0xffff) << 16)
                            words.append(w[1] & 0xffff | (w[3] & 0xffff) << 16)
                    chain = [defs[defs[b].a[1]] for _, b in read]
                    if any(c.op != "OpAccessChain" or c.a[1] not in init for c in chain):
                        sys.exit("a factor that is no weight")
                    every = sorted({tuple(value(m, defs, const, c.a[3], {"LocalInvocationId": (t % 64, t // 64, 0), "WorkgroupId": (3, 5, 0)})
                                          for c in chain) for t in range(128)})
                    if not all(READ_FROM <= x < READ_TO for s in every for x in s):
                        sys.exit("weights from another place")
                    terms = [(k, h, [(bytes_of(words[s[k]])[h], bytes_of(words[s[k]])[h + 2]) for s in every]) for k in range(len(read)) for h in (0, 1)]
                    groups = []
                    for t in sorted(terms, key=lambda t: -max(max(abs(p), abs(q)) for p, q in t[2])):
                        for g in groups:
                            if all(fits([x[2][s][k] for x in g] + [t[2][s][k]]) for s in range(len(every)) for k in (0, 1)):
                                g.append(t)
                                break
                        else:
                            groups.append([t])
                    apart = []
                    for c in chain:
                        at = put("OpIAdd", u, put("OpShiftLeftLogical", u, c.a[3], word(1)), word(words.file - 2 * READ_FROM))
                        apart.append([put("OpBitcast", v2, put("OpLoad", u, put("OpAccessChain", c.a[0], c.a[1], c.a[2], x)))
                                      for x in (at, put("OpIAdd", u, at, word(1)))])
                    for g in groups:
                        close([(split(read[k][0])[h], apart[k][h]) for k, h, _ in sorted(g, key=lambda t: t[:2])], (0, 1))
                if acc is not None and new[-1].r == acc and acc not in rest:
                    new[-1].r = i.r   # (the sum keeps its name)
                else:
                    new.append(I(i.r, "OpCopyObject", [u, acc if acc is not None else word(0)]))
            f["blocks"][bi] = new
    m.head = [i for i in m.head if not (i.op == "OpCapability" and i.a[0].startswith("DotProduct") or i.op == "OpExtension" and "integer_dot_product" in i.a[0])]
    return n


class Words(list):
    file = 0   # (how many there are in AMD's file)


FOLD = ("--ccp --simplify-instructions --scalar-replacement=0 --eliminate-local-single-block --eliminate-local-single-store --ssa-rewrite --ccp "
        "--eliminate-dead-branches --merge-blocks --simplify-instructions --redundancy-elimination --eliminate-dead-code-aggressive --ccp "
        "--simplify-instructions --eliminate-dead-branches --merge-blocks --eliminate-dead-code-aggressive").split()


def make_layer(src, dst, words, tmp):
    t = lambda k: os.path.join(tmp, "%s.spv" % k)

    def step(a, b, *what):
        m = Mod(a)
        r = [w(m) for w in what]
        m.save(b)
        return r[-1]
    run("spirv-opt", src, "-o", t(1), "--inline-entry-points-exhaustive", "--eliminate-dead-functions")
    step(t(1), t(2), first_road, zero_z)
    run("spirv-opt", t(2), "-o", t(3), "--ccp", "--eliminate-dead-branches", "--merge-blocks", "--simplify-instructions", "--eliminate-dead-code-aggressive")
    step(t(3), t(4), unroll)
    run("spirv-opt", t(4), "-o", t(5), *FOLD)
    step(t(5), t(6), lambda m: weights_in(m, words))
    run("spirv-opt", t(6), "-o", t(7), *FOLD, "--compact-ids")
    n = step(t(7), t(8), lambda m: packed(m, words))
    run("spirv-opt", t(8), "-o", dst, "--eliminate-dead-code-aggressive", "--compact-ids")
    run("spirv-val", "--target-env", "vulkan1.3", dst)
    return n


# ---- the file: "F4LT", the sets' sizes, then each program (its name, its set, where), all as one zstd frame ----

def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    assets = os.path.join(sys.argv[1], "t1080_m0")
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "lite_sets.bin")
    files = []
    with open(os.path.join(assets, "initializer.bin"), "rb") as f:
        raw = f.read()
    words = Words(struct.unpack("<%dI" % (len(raw) // 4), raw))
    words.file = len(words)
    read = lambda p: open(p, "rb").read()
    for name in WHOLE:
        files.append((name, 0xffff, read(os.path.join(assets, name + ".spv"))))
    with tempfile.TemporaryDirectory() as tmp:
        for k, (w, h) in enumerate(SIZES):
            for name in SIZED + LAYERS:
                a, b = os.path.join(tmp, "in.spv"), os.path.join(tmp, "out.spv")
                resize(os.path.join(assets, name + ".spv"), a, w, h)
                if name in LAYERS:
                    n = make_layer(a, b, words, tmp)
                    print("%4d %-9s %4d dot products in %3d sums: %4d packed products in %3d groups" % (h, name, n["dots"], n["sums"], n["products"], n["groups"]))
                else:
                    if name == "prepass_portable":
                        m = Mod(a)
                        nearest_is_one(m)
                        m.save(a)
                    run("spirv-val", "--target-env", "vulkan1.3", a)
                    b = a
                files.append((name, k, read(b)))
    files.append(("weights", 0xffff, struct.pack("<%dI" % len(words), *words)))
    head = 12 + 4 * len(SIZES) + 32 * len(files)
    blob = b"F4LT" + struct.pack("<II", len(SIZES), len(files)) + b"".join(struct.pack("<HH", *s) for s in SIZES)
    at = head
    for name, k, data in files:
        blob += name.encode().ljust(20, b"\0") + struct.pack("<III", k, at, len(data))
        at += len(data)
    blob += b"".join(d for _, _, d in files)
    import zstandard
    z = zstandard.ZstdCompressor(compression_params=zstandard.ZstdCompressionParameters.from_level(22, window_log=23, enable_ldm=True)).compress(blob)
    with open(out, "wb") as f:
        f.write(z)
    print("%s: %d programs, %d KB (%d KB unpacked)" % (os.path.basename(out), len(files) - 1, len(z) >> 10, len(blob) >> 10))
    keep = os.environ.get("FSR4_KEEP")   # (a test: the sets as folders, as beamng-fsr4-linux has them)
    if keep:
        for name, k, data in files:
            for j, (w, h) in enumerate(SIZES):
                if k in (0xffff, j):
                    d = os.path.join(keep, "t%d_m0" % h)
                    os.makedirs(d, exist_ok=True)
                    with open(os.path.join(d, "initializer.bin" if name == "weights" else name + ".spv"), "wb") as f:
                        f.write(data)


if __name__ == "__main__":
    main()
