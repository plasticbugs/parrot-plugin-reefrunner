#!/usr/bin/env python3
"""armcount.py BENCH.elf [--lists N] [--from N] [--load SYMBOL=FILE ...]
                [--load ADDRESS=FILE ...] [--psram-miss CYCLES] [--xip-miss CYCLES]
                [--mhz 150,200] [--each] [--profile] [--hot FUNCTION] [--print GLOBAL ...]
                [--no-reads]

How long the cart's Cortex-M33 takes over each list of a plugin's work.
The simulator and the models run on the computer, far faster than the
cart, so they can't say whether a plugin keeps up. This runs the plugin's
own code, built for the M33 (tools/armcount/build.sh, from a bench like
tools/armcount/bench.c), in Unicorn, and charges each instruction the
M33's time for it from Arm's technical reference manual: most 1 cycle, a
load 2, a load or store of several registers 1 more each, a taken branch
or a call 3, a divide 6, the FPU's divide and square root 14. Everything
is in SRAM at 150 MHz. What it leaves out is the bus when core 1 or the
DMA uses the same RAM bank, so the plugin's own count of late lists on
the cart is the last word.

The PSRAM is there too, 8 MB at 0x11000000 (CVPSRAM_CACHED) and the
same memory at 0x15000000 (CVPSRAM_UNCACHED), behind a model of the
RP2350's XIP cache: 16 KB, two ways, 8-byte lines, a line read on a miss
and a changed line written back when it leaves. Each line read or
written back costs --psram-miss cycles (default 70: a QPI transfer of a
line at 75 MHz is about 30 of the PSRAM's clocks, 60 of the M33's, and
the QMI adds a few); an access through the uncached alias costs the
same, every time.

The flash is there for a plugin built with XIP (sdk/.../cvplugin.cmake),
16 MB at 0x10000000. Build its bench with tools/armcount/build.sh --xip
(bench-xip.ld): the code and constants in flash, run in place, and
.time_critical, .data and .bss in SRAM, as on the cart. The flash shares
the XIP cache with the PSRAM, so its lines and the PSRAM's push each
other out. Each block of code run from flash reads its lines through
the cache, as do the loads of constants there, and a line read costs
--xip-miss cycles (default 43: cvxip_fast()'s quad reads at clk_sys / 2
stream about 28 MB/s on the cart, 8 bytes in 0.29 us; at clk_sys / 3
above 150 MHz, CLOCK 200, it is half as long again). A hit costs nothing
more. What it leaves out is the M33's own fetch order (a line can be
asked for twice in a block that jumps back) and the QMI's prefetch.

--mhz gives the times at other clocks too, from the same run: a plugin
built with CLOCK 200 (the SDK's CLOCK.md). Its instructions take as many
cycles at any clock; a PSRAM line still takes 30 of the PSRAM's clocks,
which are clk_sys / 2 up to 200 MHz (60 of the M33's), and the QMI's
few are taken as a fixed time (the 10 at 150 MHz are 13 at 200). So a
miss is 73 cycles at 200 MHz, and a list 3.35 million. The cache starts empty at the first counted list. The
PSRAM Example's times on the cart (docs/testing.md) are the real speed.

The cart's clocks are there for code that times itself, such as a
picture drawn a band at a time until the list's budget is spent. Both
count the cycles counted so far: the RP2350's TIMER0 in microseconds at
150 MHz (TIMERAWL at 0x400b0028, which the pico-sdk's time_us_32()
reads, and TIMERAWH at 0x400b0024), and the M33's DWT cycle counter
(CYCCNT at 0xE0001004). They move with the counted cycles, to within the
block being run. In the lists before --from, which run without counting,
they move on a whole list's cycles at each list and a microsecond at
each read, so a loop that waits on them still ends.

A list is 16.77 ms of the console's time, 2.52 million cycles. The
plugin makes each list as soon as the last is published, and the SDK
holds one more, so a slow list is fine if those before it were quick.
The console runs a list again (its sound once more) only when the lists
so far took more than their time plus one list's. "late" counts those.

  --lists N        run N lists (default 600, ten seconds)
  --from N         count from list N on (default 1); the ones before run fast
  --load SYM=FILE  write FILE into the global SYM before the start (a ROM set)
  --load ADDR=FILE write FILE at an address before the start: 0x11000000
                   for a ROM the plugin reads from the PSRAM
  --psram-miss N   the cycles a PSRAM line costs at 150 MHz (default 70)
  --xip-miss N     the cycles a flash line costs at 150 MHz (default 43)
  --mhz LIST       the clocks to give the times at (default 150), as 150,200
  --each           print every list's count
  --profile        the cycles by function
  --hot FUNCTION   that function's costliest blocks, disassembled
  --print GLOBAL   a global's value at the end, as a number (a variable of
                   1, 2, 4 or 8 bytes): the pictures the bench drew, say.
                   GLOBAL+OFFSET:SIZE reads a member of a struct
                   (zxpic_stats+0:4). More than one is fine
  --no-reads       leave the data reads from the PSRAM and the flash out:
                   count the code (and its fetches from flash) and the PSRAM's
                   writes only. For a bench that faults with them in (below);
                   work out the reads' share another way, and say it's missing

Needs unicorn, capstone and pyelftools (tools/armcount/requirements.txt,
in a venv; docs/testing.md). Two things Unicorn gets wrong unless told:
it must be the ARMv8 model with the FPU's v8 instructions
(UC_CPU_ARM_MAX: the M33's vsel and vminnm fault otherwise), and code it
has already translated keeps running without a hook added later, so the
hooks are added before the counted lists and the cache is flushed
(ctl_flush_tb) each time they change. Without the flush the counts come
out far too low.

And one it gets wrong that can't be told: with a read hook on any range
(the PSRAM's and the flash's here, even one that does nothing), Unicorn
2.1.4 can drop an `add sp, #n` just before `ldmia sp!, {..., pc}`, so the
function returns to a wrong address and the run faults (seen once, in a
big game's code at -Os; the same build runs with no read hook). A fault
prints where it was and the function; if the code runs on the Mac and
in a run with --no-reads, it's this.
"""
import bisect
import ctypes
import re
import sys

try:
    from capstone import CS_ARCH_ARM, CS_MODE_MCLASS, CS_MODE_THUMB, Cs
    from elftools.elf.elffile import ELFFile
    from unicorn import UC_ARCH_ARM, UC_HOOK_BLOCK, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_THUMB, UC_PROT_ALL, Uc, UcError
    from unicorn.unicorn_const import UC_MEM_WRITE
    from unicorn.arm_const import UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_CPU_ARM_MAX
except ImportError as e:
    sys.exit(f"armcount.py: {e}. It needs unicorn, capstone and pyelftools: "
             "python3 -m venv ~/armcount-venv && ~/armcount-venv/bin/pip install -r tools/armcount/requirements.txt")

LIST_CYCLES = 2_516_000         # 16.77 ms at 150 MHz
MHZ = 150


def list_cycles(mhz):
    return LIST_CYCLES * mhz // MHZ


def flash_miss_cycles(miss, mhz):
    """--xip-miss (at 150 MHz) at another clock: cvxip_fast() runs the
    flash at clk_sys / 2, and at clk_sys / 3 above 150 MHz (CLOCK 200)"""
    return round(miss * (2 if mhz <= MHZ else 3) / 2)


def miss_cycles(miss, mhz):
    """--psram-miss (at 150 MHz) at another clock: the transfer's 60 in
    the PSRAM's clocks (clk_sys / 2, or / 3 above 200 MHz), the rest a time"""
    return 30 * (2 if mhz <= 200 else 3) + round((miss - 60) * mhz / MHZ)
SRAM, SRAM_SIZE = 0x20000000, 0x80000
PSRAM, PSRAM_UNCACHED, PSRAM_SIZE = 0x11000000, 0x15000000, 0x800000   # cvpsram.h's CVPSRAM_CACHED, _UNCACHED
FLASH, FLASH_SIZE = 0x10000000, 0x1000000                                # an XIP plugin's slot is mapped at 0x10000000
CACHE_SETS = 1024               # the XIP cache: 1024 sets of two 8-byte lines, 16 KB
# the clocks (benchclock.h's bench_us() and bench_cycles()): TIMER0's raw time
# in microseconds, and the DWT's cycle counter
TIMER0, TIMERAWH, TIMERAWL = 0x400b0000, 0x400b0024, 0x400b0028
DWT, DWT_CYCCNT = 0xE0001000, 0xE0001004


def options(argv):
    o = {"lists": 600, "from": 1, "load": [], "each": False, "profile": False, "hot": None, "psram_miss": 70,
         "xip_miss": 43, "mhz": [MHZ], "print": [], "no_reads": False}
    args = argv[1:]
    if not args or args[0] in ("-h", "--help"):
        sys.exit(__doc__)
    o["elf"] = args.pop(0)
    while args:
        a = args.pop(0)
        if a in ("--lists", "--from"):
            o[a[2:]] = int(args.pop(0))
        elif a == "--psram-miss":
            o["psram_miss"] = int(args.pop(0))
        elif a == "--xip-miss":
            o["xip_miss"] = int(args.pop(0))
        elif a == "--mhz":
            o["mhz"] = [int(x) for x in args.pop(0).split(",")]
            if any(m < 50 or m > 300 for m in o["mhz"]):
                sys.exit("armcount.py: --mhz: 50 to 300")
        elif a == "--load":
            sym, _, path = args.pop(0).partition("=")
            o["load"].append((sym, path))
        elif a in ("--each", "--profile"):
            o[a[2:]] = True
        elif a == "--no-reads":
            o["no_reads"] = True
        elif a == "--hot":
            o["hot"] = args.pop(0)
        elif a == "--print":
            m = re.match(r"^(\w+)(?:\+(0x[0-9a-fA-F]+|\d+))?(?::(1|2|4|8))?$", args.pop(0))
            if not m:
                sys.exit("armcount.py: --print GLOBAL, or GLOBAL+OFFSET:SIZE (SIZE 1, 2, 4 or 8)")
            o["print"].append((m.group(1), int(m.group(2) or "0", 0), int(m.group(3)) if m.group(3) else None))
        else:
            sys.exit(f"armcount.py: {a}? (--help)")
    return o


# ---- the PSRAM and the flash behind the XIP cache ------------------------------------------
class Psram:
    """the XIP cache's lines, the PSRAM's and the flash's (one cache for
    both): tags[set] = [way 0, way 1] (line numbers, the address / 8, -1
    empty), the way to replace next, and the changed lines. state["psram"]
    counts the PSRAM's lines moved and uncached words this list,
    state["flash"] the flash's lines read."""
    def __init__(self, miss, state):
        self.miss, self.state = miss, state
        self.tags = [[-1, -1] for _ in range(CACHE_SETS)]
        self.next = [0] * CACHE_SETS
        self.dirty = set()
        self.reads = self.misses = self.writebacks = self.uncached = 0
        self.flash_reads = self.flash_misses = self.fetch_misses = 0

    def line(self, line, write, flash=False, fetch=False):
        st = line % CACHE_SETS
        t = self.tags[st]
        if flash:
            self.flash_reads += 1
        else:
            self.reads += 1
        if t[0] == line or t[1] == line:
            w = 0 if t[0] == line else 1
        else:
            w = self.next[st]
            old = t[w]
            if old in self.dirty:                       # the changed line goes back first
                self.dirty.discard(old)
                self.writebacks += 1
                self.state["psram"] += 1
            t[w] = line
            if flash:
                self.flash_misses += 1
                self.fetch_misses += fetch
                self.state["flash"] += 1
            else:
                self.misses += 1
                self.state["psram"] += 1
        self.next[st] = 1 - w                           # the other way next: least recently used
        if write:
            self.dirty.add(line)

    def hook(self, uc, access, addr, size, value, _):
        if addr >= PSRAM_UNCACHED:
            self.uncached += 1
            self.state["psram"] += 1
            return
        for a in range(addr & ~7, addr + size, 8):
            self.line(a >> 3, access == UC_MEM_WRITE)

    def flash_hook(self, uc, access, addr, size, value, _):   # a constant read from flash
        for a in range(addr & ~7, addr + size, 8):
            self.line(a >> 3, False, flash=True)

    def fetch(self, addr, size):                              # a block of code run from flash
        for a in range(addr & ~7, addr + size, 8):
            self.line(a >> 3, False, flash=True, fetch=True)

    def flash_report(self, miss, clocks):
        if self.flash_reads:
            each = (f"{miss} cycles each" if clocks == [MHZ] else
                    "cycles each: " + ", ".join(f"{flash_miss_cycles(miss, m)} at {m} MHz" for m in clocks))
            return (f"flash (XIP): {self.flash_reads} line reads, {self.flash_misses} lines read "
                    f"({self.fetch_misses} of them code) ({each})")
        return None

    def report(self, clocks):
        if self.reads or self.uncached:
            each = (f"{self.miss} cycles each" if clocks == [MHZ] else
                    "cycles each: " + ", ".join(f"{miss_cycles(self.miss, m)} at {m} MHz" for m in clocks))
            return (f"PSRAM: {self.reads} cached accesses, {self.misses} lines read and {self.writebacks} written "
                    f"back ({each}), {self.uncached} uncached")
        return None


# ---- the M33's times --------------------------------------------------------------------
BRANCH = {"b", "bl", "blx", "bx", "cbz", "cbnz", "tbb", "tbh"}
COND = r"(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)$"
MULTI = ("push", "pop", "ldm", "ldmia", "ldmdb", "stm", "stmia", "stmdb",
         "vpush", "vpop", "vldmia", "vstmia", "vldmdb", "vstmdb")


def cost(insn):
    m = insn.mnemonic.split(".")[0]
    base = m if m in BRANCH else re.sub(COND, "", m)
    ops = insn.op_str
    if m.startswith("it"):
        return 0                                # folded into the next
    if base in ("b", "cbz", "cbnz"):
        return 1                                # 2 more when taken, charged at the next block
    if base in ("bl", "blx", "bx"):
        return 3
    if base in ("tbb", "tbh"):
        return 4
    if base in MULTI:
        n = len(re.findall(r"[rsdl][0-9]+|lr|pc|sb|sl|fp|ip", ops[ops.find("{"):]))
        return 1 + n + (2 if "pc" in ops and base in ("pop", "ldm", "ldmia") else 0)
    if base == "ldrd":
        return 3
    if base == "strd":
        return 2
    if base.startswith("ldr"):
        return 2 + (2 if "pc" in ops.split(",")[0] else 0)
    if base.startswith("str"):
        return 1
    if base in ("sdiv", "udiv"):
        return 6
    if base in ("vdiv", "vsqrt"):
        return 14
    if base in ("vmla", "vmls", "vnmla", "vnmls", "vfma", "vfms", "vfnma", "vfnms"):
        return 3
    if base in ("vldr", "vstr"):
        return 2
    if base == "vmov" and ops.count(",") == 2:
        return 2                                # to or from two core registers
    return 1


def main():
    o = options(sys.argv)
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    uc.ctl_set_cpu_model(UC_CPU_ARM_MAX)        # ARMv8's FP (vsel, vminnm): the M33 has it, Unicorn's default doesn't
    uc.mem_map(SRAM, SRAM_SIZE)
    uc.mem_map(FLASH, FLASH_SIZE)               # an XIP plugin's code (bench-xip.ld)
    # the PSRAM, one buffer at both of its addresses (the cached and the uncached alias)
    psram_buf = ctypes.create_string_buffer(PSRAM_SIZE)
    uc.mem_map_ptr(PSRAM, PSRAM_SIZE, UC_PROT_ALL, ctypes.addressof(psram_buf))
    uc.mem_map_ptr(PSRAM_UNCACHED, PSRAM_SIZE, UC_PROT_ALL, ctypes.addressof(psram_buf))
    sym, size_of, funcs = {}, {}, []
    with open(o["elf"], "rb") as f:
        elf = ELFFile(f)
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD" and seg["p_filesz"]:
                uc.mem_write(seg["p_paddr"], seg.data())
        for s in elf.get_section_by_name(".symtab").iter_symbols():
            sym[s.name] = s["st_value"]
            size_of[s.name] = s["st_size"]
            if s["st_info"]["type"] == "STT_FUNC":
                funcs.append((s["st_value"] & ~1, s["st_size"], s.name))
    for need in ("_start", "bench_mark", "__bss_start", "__bss_end"):
        if need not in sym:
            sys.exit(f"armcount.py: {o['elf']} has no {need}: build it with tools/armcount/build.sh from a bench like bench.c")
    for name, off, size in o["print"]:
        if name not in sym:
            sys.exit(f"armcount.py: --print: no global {name} in {o['elf']}")
        if size is None and size_of[name] not in (1, 2, 4, 8):
            sys.exit(f"armcount.py: --print {name}: {size_of[name]} bytes; give a member as {name}+OFFSET:SIZE")
    uc.mem_write(sym["__bss_start"], bytes(sym["__bss_end"] - sym["__bss_start"]))
    for name, path in o["load"]:
        data = open(path, "rb").read()
        if name[:1].isdigit():                          # an address: 0x11000000
            at = int(name, 0)
            if not any(base <= at and at + len(data) <= base + size for base, size in
                       ((SRAM, SRAM_SIZE), (PSRAM, PSRAM_SIZE), (PSRAM_UNCACHED, PSRAM_SIZE), (FLASH, FLASH_SIZE))):
                sys.exit(f"armcount.py: --load {name}: {len(data)} bytes there aren't all in the SRAM "
                         f"(0x{SRAM:08x}), the PSRAM (0x{PSRAM:08x}, 8 MB) or the flash (0x{FLASH:08x}, 16 MB)")
            uc.mem_write(at, data)
            continue
        if name not in sym:
            sys.exit(f"armcount.py: no global {name} in {o['elf']}")
        uc.mem_write(sym[name], data)
    uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | (0xF << 20))   # the FPU on
    uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)

    cs = Cs(CS_ARCH_ARM, CS_MODE_THUMB | CS_MODE_MCLASS)
    blocks = {}

    def block_cost(addr, size):
        c = blocks.get((addr, size))
        if c is None:                           # (the code from memory: SRAM or flash)
            insns = list(cs.disasm(bytes(uc.mem_read(addr, size)), addr))
            last = insns[-1].mnemonic.split(".")[0] if insns else ""
            cond = last in ("b", "cbz", "cbnz") or bool(re.match(r"b" + COND, last) and last != "bl")
            c = blocks[(addr, size)] = (sum(cost(i) for i in insns), addr + size, cond)
        return c

    funcs.sort()
    fstart = [f[0] for f in funcs]

    def func_of(addr):
        i = bisect.bisect_right(fstart, addr) - 1
        return funcs[i][2] if i >= 0 else "?"

    per_func, per_block = {}, {}
    # cycles: the list's so far; before: the lists' before it (the clocks' time)
    state = {"cycles": 0, "psram": 0, "flash": 0, "fall": None, "cond": False, "before": 0, "counting": False}
    # the clocks run at the first --mhz, so a plugin built with CLOCK 200 reads
    # its own time (bench one clock at a time when the plugin paces by time)
    clock = o["mhz"][0]
    miss_here = miss_cycles(o["psram_miss"], clock)
    xmiss_here = flash_miss_cycles(o["xip_miss"], clock)

    # the clocks: each read gets the time the cycles counted so far make
    uc.mem_map(TIMER0, 0x1000)
    uc.mem_map(DWT, 0x1000)

    def on_clock(uc, access, addr, size, value, _):
        if not state["counting"]:
            state["before"] += clock                    # (uncounted: a microsecond a read)
        now = state["before"] + state["cycles"] + state["psram"] * miss_here + state["flash"] * xmiss_here
        if addr & ~3 == DWT_CYCCNT:
            v = now
        else:
            us = now // clock
            v = us >> 32 if addr & ~3 == TIMERAWH else us
        uc.mem_write(addr & ~3, (v & 0xFFFFFFFF).to_bytes(4, "little"))

    for a in (TIMERAWH, TIMERAWL, DWT_CYCCNT):
        uc.hook_add(UC_HOOK_MEM_READ, on_clock, begin=a, end=a + 3)

    def on_block(uc, addr, size, _):
        t, end, cond = block_cost(addr, size)
        if FLASH <= addr < FLASH + FLASH_SIZE:
            psram.fetch(addr, size)
        if state["cond"] and addr != state["fall"]:
            t += 2                              # the branch before was taken
        state["cycles"] += t
        state["fall"], state["cond"] = end, cond
        if o["profile"] or o["hot"]:
            fn = func_of(addr)
            per_func[fn] = per_func.get(fn, 0) + t
            if fn == o["hot"]:
                per_block[(addr, size)] = per_block.get((addr, size), 0) + t

    psram = Psram(o["psram_miss"], state)
    mark = sym["bench_mark"] & ~1
    pc = sym["_start"] | 1
    hook = None
    res = []
    for n in range(1, o["lists"] + 1):
        counted = n >= o["from"]
        if counted and hook is None:
            hook = uc.hook_add(UC_HOOK_BLOCK, on_block)
            kinds = UC_HOOK_MEM_WRITE if o["no_reads"] else UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE
            for base in (PSRAM, PSRAM_UNCACHED):
                uc.hook_add(kinds, psram.hook, begin=base, end=base + PSRAM_SIZE - 1)
            if not o["no_reads"]:
                uc.hook_add(UC_HOOK_MEM_READ, psram.flash_hook, begin=FLASH, end=FLASH + FLASH_SIZE - 1)
            uc.ctl_flush_tb()                   # (code translated before the hooks wouldn't call them)
        state.update(cycles=0, psram=0, flash=0, fall=None, cond=False, counting=counted)
        try:
            uc.emu_start(pc, mark)
        except UcError as err:
            at, lr = uc.reg_read(UC_ARM_REG_PC), uc.reg_read(UC_ARM_REG_LR)
            sys.exit(f"armcount.py: list {n}: {err} at 0x{at:08x} ({func_of(at)}), lr 0x{lr:08x} ({func_of(lr)})")
        pc = uc.reg_read(UC_ARM_REG_LR) | 1     # where bench_mark() returns to
        state["before"] += (state["cycles"] + state["psram"] * miss_here + state["flash"] * xmiss_here
                            if counted else list_cycles(clock))
        if counted:
            res.append((n, state["cycles"], state["psram"], state["flash"]))
            if o["each"]:
                m0 = o["mhz"][0]
                c = (state["cycles"] + state["psram"] * miss_cycles(o["psram_miss"], m0)
                     + state["flash"] * flash_miss_cycles(o["xip_miss"], m0))
                print(f"list {n:5d}  {c:9d} cycles  {c / m0 / 1000:5.2f} ms  {100 * c / list_cycles(m0):3.0f}%", flush=True)
    if not res:
        sys.exit("armcount.py: no list counted (--from past --lists?)")
    for mhz in o["mhz"]:
        miss, per_list = miss_cycles(o["psram_miss"], mhz), list_cycles(mhz)
        xmiss = flash_miss_cycles(o["xip_miss"], mhz)
        at = [(n, c + p * miss + fl * xmiss) for n, c, p, fl in res]
        cyc = sorted(c for _, c in at)
        worst_n, worst = max(at, key=lambda r: r[1])
        # late: the lists so far over their time plus one list's (the SDK holds one more)
        late = 0
        owed = 0
        for _, c in at:
            owed = max(0, owed + c - per_list)
            if owed > per_list:
                late += 1
                owed -= per_list
        ms = lambda c: c / mhz / 1000
        print(f"{'' if o['mhz'] == [MHZ] else f'at {mhz} MHz: '}"
              f"{len(at)} lists: average {ms(sum(cyc) / len(cyc)):.2f} ms ({100 * sum(cyc) / len(cyc) / per_list:.0f}%), "
              f"99th percentile {ms(cyc[min(len(cyc) - 1, len(cyc) * 99 // 100)]):.2f} ms, worst {ms(worst):.2f} ms "
              f"(list {worst_n}), {late} late; a list has 16.77 ms")
    for name, off, size in o["print"]:
        n = size or size_of[name]
        v = int.from_bytes(bytes(uc.mem_read(sym[name] + off, n)), "little")
        print(f"{name}{f'+{off}' if off else ''}{f':{size}' if size else ''} = {v}")
    ms = lambda c: c / o["mhz"][0] / 1000
    if psram.report(o["mhz"]):
        print(psram.report(o["mhz"]))
    if psram.flash_report(o["xip_miss"], o["mhz"]):
        print(psram.flash_report(o["xip_miss"], o["mhz"]))
    if o["profile"]:                             # (at the first clock, the PSRAM's and the flash's lines left out)
        tot = sum(per_func.values()) or 1
        for fn, c in sorted(per_func.items(), key=lambda x: -x[1])[:25]:
            print(f"{fn:32} {100 * c / tot:5.1f}%  {ms(c / len(res)):6.2f} ms a list")
    if o["hot"]:
        for (a, size), c in sorted(per_block.items(), key=lambda x: -x[1])[:6]:
            print(f"--- {a:08x}  {ms(c / len(res)):.2f} ms a list")
            for i in cs.disasm(bytes(uc.mem_read(a, size)), a):
                print(f"    {i.address:08x} {i.mnemonic:8} {i.op_str}")


if __name__ == "__main__":
    main()
