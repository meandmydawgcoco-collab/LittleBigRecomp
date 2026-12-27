#!/usr/bin/env python3
"""Keeps SPU registers in local variables in the lifted SPU code.

    spu_locals.py <src/spu_gen>        converts every spu_recomp.c in place
    spu_locals.py --check <file.c>     prints the converted file

The lifter cuts an SPU program into pieces at every address something branches
to, and each instruction loads its operands from ctx->gpr[] and stores its
result there. The compiler can keep none of it in registers: a store to the
local store may change ctx for all it knows. Here the pieces that branch to each
other become one C function again, and registers are locals in it. They go back
to ctx->gpr[] before anything that can look at them there (a call, a channel, a
branch out), and come back after a call, which may have changed them.

A file already converted is left alone.
"""
import re
import sys
from pathlib import Path

MARK = "/* registers in locals: tools/spu_locals.py */"
MAX_LINES = 6000            # of one merged function: compile time
GPR = re.compile(r"ctx->gpr\[(\d+)\]")
HEAD = re.compile(r"^void (\w+)\(spu_context\* ctx\) \{$")
ASSIGN = re.compile(r"^ctx->gpr\[(\d+)\] = ")
DIRECT = re.compile(r"^\{ SPU_DIRECT\(ctx, (.*), (\w+)\); \}$")
LATCH = {"MFC_LSA": "mfc_lsa", "MFC_EAH": "mfc_eah", "MFC_EAL": "mfc_eal",
         "MFC_Size": "mfc_size", "MFC_WrTagMask": "mfc_tag_mask", "MFC_TagID": "mfc_tag"}
# what a plain statement may call or touch besides the registers
PURE_CTX = re.compile(r"spu_ls_(?:read|write)128\(ctx, |ctx->reloc_delta|ctx->gpr\[\d+\]|ctx->mfc_\w+ = ")


class Odd(Exception):
    """a shape this tool doesn't know: the piece stays as it is"""


class Node:
    __slots__ = ("kind", "text", "cond", "uses", "defs", "target", "pc", "fn", "dirty", "live")

    def __init__(self, kind, text="", cond=None, uses=(), defs=(), target=None, pc=None, fn=None):
        self.kind, self.text, self.cond = kind, text, cond
        self.uses, self.defs = frozenset(uses), frozenset(defs)
        self.target, self.pc, self.fn = target, pc, fn
        self.dirty, self.live = frozenset(), frozenset()


def regs(text):
    return {int(n) for n in GPR.findall(text)}


def local(text):
    return GPR.sub(r"r\1", text)


def is_pure(text):
    return "ctx" not in PURE_CTX.sub("", text) and "return" not in text and "goto" not in text


def split_cond(line):
    """'if (COND) REST' -> COND, REST"""
    depth, i = 0, line.index("(")
    for j in range(i, len(line)):
        depth += line[j] == "("
        depth -= line[j] == ")"
        if not depth:
            return line[i + 1:j], line[j + 1:].strip()
    raise Odd(line)


def leaves(text):
    return bool(re.search(r"SPU_DIRECT\(|SPU_RET\(|SPU_RET_REG\(|return; ?\}?$", text))


def parse(body, name):
    """the statements of one piece"""
    out = []
    for raw in body:
        line = raw.strip()
        if not line or re.fullmatch(r"/\*.*\*/;?", line):
            continue
        if m := re.fullmatch(r"(loc_\w+):", line):
            out.append(Node("label", f"{name}__{m[1]}"))
            continue
        if line.count("{") != line.count("}"):
            raise Odd(line)
        line = re.sub(r"^/\*[^*]*\*/ ", "", line)
        # 'ctx->gpr[0] = spu_link(X); { SPU_DIRECT(..); }'
        if m := re.match(r"^(ctx->gpr\[\d+\] = [^;{}]*;) (\{ SPU_DIRECT\(.*)$", line):
            parts = [m[1], m[2]]
        else:
            parts = [line]
        for p in parts:
            out.append(statement(p, name))
    if not out or out[-1].kind not in ("exit", "jump", "goto") or out[-1].cond is not None:
        out.append(Node("exit", "return;"))
    return out


def statement(p, name):
    cond = None
    if p.startswith("if ("):
        c, rest = split_cond(p)
        if not is_pure(c):
            if leaves(rest):                       # the interrupt check at a loop's head
                if GPR.search(c):
                    raise Odd(p)
                return Node("exit", rest, cond=c)
            return Node("call", p)
        cond, p = c, rest
        if not leaves(p) and not p.startswith("goto "):
            return Node("call", f"if ({cond}) {p}")
    uses = regs(cond) if cond is not None else set()
    cond = local(cond) if cond is not None else None
    if m := re.fullmatch(r"goto (loc_\w+);", p):
        return Node("goto", cond=cond, uses=uses, target=f"{name}__{m[1]}")
    if m := DIRECT.match(p):
        if regs(m[1]):
            raise Odd(p)
        return Node("jump", p, cond=cond, uses=uses, pc=m[1], fn=m[2])
    if leaves(p):
        return Node("exit", p, cond=cond, uses=uses)
    if cond is not None:
        raise Odd(p)
    if m := re.fullmatch(r"spu_wrch\(ctx, (\w+), ctx->gpr\[(\d+)\]\);", p):
        if m[1] in LATCH:
            mask = " & 0x1Fu" if m[1] == "MFC_TagID" else ""
            return Node("plain", f"ctx->{LATCH[m[1]]} = r{m[2]}._u32[0]{mask};", uses={int(m[2])})
        return Node("chan", f"spu_wrch(ctx, {m[1]}, r{m[2]});", uses={int(m[2])})
    if m := re.fullmatch(r"ctx->gpr\[(\d+)\] = spu_rdch\(ctx, (\w+)\);", p):
        return Node("chan", f"r{m[1]} = spu_rdch(ctx, {m[2]});", defs={int(m[1])})
    if p == "spu_arch_fence();":
        return Node("chan", p)
    if p.startswith("{") or not is_pure(p):
        return Node("call", p)
    if m := ASSIGN.match(p):
        if p.count(";") != 1:
            return Node("call", p)
        return Node("plain", local(p), uses=regs(p[m.end():]), defs={int(m[1])})
    if re.match(r"^ctx->gpr\[\d+\]", p) or p.count(";") != 1:
        return Node("call", p)
    return Node("plain", local(p), uses=regs(p))


def join(parts):
    """{piece: nodes} of one component -> flat nodes, jumps between them resolved"""
    nodes, entry = [], {}
    for name, body in parts.items():
        entry[name] = f"{name}__in"
        nodes.append(Node("label", entry[name]))
        nodes += body
    for n in nodes:
        if n.kind == "jump" and n.fn in entry:
            n.target = entry[n.fn]
    return nodes, entry


def analyse(nodes):
    at = {n.text: i for i, n in enumerate(nodes) if n.kind == "label"}
    count = len(nodes)
    succ = []
    for i, n in enumerate(nodes):
        s = []
        if n.target is not None:
            s.append(at[n.target])
        ends = n.kind in ("goto", "jump", "exit") and n.cond is None
        if not ends and i + 1 < count:
            s.append(i + 1)
        succ.append(s)
    pred = [[] for _ in nodes]
    for i, s in enumerate(succ):
        for j in s:
            pred[j].append(i)

    # registers a local may hold newer than ctx, before each statement
    din = [frozenset()] * count
    work = list(range(count))
    queued = [True] * count
    work.reverse()
    while work:
        i = work.pop()
        queued[i] = False
        n = nodes[i]
        d = frozenset() if n.kind in ("call", "chan") else din[i]
        d |= n.defs
        for j in succ[i]:
            if not d <= din[j]:
                din[j] |= d
                if not queued[j]:
                    queued[j] = True
                    work.append(j)
    # registers whose local is read before it's set again
    lin = [frozenset()] * count
    work = list(range(count))
    queued = [True] * count
    while work:
        i = work.pop()
        queued[i] = False
        n = nodes[i]
        out = frozenset().union(*(lin[j] for j in succ[i])) if succ[i] else frozenset()
        if n.kind == "call":
            new = din[i]
        else:
            new = (out - n.defs) | n.uses
            if n.kind in ("exit", "jump", "chan"):
                new |= din[i]
        n.dirty = din[i]
        n.live = out                                # after the statement
        if new != lin[i]:
            lin[i] = new
            for j in pred[i]:
                if not queued[j]:
                    queued[j] = True
                    work.append(j)
    return at, lin


def flush(which):
    return " ".join(f"ctx->gpr[{r}] = r{r};" for r in sorted(which))


def load(which):
    return " ".join(f"r{r} = ctx->gpr[{r}];" for r in sorted(which))


def emit(fname, parts):
    nodes, entry = join(parts)
    at, lin = analyse(nodes)
    used = set()
    for n in nodes:
        used |= n.uses | n.defs | n.live | n.dirty
    targets = {n.target for n in nodes if n.target}
    out = [f"static __attribute__((noinline)) void {fname}(spu_context* ctx) {{"]
    if used:
        out.append("        u128 " + ", ".join(f"r{r}" for r in sorted(used)) + ";")
    names = list(entry)
    if len(names) > 1:
        out.append("        switch (ctx->comp_entry) {")
        for k, name in enumerate(names):
            lab = entry[name]
            targets.add(lab)
            case = "default" if k == len(names) - 1 else f"case {k}"
            out.append(f"        {case}: {load(lin[at[lab]])} goto {lab};")
        out.append("        }")
    else:
        out.append("        " + load(lin[at[entry[names[0]]]]))
    for n in nodes:
        pre = f"if ({n.cond}) " if n.cond is not None else ""
        if n.kind == "label":
            if n.text in targets:
                out.append(f"{n.text}: ;")
        elif n.kind == "plain":
            out.append("        " + n.text)
        elif n.kind == "chan":
            out.append(f"        {flush(n.dirty)} {n.text}")
        elif n.kind == "call":
            out.append(f"        {flush(n.dirty)}")
            out.append("        " + n.text)
            out.append(f"        {load(n.live)}")
        elif n.kind == "goto":
            out.append(f"        {pre}goto {n.target};")
        elif n.kind == "jump" and n.target:
            out.append(f"        {pre}{{ SPU_STAY(ctx, {n.pc}, {n.target}); {flush(n.dirty)} "
                       f"g_spu_trampoline_fn = {n.fn}; return; }}")
        else:
            out.append(f"        {pre}{{ {flush(n.dirty)} {n.text} }}")
    out.append("}")
    for k, name in enumerate(names):
        pick = f"ctx->comp_entry = {k}; " if len(names) > 1 else ""
        out.append(f"void {name}(spu_context* ctx) {{ {pick}SPU_TAIL return {fname}(ctx); }}")
    return out


def components(funcs):
    """pieces joined by branches, undirected; too big a group falls apart into
    the loops in it"""
    near = {f: set() for f in funcs}
    for f, body in funcs.items():
        for n in body:
            if n.kind == "jump" and n.fn in funcs:
                near[f].add(n.fn)
    both = {f: set(s) for f, s in near.items()}
    for f, s in near.items():
        for g in s:
            both[g].add(f)
    seen, groups = set(), []
    for f in funcs:
        if f in seen:
            continue
        group, todo = [], [f]
        seen.add(f)
        while todo:
            g = todo.pop()
            group.append(g)
            for h in both[g] - seen:
                seen.add(h)
                todo.append(h)
        groups.append(group)
    out = []
    for group in groups:
        if sum(len(funcs[g]) for g in group) <= MAX_LINES:
            out.append(group)
        else:
            out += loops(group, near)
    order = {f: i for i, f in enumerate(funcs)}
    return [sorted(g, key=order.get) for g in out]


def loops(group, near):
    """strongly connected parts (Tarjan, without recursion)"""
    index, low, on, stack, out = {}, {}, set(), [], []
    inside = set(group)
    for root in group:
        if root in index:
            continue
        todo = [(root, iter(sorted(near[root] & inside)))]
        index[root] = low[root] = len(index)
        stack.append(root)
        on.add(root)
        while todo:
            f, it = todo[-1]
            for g in it:
                if g not in index:
                    index[g] = low[g] = len(index)
                    stack.append(g)
                    on.add(g)
                    todo.append((g, iter(sorted(near[g] & inside))))
                    break
                if g in on:
                    low[f] = min(low[f], index[g])
            else:
                todo.pop()
                if todo:
                    low[todo[-1][0]] = min(low[todo[-1][0]], low[f])
                if low[f] == index[f]:
                    part = []
                    while True:
                        g = stack.pop()
                        on.discard(g)
                        part.append(g)
                        if g == f:
                            break
                    out.append(part)
    return out


def convert(text, report):
    if MARK in text:
        return text
    lines = text.split("\n")
    order, funcs, plain = [], {}, {}
    i = 0
    while i < len(lines):
        m = HEAD.match(lines[i])
        if not m:
            order.append(("text", lines[i]))
            i += 1
            continue
        j = i + 1
        while lines[j] != "}":
            j += 1
        name, body = m[1], lines[i + 1:j]
        try:
            funcs[name] = parse(body, name)
            order.append(("func", name))
        except Odd as e:
            report.append(f"left alone: {name}: {str(e)[:120]}")
            order += [("text", t) for t in lines[i:j + 1]]
        i = j + 1
    groups = components(funcs)
    first = {}
    for k, g in enumerate(groups):
        first[g[0]] = k
    out = [MARK]
    for kind, what in order:
        if kind == "text":
            out.append(what)
        elif what in first:
            g = groups[first[what]]
            out += emit(f"{g[0]}_all", {f: funcs[f] for f in g})
    report.append(f"{len(funcs)} pieces in {len(groups)} functions, "
                  f"largest {max((sum(len(funcs[f]) for f in g) for g in groups), default=0)} statements")
    return "\n".join(out)


# LittleBigPlanet's physics jobs look for the farthest of a shape's corners, whose number stands before them. A number no
# local store could hold means the shape is something else, and the search would go on for minutes: the game "freezes".
# So it's looked at once before the loop: spu_bad_count (ps3recomp, spu_coherency.c) writes down where it came from.
# The shapes also hang together in a chain: one that leads back into itself would never end either.
CORNERS = re.compile(r"^(\w+__loc_(\w+)): ;\n(?=\s*r34 = spu_ai\(r34, 4\);\n(?:.*\n){2}\s*r60 = spu_clgt\(r37, r34\);)", re.M)
CHAIN = re.compile(r"^( *)(if \(r11\._u32\[0\] == 0\) \{ SPU_STAY\(ctx, 0x(\w+),.*\n\s*r30 = spu_il\(0\);\n\s*r4 = spu_ls_read128\(ctx, r35)", re.M)
TELL = ("{ extern void spu_bad_count(spu_context*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t); "
        "spu_bad_count(ctx, 0x%su, %s, r35._u32[0], r36._u32[0], r43._u32[0], r44._u32[0]); %s = spu_il(0); }\n")


def guard_corners(text):
    if "spu_bad_count" in text:
        return text
    text, found = CORNERS.subn(lambda m: "        if (__builtin_expect(r37._u32[0] > 16384u, 0)) " + TELL % (m[2], "r37._u32[0]", "r37") + m[0], text)
    if not found:
        return text
    # counted over one call of the search (up to 16384 shapes in a local store, times the few directions asked for)
    text, chains = CHAIN.subn(lambda m: "        if (__builtin_expect(++chain > 1000000u, 0)) " + TELL % (m[3], "chain", "r11") + m[1] + m[2], text)
    at = text.rindex("        switch (ctx->comp_entry) {", 0, text.index("++chain"))
    text = text[:at] + "        uint32_t chain = 0;\n" + text[at:]
    if (found, chains) != (1, 1):
        raise SystemExit(f"a physics job looks different: {found} searches, {chains} chains")
    return text


def main():
    if sys.argv[1] == "--check":
        report = []
        print(convert(Path(sys.argv[2]).read_text(encoding="utf-8"), report))
        print("\n".join(report), file=sys.stderr)
        return
    for path in sorted(Path(sys.argv[1]).rglob("spu_recomp*.c")):
        report = []
        text = path.read_text(encoding="utf-8")
        new = guard_corners(convert(text, report))
        if new != text:
            path.write_text(new, encoding="utf-8", newline="\n")
            print(path.parent.name, "; ".join(report))


if __name__ == "__main__":
    main()
