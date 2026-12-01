//Reality Display Processor

struct RDP : Thread, Memory::RCP<RDP> {
  Node::Object node;

  struct Debugger {
    //debugger.cpp
    auto load(Node::Object) -> void;
    auto command(string_view) -> void;
    auto ioDPC(bool mode, u32 address, u32 data) -> void;
    auto ioDPS(bool mode, u32 address, u32 data) -> void;

    struct Tracer {
      Node::Debugger::Tracer::Notification command;
      Node::Debugger::Tracer::Notification io;
    } tracer;
  } debugger;

  //rdp.cpp
  auto load(Node::Object) -> void;
  auto unload() -> void;

  auto main() -> void;
  auto power(bool reset) -> void;
  auto crash(const char *reason) -> void;

  //render.cpp
  auto render() -> void;
  auto noOperation() -> void;
  auto invalidOperation() -> void;
  auto unshadedTriangle() -> void;
  auto unshadedZbufferTriangle() -> void;
  auto textureTriangle() -> void;
  auto textureZbufferTriangle() -> void;
  auto shadedTriangle() -> void;
  auto shadedZbufferTriangle() -> void;
  auto shadedTextureTriangle() -> void;
  auto shadedTextureZbufferTriangle() -> void;
  auto syncLoad() -> void;
  auto syncPipe() -> void;
  auto syncTile() -> void;
  auto syncFull() -> void;
  auto setKeyGB() -> void;
  auto setKeyR() -> void;
  auto setConvert() -> void;
  auto setScissor() -> void;
  auto setPrimitiveDepth() -> void;
  auto setOtherModes() -> void;
  auto textureRectangle() -> void;
  auto textureRectangleFlip() -> void;
  auto loadTLUT() -> void;
  auto setTileSize() -> void;
  auto loadBlock() -> void;
  auto loadTile() -> void;
  auto setTile() -> void;
  auto fillRectangle() -> void;
  auto setFillColor() -> void;
  auto setFogColor() -> void;
  auto setBlendColor() -> void;
  auto setPrimitiveColor() -> void;
  auto setEnvironmentColor() -> void;
  auto setCombineMode() -> void;
  auto setTextureImage() -> void;
  auto setMaskImage() -> void;
  auto setColorImage() -> void;

  //io.cpp
  auto readWord(u32 address, Thread& thread) -> u32;
  auto writeWord(u32 address, u32 data, Thread& thread) -> void;
  auto flushCommands() -> void;

  //timing.cpp
  auto timingReset() -> void;
  auto timingCommand(const u64* ops, u32 length) -> void;
  auto timingWork(const u64* ops, u32 length) -> void;
  auto timingSyncFull() -> void;
  auto timingStep(u32 clocks) -> u32;
  auto timingComplete() -> void;
  auto timingTriangle(const u64* ops, bool shade, bool texture, bool zbuffer) -> void;
  auto timingRectangle(s32 x0, s32 y0, s32 x1, s32 y1, bool fill) -> void;
  auto timingMode() -> u32;
  auto timingScale(bool memoryBound) -> f64;
  auto viModeFactor() -> f64;
  enum : u32 { ContendDma, ContendCpu };  //who took the bus: an SP DMA, a CPU transfer
  auto contendScale(u32 kind) -> f64;
  auto viPictureFactor() -> f64;
  auto timingVi(f64 cost, f64 share = 1.0) -> f64;
  auto timingLoad(f64 cost) -> f64;
  enum : u32 { CpuDataFill, CpuInstructionFill, CpuWriteBack, CpuUncachedWrite, CpuUncachedRead, CpuRegisterRead };
  auto timingCpu(u32 kind, f64 clocks, u32 address) -> f64;
  auto timingLoss(f64 cost, f64 data, f64 instruction) -> void;
  auto timingSpan(s32 x, s32 y, u32 pixels, bool rectangle = false) -> f64;
  auto zShadowTest(s32 x, s32 y, u32 pixels) -> u32;
  auto zShadowFill(s32 x0, s32 y0, s32 x1, s32 y1) -> void;
  auto timingAdd(f64 cycles, f64 measured = 0.0) -> void;
  auto timingPlacement(s32 row) -> f64;
  auto timingAudio(u32 address) -> void;
  auto timingDelay(f64 cycles) -> void;
  auto timingKind() -> u32;
  auto timingDrawing() -> bool;
  auto timingWriteOnly() -> bool;

  //serialization.cpp
  auto serialize(serializer&) -> void;

  //RDP command timing model: estimates how long the RDP is busy executing the
  //command stream so that pipe/buffer busy flags and the DP interrupt (Sync_Full)
  //are delayed accordingly rather than completing instantly.
  struct Timing {
    //tunables
    bool   enable = true;
    //every price of a command, span and primitive below was fitted to DPC_CLOCK as the test ROMs read it, on the
    //console and in ares. Up to series v15 ares' register dropped the remainder of every step (rdp.cpp) and read
    //1.72% low in the ROMs' polling loop, so the fitted prices are that much too long in real clocks. With the
    //register fixed, this factor leaves every replayed list where it was against the console (rdp_timing v29:
    //+0.005% on average) and makes the time the RDP really takes agree with what the ROMs report.
    f64    calibration = 0.9828;
    //RDP clocks a primitive (triangle or rectangle) loses when its command words are read from the megabyte of
    //RDRAM it draws into (rdp_timing v53, four game lists moved next to their colour / depth buffer and elsewhere):
    //the colour buffer's megabyte 20951 clocks over 2206 primitives, 7946 / 911, 11631 / 909, 9134 / 1227 (9.5
    //each overall); the depth buffer's megabyte 3715 over 368 primitives that use depth, 9838 / 866, 9690 / 1179
    //(9.6), nothing for a list without depth; another megabyte: within 0.2k clocks of each other
    f64    listColor = 9.5;
    f64    listDepth = 9.6;
    //the same when the VI shows a buffer in the megabyte of the command list: 11998 / 2206 and 4590 / 911 in the
    //MGC demo's mode (AA mode 2: 5.3), 12971 / 909 and 4522 / 1227 in the games' 320x240 modes (AA mode 0: 8.2)
    f64    listVi = 5.3, listViAA = 8.2;
    //RDP clocks lost to each sample the AI fetches from RDRAM (rdp_timing v54: 28458 clocks over 10473 samples
    //with the buffer in an unrelated megabyte, 27807 / 4706 in the colour buffer's, 25571 / 4706 in the command list's)
    f64    audioSample = 2.7, audioSampleColor = 5.9, audioSampleList = 5.4;
    //beside a running graphics task the same fetch costs more: six of Beetle Adventure Racing's tasks replayed with the AI
    //playing as in the game (22047 Hz, its buffers in the megabyte of the output FIFO) take 0.0022 to 0.0062 VI longer with
    //the VI off and 0.0036 to 0.0076 VI in the game's VI mode (task_timing v26); 14 clocks per sample while the RSP runs,
    //scaled by the VI as an SP DMA is, gives 0.0023 to 0.0059 and 0.0029 to 0.0074
    f64    audioSampleListTask = 14.0;
    //a texture load whose source is in the megabyte the VI shows, AA modes 0 / 1: so much longer while the VI reads the
    //picture (task_timing v26: DPC_TMEM +3.4% with the VI on the buffer the game showed, the other masters unchanged)
    f64    loadVi = 0.05;
    //the other bus masters are charged as they happen (timingDelay) instead of a fixed factor
    f64    contentionZ = 1.0;      //scale on read-modify-write spans (image read / depth) beyond the per-transfer charges below
    f64    contentionPlain = 1.0;  //the same for write-only spans (plain 1/2-cycle, fill, copy) and TMEM loads
    //the VI's framebuffer fetch slows every RDRAM transfer; measured by replaying game display lists under
    //every VI mode on an NTSC console (rdp_timing v12/v15): AA mode 3 (replicate, one line fetched per
    //output line) +0.4%, mode 2 (resample) +3%, modes 0/1 (anti-aliased with divot: three lines per output
    //line) +11.7% at 320x16-bit, +32% at 640x16-bit; mode 2 does not grow with the line (1280 pixels: +3%)
    f64    viFactorAA3 = 1.004, viFactorAA2 = 1.03, viFactorAA0 = 1.117;
    //The factors above (and the VI parts of the losses below) were measured as the time of a whole list or task with the VI
    //on over that with it off. But the VI reads RDRAM only on the lines of the picture (VI::picture): a list that runs
    //through a vertical blanking, 0.097 VI long, loses less of its time than one that runs between two of them. The
    //replays of task_timing start at a known line (half-line 333 of 525) and spend 12 to 17% of their time in the blanking;
    //a game starts its graphics task just after the blanking (Beetle Adventure Racing 0.08 VI after the VI interrupt), so a
    //task shorter than 0.89 VI never sees one. Inside the picture every VI part is this much larger, outside it is gone
    //(task_timing v26: with 1.16 the replays of six tasks keep their measured time).
    f64    viPicture = 1.16;
    //A fill span, which writes 64 bits a clock, loses more to the VI than the other spans: two screen clears (320x240,
    //16 bit) with the RDP alone take 38980 ticks of Count with the VI off and 45410 with it on in the mode of Beetle
    //Adventure Racing (AA mode 0/1, 320x16-bit): +16.5%, against +14.1% with the common factor (task_timing v51, eight
    //runs of four lists, 45590 to 45820 at the end of the second clear; 44796 before, 45642 with this).
    f64    viFill = 1.17;          //the VI's part of a fill span, times this (AA modes 0 / 1)
    //A span costs more of the VI's time when the VI shows the megabyte it works in (task_timing v53: four lists of
    //Donkey Kong 64 with the RDP alone and the VI showing different places; the time of each long command with the VI
    //on over that with it off, in the picture). With the VI showing a megabyte the list does not use, the depth-buffered
    //triangles take 1.133 to 1.144 times as long (the common factor: 1.136), a fill 1.160. With it showing the megabyte
    //of the colour image - the buffer drawn into, the other frame buffer or no buffer at all, the same - 1.161 to 1.194
    //and the triangles without depth 1.128 -> 1.170, 1.094 -> 1.148: +0.044 of the span's time, 0.32 of the VI's
    //part. With it showing the megabyte of the depth buffer, the spans that use depth +0.039 (0.29), the others
    //nothing, and the fill that clears the depth buffer 1.206. Donkey Kong 64 has both frame buffers in megabyte 0;
    //Beetle Adventure Racing draws in megabyte 1 or 2 while the VI shows the other (1.135 to 1.146 there, v51).
    f64    viRectBlend = 0.37;     //the VI's part of a span of a blended rectangle without depth, times this (AA modes 0 / 1; task_timing v56 / v57 / v64 / v65)
    f64    viTriangleNoDepth = 0.39;  //the VI's part of a span of a 2-cycle triangle without depth, times this (AA modes 0 / 1): the 25 triangles without depth compare or update of a Beetle Adventure Racing list, drawn alone, take 3592 ticks longer with the game's VI than with the VI off; with the whole part 9230 (task_timing v88)
    f64    viSpanColour = 0.32;    //added to the VI's part of a span whose colour image is in the megabyte the VI shows (AA modes 0 / 1)
    f64    viSpanDepth = 0.29;     //and of a span that reads or writes the depth buffer, when that is in the megabyte the VI shows
    f64    viWidthScale = 1.77;    //AA 0/1: the factor over 1 grows by this per 640 bytes of line above 640: (1.324-1)/(1.117-1) = 1 + 1.77*(1280/640-1)
    //the per-transfer losses below grow with the VI factor, each kind of transfer by its own amount: loss x (1 + (factor - 1) x scale).
    //rdp_timing v56 (SP DMA and CPU loads beside four game lists, VI off and in the title's mode, the VI checked to be
    //running): at 320x240 16-bit AA 0/1 (factor 1.117) an SP DMA costs x1.19 to 1.28, a CPU data cache fill or store
    //x1.27 to 1.36, a CPU instruction cache fill x1.56 / 1.57; in the MGC demo's AA mode 2 (factor 1.03) x1.07 to 1.14,
    //x1.10 to 1.16, x1.24 / 1.38
    //an SP DMA whose RDRAM side is in the megabyte of the colour buffer / of the depth buffer (rdp_timing v57), and in
    //the megabyte the VI shows (clocks in that VI mode: AA 0/1 = base + per 8 bytes + after a pause; AA 2/3 likewise)
    //the RSP executing beside the RDP costs it time, whatever the RSP does (task_timing v22 / v23: a microcode that only
    //loops, with or without reading a DP or SP register, beside the RDP working through a finished list): 0.74 to 0.90%
    //of the time both run with the VI off, 1.26 to 1.59% in the 320x240 AA mode of BAR (VI factor 1.117); other VI
    //modes are scaled with the VI factor's excess (not measured)
    //a CPU read of an SP, DP, VI, AI or PI register while the RDP works (task_timing v29: 0.61 to 0.68 clocks in the
    //320x240 mode, none for an MI register). task_timing v23 had measured this as a loss "while the RSP runs": its
    //loop read SP_STATUS all the time. With the VI: x (1 + (VI factor - 1) x contendRegisterVi)
    f64    contendRegister = 0.375, contendRegisterVi = 6.4;
    f64    cpuWriteOnly = 0.24, cpuWriteOnlyVi = 0.35;  //a CPU cache line transfer beside such a triangle costs it this share (task_timing v95)
    f64    dmaWriteOnly = 0.55, dmaWriteOnlyVi = 0.75;  //an SP DMA while the RDP draws a 2-cycle triangle that neither reads the colour image nor uses depth costs it this share (VI off / while the VI reads the picture; task_timing v93)
    f64    dmaColor = 4.7, dmaDepth = 4.3;
    f64    dmaVi = 3.0, dmaViWrite = 1.9, dmaViUnit = 0.063, dmaViGap = 3.0, dmaViGapWrite = 1.9;
    f64    dmaViAA2 = 1.5, dmaViUnitAA2 = 0.023, dmaViGapAA2 = 1.1;
    //viContendDma: 1.1 from task_timing v67 (the RSP task of three Beetle Adventure Racing lists beside the RDP, per
    //command: with the VI on the RDP takes 1.147 times as long while the RSP runs, with it off 1.112; 1.94 gave 1.161
    //and 1.114). AA mode 2 is not measured again.
    f64    viContendDma = 1.1, viContendDmaAA2 = 3.2;
    f64    viContendCpu = 2.75, viContendCpuAA2 = 4.2;  //instruction fills as well: x1.33 to 1.38 / x1.10 to 1.14 with the VI showing another megabyte (rdp_timing v59)
    //RDP clocks lost to each transfer of another bus master while it has work in flight (real clocks, not scaled by
    //'calibration'). The CPU's four are rdp_timing v42 (the CPU loading the bus beside nine replayed game lists, VI off)
    //read again with the fixed DPC_CLOCK: the console loses 10.39 clocks per dependent data cache fill, 6.38 per
    //instruction cache fill, 13.63 per random store (a fill and a write-back), 23.56 per iteration of the mixed loop
    //and 2.58 per uncached write; these values give 10.46 / 6.27 / 13.53 / 23.24 / 2.62
    //rdp_timing v59: the CPU's transfers beside four game lists, each in a megabyte the list does not use, in the
    //megabyte of the command list, of the colour buffer and of the depth buffer (v42 had measured data fills in the
    //list's megabyte and instruction fills in an unused one). In an unused megabyte, VI off:
    f64    contendCpu = 9.95;      //a CPU data cache line fill (16 bytes): 8.1 to 10.8 (v42's ten lists: 10.4 in the list's megabyte)
    f64    contendCpuI = 6.1;      //a CPU instruction cache line fill (32 bytes): 5.0 to 6.8
    f64    contendCpuW = 5.0;      //a CPU data cache write-back (16 bytes)
    f64    contendCpuU = 2.6;      //an uncached CPU write
    f64    cpuLineSize = 0.3;      //a 16-byte data line costs that much less than a 32-byte instruction line
    f64    cpuOtherRow = 4.5, cpuOtherRowVi = 0.6;  //a fill in another row: + 4.5 clocks x (1 + (scale of the CPU transfers - 1) x 0.6) (task_timing v33)
    //while the command in work is not a triangle or a rectangle (a texture load, a sync, a state command), [0] a data,
    //[1] an instruction cache line fill: in the row used last it costs the RDP cpuIdle clocks with the VI off and
    //cpuIdleVi x (scale - 1) more with it on, in another row cpuOtherRowIdle more.
    //[0], task_timing v72: three Beetle Adventure Racing lists with every triangle and rectangle turned into No_Op
    //words, the RDP alone beside a loop that waits on the Cause register and touches the bus for the fill only. The
    //time of the list with the fills less the time without, by the number of fills: 1.7 to 2.3 clocks in the row
    //used last and 5.4 to 6.3 in another row every time; with the game's VI 5.9 to 6.7 and 10.8 to 11.3 (with a pause
    //of 0 to 63 rounds before every fill 1.5 to 1.8 and 5.4 to 5.8).
    //The values before (0, 6.5, 2.3; task_timing v59 and v60) came from a loop that read DPC_CURRENT every round with
    //the fill straight behind the read. task_timing v71: there the fill costs 0.9 clocks beside such commands, with 12
    //nops between the read and the fill 3.6, with the nops behind the fill 4.2.
    //[1], task_timing v73, the same way with one instruction line a round: 1.7 to 2.4 clocks for the next line and
    //6.5 to 7.1 for a line 8 KiB on; with the game's VI 3.9 to 4.5 and 9.6 to 10.3 (before: 0.7, 13.0, 3.2 from
    //task_timing v61, a loop of the first kind).
    //task_timing v83: in those rows the console still drew the list's first screen clear. A frozen RDP takes the
    //first 30 words of a list into its command buffer as they are handed over, and the test ROM turned the triangles
    //and rectangles into No_Op words in RDRAM afterwards; the clear is word 27 of these lists and takes 15% of the
    //row's time, with the fills beside it costing what they cost beside drawing. With the model running those 30 words
    //as the console does (harness, ARES_PREFETCH), the values that give the rows of task_timing v72 and v73 are lower
    //(before: 2.1, 10.6, 3.9 and 2.1, 5.6, 4.6). Console / model, clocks a fill, three lists: data, VI off 2.34 2.28
    //1.72 / 2.24 2.17 1.90, another row 6.32 6.11 5.44 / 6.14 6.06 5.73, the game's VI 5.96 6.67 5.93 / 6.24 6.19 6.05
    //and 10.85 11.34 10.76 / 11.01 10.95 10.74; instructions, VI off 2.37 2.20 1.74 / 2.24 2.16 1.87, 8 KiB on 7.06
    //6.72 6.47 / 6.87 6.80 6.55, the game's VI 4.50 4.14 3.87 / 4.36 4.24 3.91 and 10.32 9.77 9.64 / 10.01 9.91 9.61
    //task_timing v84 and v85: with fill rectangles dearer than other drawing (cpuKind) the screen clear in those rows
    //takes more of what they lose, and the loads and state commands less: 1.55, 1.45 -> 1.3, 1.3 (the VI terms keep
    //the totals with the games' VI). Loads alone, direct (v85, VI off): 0.8 to 0.9 clocks a data fill, 1.3 to 1.4 an
    //instruction fill; syncs and state commands alone 0.5 and 0.8 to 1.1
    f64    cpuIdle[2] = {1.3, 1.3}, cpuIdleVi[2] = {12.0, 5.5}, cpuOtherRowIdle[2] = {3.8, 4.8};
    //more for a fill beside a kind of drawing [data, instruction][Timing::Kind...]: large triangle, small triangle,
    //fill rectangle. From task_timing v84 (regression over 90 rows, three lists, VI off and the games' VI; the rms of
    //model - console over those rows goes from 0.57 to 0.32 clocks) and checked on the direct rows of task_timing v85
    //(fill rectangles alone, texture rectangles alone, loads alone, the whole lists: rms 1.44 -> 0.76)
    f64    cpuKind[2][6] = {{0.0, -0.3, 1.3, 1.6, 0.0, 0.0}, {0.0, -0.1, 0.6, 0.6, 0.0, 0.0}};
    //a data cache line written back before the fill that takes its place: beside a triangle or a rectangle 1.4 clocks
    //more than the frame's average gives (scaled with the VI), beside any other command 6.2 clocks more (task_timing v62)
    //task_timing v73: a store a round to a line not in the cache (a fill, and 512 rounds later the write-back) beside
    //the lists without triangles and rectangles, the loop touching the bus for the store only: 6.9 to 7.5 clocks a
    //round, where 6.2 for the write-back (task_timing v62, a loop that read DPC_CURRENT every round) gave 12.3 to 13.4
    //task_timing v83 (the first clear of those lists was drawn on the console, see cpuIdle): -0.6, that is less than
    //the frame's average gives. Stores, VI off, console 7.49 7.07 6.92 clocks a round (0.7 gave 8.88 8.86 8.81)
    f64    cpuWriteBack = 1.4, cpuWriteBackIdle = -0.6;
    f64    cpuDrawTrim = 0.8, cpuDrawTrimVi = 1.0;  //a fill beside a triangle or a rectangle: 0.8 clocks less with the VI off, 0.4 with the games' VI (task_timing v72 to v74)
    f64    cpuDrawBase = 6.2;  //an instruction line fill beside a triangle or a rectangle, before the trim above; a data line cpuLineSize less (task_timing v75)
    //a cache line transfer that falls into an SP DMA costs the RDP that much more. task_timing v78, the
    //RDP alone on a finished list, data fills in a loop without a register read, the games' VI: beside an RSP in an
    //empty loop a fill costs what it costs beside a halted RSP (7.77 / 7.64 / 8.25 against 7.76 / 7.62 / 8.26 clocks,
    //three lists); beside the task's own transfers replayed end to end 1.9 to 2.3 clocks more (2.2 to 2.3 beside
    //loads and state commands alone), and beside the task itself 0.4 to 0.7 more (0.47 in task_timing v37). One value
    //for the fills that meet a transfer gives all three: 7.0 to 9.8 x the VI scale by row and list, 8.3 on average.
    //task_timing v79, the same rows with the VI off and for the other kinds of transfer: beside the replay a data fill
    //costs 1.8 / 2.1 clocks more with the VI off (2.0 / 2.3 with the games' VI), an instruction fill 1.7 / 2.1 (2.3 /
    //2.2), a store 4.4 / 4.3 (5.6 / 4.7): about the same amount, where the VI scale would make it 1.4 times as much.
    //So the amount is not scaled: 8.3 x the scale of the games' VI = 11.5
    f64    cpuBesideDma = 11.5;
    f64    contendCpuR = 5.9;      //an uncached CPU read of an RDRAM word (task_timing v29: 6.9 to 7.9 clocks beside a task in the 320x240 mode)
    //added by where the transfer is, for a data fill / an instruction fill / a write-back: the megabyte of the command
    //list (+0.3 to 0.9), of the colour buffer (data +2.3 to 2.7, instruction +4.3 to 7.0, a random store +2.9 to 6.2),
    //of the depth buffer of a list that uses depth (+1.3 / 1.7, +3.1 / 3.7, a store +2.9 / 4.4); and, in clocks of that
    //VI mode, the megabyte the VI shows (AA 0/1: +0.7, +1.8, a store +0.9; the MGC demo's AA 2: +0.4, +0.85, +0.6)
    f64    cpuList[3]  = {0.45, 0.5, 0.0};
    f64    cpuColor[3] = {2.4, 5.8, 1.9};  //[1]: fills in the row used last beside a triangle or a rectangle (task_timing v64 to v66; 4.8 from v35, 5.8 from rdp_timing v58)
    f64    cpuDepth[3] = {1.5, 5.5, 2.15};  //[1]: as cpuColor[1] (task_timing v64 to v66; 3.4 before)
    //the same fills beside a load, a sync or a state command; cpuViIdle: in the megabyte the VI shows (x viPicture)
    f64    cpuColorIdle = 2.8, cpuDepthIdle = 1.2, cpuViIdle = 5.5;
    f64    cpuVi[3]    = {0.72, 2.6, 0.2}, cpuViAA2[3] = {0.38, 0.85, 0.2};  //[1]: 2.6 = task_timing v35 (1.8 from rdp_timing v59)
    //what a cache line fill costs the RDP also depends on what the RDP is doing meanwhile (rdp_timing v60 to v73: the
    //CPU's fills beside 78 game lists and variants of them, and beside lists of one kind of work each, VI off, in a
    //megabyte the list does not use; from v72 on read from DPC_PIPEBUSY, which stops when the RDP does, where DPC_CLOCK
    //runs on until the test's load loop notices the end of the list). Beside a list of fills of 33 pixels and more a
    //data fill costs 12.1 clocks and an instruction fill 11.7, beside Load_Block 3.7 to 4.0 / 3.2 to 3.9, beside state
    //commands 4.3 / 4.2; spans that pass the depth test 10 to 12 / 6 to 8 whatever their width, spans that fail it 9.7
    //down to 3 / 5 down to 2 the wider they are; the values per kind of span are in timingSpan. Each frame's time is
    //summed by kind, and the transfers beside the next frame cost the average: contendCpu and contendCpuI are where
    //that average starts, and the other data transfers (write-back, uncached write) follow the data fill in proportion.
    //Against the console over the 78 lists: rms 0.62 clocks (data fill) and 0.45 (instruction fill); with the two
    //constants 1.61 and 1.04.
    f64    cpuLoad[2] = {3.8, 3.55};  //texture loads: data fill, instruction fill
    f64    cpuRest[2] = {4.25, 4.2};  //triangle set-up, state commands and whatever else is not a span or a load
    //RDP clocks lost to an SP DMA (rdp_timing v52; the CPU starts transfers of 64 B to 1 KiB beside four game lists):
    //reading RDRAM 12.2 / 28.5 / 50.6 / 74.3 / 150 for 64 / 168 / 344 / 512 / 1024 B back to back, writing it
    //11.2 / 25.5 / 48.7 / 71.5 / 143; after a pause the first costs more (168 B read: 28.3, 29.6, 30, 31.5, 32.5 after
    //0 / 100 / 400 / 1600 / 6400 clocks; 344 B write: 47.7 to 52). A microcode feeding the RDP 1 KiB at a time costs
    //it the same (v53: 300 per 1 KiB read + write back to back, 249 to 299 spread over the list; v54: 81 to 101 per
    //344 B read + write with a DP_END write each, 99 here). Up to series v17 this was 9 + 1.2 per 8 bytes.
    f64    contendDmaRead = 3.5, contendDmaReadUnit = 1.11, contendDmaReadGap = 0.55;     //per transfer, per 8 bytes, per doubling of the pause beyond 38 clocks
    f64    contendDmaWrite = 2.4, contendDmaWriteUnit = 1.07, contendDmaWriteGap = 0.3;
    f64    spanPenalty = 15.0;     //extra clocks per read-modify-write span of a primitive placed anywhere but right after the previous one (rdp_timing v9: the game lists need 15 on top of the stacked-primitive tables)
    f64    zPassFraction = 0.75;   //share of depth-tested pixels that pass (estimated from overdraw when zPassAuto)
    bool   zPassAuto = true;
    //The depth test itself, done on a shadow of the depth buffer: whether each pixel of a depth-compared span passes
    //decides what the span costs (and what a CPU transfer beside it costs). Estimating the pass rate from the frame's
    //overdraw got Beetle Adventure Racing's lists 3% too dear (its second scene draws in random order, its first scene
    //nearer to back to front: the same overdraw passes 0.62 and 0.84 of its pixels; rdp_timing v71, all pixels failing,
    //against the lists as the game drew them). The shadow holds the compressed 14-bit value the RDP stores; it follows
    //the fill rectangles that clear the depth buffer and starts at the far plane. CPU writes into the depth buffer are
    //not seen (no game here clears it that way). Not serialized: after a state load it starts far again.
    bool   zShadow = true;
    u32    zShadowAddress = ~0u, zShadowWidth = 0;
    std::vector<u16> zShadowBuffer;
    f64    spanZ = 0.0, spanDzdx = 0.0, spanDz = 0.0;  //the span's depth at x = 0 and its slope (s15.16), its dz (18-bit units)
    bool   spanZKnown = false;
    u32    zModeT = 0, zSourceT = 0, primZ = 0, fillColorT = 0;
    u32    zFailWidth = 16;        //spans up to this many pixels can fail the depth test as a whole; wider spans always pay the passing cost (rdp_timing v24/v28)
    f64    atomicCost = 20.0;      //clocks per primitive with ATOMIC_PRIM set (rdp_timing v24/v25)
    f64    aaSpanCost = 3.5;
    f64    writeOnlySpan = 1.2;      //extra clocks per write-only span (no image read, no depth), 320-pixel-wide colour image (rdp_timing v31/v32)
    f64    writeOnlySpanWide = 2.8;  //the same for a colour image wider than 320 pixels (the MGC 2011 demo's 640x480)
    f64    writeOnlyTri = -14.0;     //clocks per write-only triangle beyond its spans and command words: 0 until the first and last rows were counted; -14 with them
                                     //(rdp_timing v75: 4001 triangles of the MGC 2011 demo timed one by one). The texture words add 6 (rdp_timing v44/v47/v48;
    f64    writeOnlyShade = 0.0;     //the +5 / +7 / +30 of v32's one-row triangles are the triangle's least time in timingTriangle)
    f64    writeOnlyTexture = 6.0;
    f64    fillSpan = 1.0;           //extra clocks per fill span, 320-pixel-wide colour image (rdp_timing v44/v50)
    f64    fillSpanWide = 2.7;       //the same for a wider colour image
    f64    fillPixel = 0.014;        //and per pixel of a fill span
    f64    blendOnlySpan = 10.0;     //a blend-only span (IMAGE_READ, no depth) is this much cheaper than the tables + spanPenalty, 320-pixel-wide colour image (rdp_timing v50)
    f64    blendOnlySpanWide = 8.0;  //the same for a wider colour image (rdp_timing v49: 7; v75 with the first and last rows counted)
    f64    blendOnlyTri = -27.0;     //clocks per blend-only triangle beyond its spans (rdp_timing v75: 4719 triangles of the MGC 2011 demo timed one by one)
    f64    depthSpan = 14.3;         //a depth span is this much cheaper than the tables + spanPenalty (rdp_timing v49/v50: 10, measured 7 to 16; 14.3 with the first and last rows counted: 4027 triangles timed one by one, task_timing v49 / rdp_timing v75)
    f64    depthSpanWide = 9.0;      //the same for a colour image wider than 320 pixels (rdp_timing v50: 5; v75: 9)
    //2-cycle depth triangles in the place they have in a game's list (task_timing v89: four lists of Beetle Adventure Racing cut
    //after every 16th drawing command, 1756 commands; v88 has the same triangles alone)
    f64    depthWriteTri = -31.0;    //clocks per triangle with Z_COMPARE and Z_UPDATE but no IMAGE_READ beyond its spans (21 steps of such triangles: 31.7; v56 to v58, every command timed: 32)
    f64    hiddenTri = 36.0;         //clocks more for a triangle with Z_UPDATE whose spans all fail the depth test
    f64    compareSpan = 6.0;        //a passing compare-only blended span (IMAGE_READ, Z_COMPARE, no Z_UPDATE) is this much cheaper than rdp_timing v50's rows (20 steps: 5.8 a span)
    f64    compareSpanWide = 0.48;   //and this much per pixel beyond 64 (v50 measured up to 64; v88: 294 spans of 85 pixels 17 clocks a span cheaper)
    f64    depthReadScale = 1.03;    //the passing share of a span with IMAGE_READ, Z_COMPARE and Z_UPDATE costs this much more than the tables say (steps of passing triangles: 2.8% short)
    f64    blendRectScale = 1.04;    //the spans of a blended rectangle without depth (144 texture rectangles, 3 rows of 275 pixels: 4.1% short)
    u32    spanHidden = 0;           //spans of the triangle in work that failed the depth test as a whole
    f64    roundRow = 146.0;         //clocks a triangle row walked all the way round costs beyond its 4096 pixels (task_timing v49)
    f64    rowAbove = 9.16;          //clocks per triangle row above the scissor (rdp_timing v50: 9.0 on DPC_CLOCK)
    //emptyRow: without anti-aliasing a 1-cycle span writes a pixel only where the pixel's own sample (the row's first
    //sub-scanline at the whole pixel) lies between the edges. A row without such a sample is walked but nothing is
    //written. Upright strips half a pixel wide, 8 and 30 rows high, cost 9.99 / 28.05 / 28.05 clocks a row where they
    //miss the sample (write-only / blended / depth compare + write) and 14.94 / 40.32 / 53.28 where they hold it; a
    //strip one pixel wide 15.65 / 44.76 / 57.20. A strip that begins between two rows has no first sub-scanline in
    //its first row: 13 to 15 clocks less (write-only, blended), 19 with depth compare + blend, 29 with depth compare
    //+ write (task_timing v105 to v107). The triangles of the MGC 2011 demo timed one by one show the same for the
    //rows inside a triangle: 6.6 / 10.0 to 14.7 / 24 / 22 clocks (rdp_timing v75, 10301 triangles). Clocks saved by
    //such a row: write-only, IMAGE_READ, Z_COMPARE + IMAGE_READ, Z_UPDATE; nothing is saved by a span the depth test
    //hides. All of it was measured in a colour image 640 pixels wide; the 320-pixel-wide depth triangles of Donkey
    //Kong 64 timed one by one do not show it (8 clocks a row at most), so it is applied to wider images only.
    f64    emptyRow[4] = {5.7, 14.0, 22.0, 27.0};
    //the fixed cost of a triangle of those kinds (1-cycle, no anti-aliasing, image wider than 320 pixels). Upright
    //strips of 8 and 30 rows, 1 / 4 / 8 pixels wide, cost on the console (task_timing v107; clocks beyond the rows,
    //and clocks a row): write-only -30 / -29 / -29 and 15.65 / 20.14 / 26.66 (the tables with writeOnlyTri: -34 / -50 /
    //-46 and 15.77 / 20.33 / 26.77); blended -38 / -37 / -28 and 44.76 / 53.80 / 58.47, with a texture -36 / -33 / -29
    //and 44.98 / 54.10 / 58.67 (the tables with blendOnlyTri: -62 and -82, 46.14 / 55.54 / 60.39); depth compare +
    //blend -40 / -42 / -32 (-61); depth compare + write -27 / -29 / -21 (-55). The frame's own triangles kind by kind
    //and whole lists (rdp_timing v75: a list takes the console about 10 clocks a triangle longer than its triangles
    //timed one by one add up to) agree with: blended +36 and 1.5 less a row, +14 more with a texture; depth compare +
    //blend +25, depth write +30, write-only +10. (A blended triangle without a texture that is followed by No_Ops is
    //18 clocks cheaper than one followed by the next triangle, v107; these are the costs in a list of triangles.)
    f64    blendOnlyTri1 = 9.0;
    f64    blendOnlyTexture = 14.0;
    f64    blendOnlyRow = 1.5;
    f64    depthTri1[2] = {25.0, 30.0};
    f64    writeOnlyTri1 = 10.0;
    f64    clipRow = 11.0;           //clocks for a triangle row with no pixel inside the scissor (rdp_timing v48; v36: 88 for an 8-row triangle off screen)
    f64    sameBankNarrow = 1.10;    //depth-tested span with the depth buffer in the colour buffer's megabyte of RDRAM, up to 8 px (rdp_timing v35)
    f64    sameBank1 = 1.20;         //the same, wider spans, 1-cycle
    f64    sameBank2 = 1.165;        //the same, wider spans, 2-cycle
    f64    loadStride = 1.2;         //extra clocks per Load_Tile row when the source rows are 512..1023 bytes apart (rdp_timing v34)
    f64    loadStrideWide = 2.3;     //the same, 1024 bytes or more
    n1     atomicPrim;             //Set_Other_Modes bits the model needs beyond the cycle type and depth/image read
    n1     antialias;
    u64    frameZPixels;           //depth-tested pixels drawn since the last Sync_Full
    f64    frameZArea;             //the largest scissor area they were drawn in (the overdraw is taken over that)
    f64    zPassLoss = 1.0;        //share of depth-tested pixels taken to pass for what a CPU transfer costs: 1 / overdraw of the last frame
    f64    frameWork;              //clocks of work queued since the last Sync_Full, as priced (before calibration and the VI's factor)
    f64    lossWork;               //the part of it that timingLoss has counted (spans and loads)
    f64    lossData, lossInstruction;                         //that time x clocks lost per data / instruction fill
    f64    cpuLossData = 9.95, cpuLossInstruction = 6.1;      //the last finished frame's average loss per data / instruction fill

    //state decoded from the command stream (only what the model needs)
    n2     cycleType;
    n1     imageRead;
    n1     zCompare;
    n1     zUpdate;
    n2     colorSize;              //0=4bpp 1=8bpp 2=16bpp 3=32bpp
    n10    colorWidth;
    n26    colorAddress;
    n26    depthAddress;           //Set_Mask_Image
    n2     textureSize;
    n10    textureWidth;
    n26    textureAddress;
    s32    scissorX0, scissorY0, scissorX1, scissorY1;
    s32    scissorQuarter[4];      //the same as written, in quarter pixels: XH, YH, XL, YL
    u32    mode;                   //rdp_tm_mode derived from the state above
    bool   memoryBound;            //'mode' reads the color or depth buffer for every pixel
    f64    pipeCycles;             //pixel-pipeline floor per pixel for 'mode'
    f64    accumulated;            //fractional RDP clocks not yet submitted
    u32    clockRemainder = 0;     //system clocks not yet counted in DPC_CLOCK

    //work accounting, in system clocks (3 per RDP clock)
    u64    submitted;              //total work submitted
    u64    completed;              //total work completed
    u64    pending;                //submitted - completed
    f64    pendingVi = 0.0;        //the part of 'pending' the VI's traffic adds: it is not spent while the VI is outside the picture
    f64    viPart = 0.0;           //the same for the command being priced
    f64    viCarry = 0.0;          //fraction of a system clock of work carried over between steps outside the picture
    u64    syncTargets[8];         //'submitted' snapshot at each pending Sync_Full
    u32    syncQueued;             //number of Sync_Full commands whose interrupt is still pending

    //statistics for the current frame (debug/trace)
    u64    framePixels;
    u64    frameCycles;
    u64    syncFullCount;         //total Sync_Full commands seen (statistics)

    //The command fetch pointer. The renderer consumes a DPC_START..DPC_END range the moment DPC_END is
    //written, but the real RDP only gets through it as fast as it draws, and the microcode reads
    //DPC_CURRENT to know how far: F3DEX2 writes its commands into a small RDRAM FIFO (8 KiB in Beetle
    //Adventure Racing) and waits whenever the next flush would overwrite what the RDP has not fetched
    //yet, and at the end of the FIFO waits for DPC_CURRENT == DPC_END before wrapping. With the pointer
    //at the end the RSP finished a frame's task in 0.5 VI while the RDP drew for 1.5 VI; on the console
    //the task ends 0.05-0.3 VI before the RDP does (task_timing v20). So the commands are recorded with
    //the work they queued, and DPC_CURRENT is read from the oldest one that the completed work has not
    //finished.
    //The pointer does not move while a command is in work: it stands at the end of that command for as
    //long as the command takes - 33000-45000 ticks of Count for a large primitive, against 6500-24000 with
    //a pointer that moved evenly through each DPC_END range (task_timing v50, a trace of DPC_CURRENT
    //during four display lists of Beetle Adventure Racing). Commands that follow each other are kept as
    //one record up to 256 clocks of work.
    //(Not in the model: the console's pointer stands 23-32 words further on, the commands already
    //fetched behind the one in work; rdp_timing v71, task_timing v50.)
    //A delay by another bus master (timingDelay) holds up the command in work, not the end of the queue:
    //beside a running RSP the two screen clears at the start of a frame take 10% longer on the console
    //than with the RDP alone, and they did not in the model, which had the RSP's transfers delay whatever
    //was queued last, 8 KiB of commands later (task_timing v51). So the records count the commands' own
    //work ('before' and 'after' leave the delays out) and are compared with the completed work less the
    //delays so far.
    enum : u32 { KindNone, KindLargeTriangle, KindSmallTriangle, KindFillRectangle, KindTextureRectangle, KindUnknown, KindWriteOnly = 0x80 };  //KindWriteOnly: a flag on a triangle's kind (timingWriteOnly)
    struct Range { u32 start, end; u64 before, after; bool fresh; u8 kind; u32 segment; };  //kind: what the command draws (timingKind); segment: see below
    //The RDP's command buffer. A frozen RDP that is handed a list stands with DPC_CURRENT 240 bytes behind DPC_START:
    //30 words taken in before anything is in work (task_timing v83). While it works the pointer moves ten words at a
    //time (task_timing v56 to v71), so 21 to 30 words behind the command in work are fetched: 25 words here.
    //F3DEX2 waits for DPC_CURRENT before it rewinds its 8 KiB output buffer, so the RSP goes on that much earlier:
    //with the pointer at the end of the command in work the RSP of three tasks of Beetle Adventure Racing's second
    //scene took 0.6 to 1.3% longer than on the console, with it 25 words on -0.2 to +0.9% (task_timing v86, the
    //task with the game's VI; tasks of mostly small triangles do not change)
    enum : u32 { FetchAhead = 200 };
    u32    segment;                //counts the DPC_STARTs taken; a record belongs to the range of its segment
    u32    wrapEnd, wrapStart;     //where the range before the last DPC_START ended, and where the new one starts
    Range  ranges[4096];
    u32    rangeHead, rangeCount;
    u32    rangeCursor;            //the address of the next command of the range in work
    u64    delayed;                //the delays by other bus masters so far (part of submitted and of completed)
    bool   rangeFresh;             //the next command begins at a new DPC_START
    u64    rangeFreshBefore;       //the work submitted before the last range that began at a new DPC_START
    bool   depthSeen, depthLast;   //a primitive of this frame / of the previous one used the depth buffer (for the SP DMA's placement)
  } timing;

  struct Command {
    n24 start;
    n24 end;
    n24 current;
    n24 clock;
    n24 bufferBusy;
    n24 pipeBusy;
    n24 tmemBusy;
    n1  source;  //0 = RDRAM, 1 = DMEM
    n1  freeze;
    n1  crashed;
    n1  flush;
    n1  startValid;
    n1  endValid;
    n1  startGclk;
    n1  ready = 1;
  } command;

  struct Point {
    n16 i;  //integer
    n16 f;  //fraction
  };

  struct Edge {
    n1 lmajor;
    n3 level;
    n3 tile;
    struct Y {
      n14 hi;
      n14 md;
      n14 lo;
    } y;
    struct X {
      struct {
        Point c;  //coordinate
        Point s;  //inverse slope
      } hi, md, lo;
    } x;
  } edge;

  struct Shade {
    struct Channel {
      Point c;  //color
      Point x;  //change per X coordinate
      Point y;  //change per Y coordinate
      Point e;  //change along edge
    } r, g, b, a;
  } shade;

  struct Texture {
    struct {
      Point c;  //coordinate
      Point x;  //change per X coordinate
      Point y;  //change per Y coordinate
      Point e;  //change along edge
    } s, t, w;
  } texture;

  struct Zbuffer {
    Point d;  //inverse depth
    Point x;  //change per X coordinate
    Point y;  //change per Y coordinate
    Point e;  //change along edge
  } zbuffer;

  struct TextureRectangle {
    n3 tile;
    struct {
      n12 hi;
      n12 lo;
    } x, y;
    Point s;
    Point t;
  } rectangle;

  struct OtherModes {
    n1 atomicPrimitive;
    n1 reserved1;
    n2 cycleType;
    n1 perspective;
    n1 detailTexture;
    n1 sharpenTexture;
    n1 lodTexture;
    n1 tlut;
    n1 tlutType;
    n1 sampleType;
    n1 midTexel;
    n1 bilerp[2];
    n1 convertOne;
    n1 colorKey;
    n2 colorDitherMode;
    n2 alphaDitherMode;
    n4 reserved2;
    n2 blend1a[2];
    n2 blend1b[2];
    n2 blend2a[2];
    n2 blend2b[2];
    n1 reserved3;
    n1 forceBlend;
    n1 alphaCoverage;
    n1 coverageXalpha;
    n2 zMode;
    n2 coverageMode;
    n1 colorOnCoverage;
    n1 imageRead;
    n1 zUpdate;
    n1 zCompare;
    n1 antialias;
    n1 zSource;
    n1 ditherAlpha;
    n1 alphaCompare;
  } other;

  struct FogColor {
    n8 red;
    n8 green;
    n8 blue;
    n8 alpha;
  } fog;

  struct Blend {
    n8 red;
    n8 green;
    n8 blue;
    n8 alpha;
  } blend;

  struct PrimitiveColor {
    n5 minimum;
    n8 fraction;
    n8 red;
    n8 green;
    n8 blue;
    n8 alpha;
  } primitive;

  struct EnvironmentColor {
    n8 red;
    n8 green;
    n8 blue;
    n8 alpha;
  } environment;

  struct CombineMode {
    struct MUL {
      n5 color[2];
      n3 alpha[2];
    } mul;
    struct ADD {
      n3 color[2];
      n3 alpha[2];
    } add;
    struct SUB {
      n4 color[2];
      n3 alpha[2];
    } sba, sbb;
  } combine;

  struct TLUT {
    n3 index;
    struct {
      n12 lo;
      n12 hi;
    } s, t;
  } tlut;

  struct Load {
    struct Block {
      n3 index;
      struct {
        n12 lo;
        n12 hi;
      } s, t;
    } block;
    struct Tile {
      n3 index;
      struct {
        n12 lo;
        n12 hi;
      } s, t;
    } tile;
  } load_;

  struct TileSize {
    n3 index;
    struct {
      n12 lo;
      n12 hi;
    } s, t;
  } tileSize;

  struct Tile {
    n3 format;
    n2 size;
    n9 line;
    n9 address;
    n3 index;
    n4 palette;
    struct {
      n1 clamp;
      n1 mirror;
      n4 mask;
      n4 shift;
    } s, t;
  } tile;

  struct Set {
    struct Fill {
      n32 color = 0;
    } fill;
    struct Texture {
      n3  format = 0;
      n2  size = 0;
      n10 width = 0;
      n26 dramAddress = 0;
    } texture;
    struct Mask {
      n26 dramAddress = 0;
    } mask;
    struct Color {
      n3  format = 0;
      n2  size = 0;
      n10 width = 0;
      n26 dramAddress = 0;
    } color;
  } set;

  struct PrimitiveDepth {
    n16 z;
    n16 deltaZ;
  } primitiveDepth;

  struct Scissor {
    n1 field;
    n1 odd;
    struct {
      n12 lo;
      n12 hi;
    } x, y;
  } scissor;

  struct Convert {
    n9 k[6];
  } convert;

  struct Key {
    struct {
      n12 width;
      n8  center;
      n8  scale;
    } r, g, b;
  } key;

  struct FillRectangle {
    struct {
      n12 lo;
      n12 hi;
    } x, y;
  } fillRectangle_;

  struct IO : Memory::RCP<IO> {
    RDP& self;
    IO(RDP& self) : self(self) {}

    //io.cpp
    auto readWord(u32 address, Thread& thread) -> u32;
    auto writeWord(u32 address, u32 data, Thread& thread) -> void;

    struct BIST {
      n1 check;
      n1 go;
      n1 done;
      n8 fail;
    } bist;
    struct Test {
      n1  enable;
      n7  address;
      array<u32[128]> data;
    } test;

  } io{*this};

  n1 mapIdentityWarned;
};

extern RDP rdp;
