//RDP execution time model
//
//ares does not emulate the RDP rasterizer at the cycle level: parallel-rdp (or the stub
//software path) consumes a whole command list the moment DPC_END is written, and the
//Sync_Full interrupt used to be raised immediately. On hardware the RDP takes a
//significant amount of time per frame. Games that measure the number of VI retraces
//between frames and scale their simulation by it behave differently when the DP
//interrupt arrives too early. A prominent example is the attract-mode demo of
//Donkey Kong 64, which replays recorded inputs frame by frame: the hardware runs the
//scene at a steady three retraces per frame, and the recording only makes sense at that
//rate. Without RDP timing the frame rate hovers around the 2/3 retrace boundary, the
//frame delta flips between 2 and 3, and DK falls into the river instead of grabbing
//the vine.
//
//This model walks the same command stream the renderer consumes and charges every
//command the number of RDP clocks (62.5MHz) it was measured to take on a console
//(timing-model.hpp; rdp_timing test ROMs v3-v8 on NTSC and PAL units, read back from
//DPC_CLOCK):
//  * a rectangle or triangle costs a per-primitive overhead plus the cost of each of
//    its spans (scanlines). The span cost is a table lookup by mode (cycle type, color
//    depth, image read, depth compare/update), by the position of the first pixel
//    within its 64-byte RDRAM block, and by the span width; it already includes the
//    color/depth buffer traffic of the RDP's memory interface and its row misses
//  * TMEM loads (Load_Block/Load_Tile/Load_TLUT) cost a base plus per-word and
//    per-64-byte-block terms, Sync_Pipe/Sync_Tile/Sync_Load 50/33/25 clocks, every other
//    command 2.62 clocks (1.73 when the list is read from DMEM)
//The tables were measured with primitives stacked one after another on an otherwise
//idle console. Three measured corrections turn them into the cost in a running game:
//  * a primitive of a real scene lands somewhere other than right after the previous
//    one; every span of a primitive that reads the color or depth buffer then costs
//    'spanPenalty' more (13-26 clocks for triangle strips, 30-50 for scattered
//    primitives; write-only spans: none)
//  * the CPU, the RSP and the VI compete for RDRAM: read-modify-write spans are
//    'contentionZ' (1.13) slower at the traffic of a running game and 'viFactor' (1.07)
//    slower while the VI scans out a frame; write-only spans and TMEM loads are
//    'contentionPlain' (1.19) slower and do not care about the VI
//  * depth-tested spans cost less when the depth test fails (no color/depth write), and
//    the tables hold both cases; the share of passing pixels is estimated from the
//    overdraw of the previous frame
//The model was checked against 60fps HDMI captures of a console: the Donkey Kong 64
//attract demo (retraces per displayed frame over the demo, and the demo playing back
//correctly) and the Beetle Adventure Racing intro (frames per scene and the timing of
//the helicopter crash). The CPU side of the same measurements (cache fills waiting for
//the bus while the RDP draws) lives in cpu/.
//
//The resulting work is consumed by RDP::main() as the RDP thread advances (and paused
//while the RDP is frozen); the DP interrupt for a Sync_Full is raised, and the busy
//flags in DPC_STATUS cleared, once all work queued before it has completed.

auto RDP::timingReset() -> void {
  auto t = timing;  //preserve tunables
  timing = {};
  timing.enable = t.enable;
  timing.contentionZ = t.contentionZ;
  timing.contentionPlain = t.contentionPlain;
  timing.spanPenalty = t.spanPenalty;
  timing.contendCpu = t.contendCpu; timing.contendCpuI = t.contendCpuI; timing.contendCpuW = t.contendCpuW; timing.contendCpuU = t.contendCpuU; timing.contendCpuR = t.contendCpuR;
  timing.viFactorAA3 = t.viFactorAA3; timing.viFactorAA2 = t.viFactorAA2; timing.viFactorAA0 = t.viFactorAA0; timing.viFill = t.viFill; timing.viSpanColour = t.viSpanColour; timing.viSpanDepth = t.viSpanDepth;
  timing.viWidthScale = t.viWidthScale;
  timing.viContendDma = t.viContendDma; timing.viContendDmaAA2 = t.viContendDmaAA2; timing.viContendCpu = t.viContendCpu; timing.viContendCpuAA2 = t.viContendCpuAA2;
  timing.contendRegister = t.contendRegister; timing.contendRegisterVi = t.contendRegisterVi; timing.dmaColor = t.dmaColor; timing.dmaDepth = t.dmaDepth; timing.dmaVi = t.dmaVi; timing.dmaViWrite = t.dmaViWrite; timing.dmaViUnit = t.dmaViUnit;
  timing.dmaViGap = t.dmaViGap; timing.dmaViGapWrite = t.dmaViGapWrite; timing.dmaViAA2 = t.dmaViAA2; timing.dmaViUnitAA2 = t.dmaViUnitAA2; timing.dmaViGapAA2 = t.dmaViGapAA2;
  for(u32 n : range(3)) {
    timing.cpuList[n] = t.cpuList[n]; timing.cpuColor[n] = t.cpuColor[n]; timing.cpuDepth[n] = t.cpuDepth[n];
    timing.cpuVi[n] = t.cpuVi[n]; timing.cpuViAA2[n] = t.cpuViAA2[n];
  }
  timing.contendDmaRead = t.contendDmaRead; timing.contendDmaReadUnit = t.contendDmaReadUnit; timing.contendDmaReadGap = t.contendDmaReadGap;
  timing.contendDmaWrite = t.contendDmaWrite; timing.contendDmaWriteUnit = t.contendDmaWriteUnit; timing.contendDmaWriteGap = t.contendDmaWriteGap;
  timing.zPassFraction = t.zPassFraction;
  timing.zShadow = t.zShadow;
  timing.zPassAuto = t.zPassAuto; timing.zFailWidth = t.zFailWidth;
  timing.zPassLoss = timing.zPassAuto ? 1.0 : timing.zPassFraction;
  for(u32 n : range(2)) { timing.cpuLoad[n] = t.cpuLoad[n]; timing.cpuRest[n] = t.cpuRest[n]; }
  timing.cpuLossData = timing.contendCpu; timing.cpuLossInstruction = timing.contendCpuI;
  timing.atomicCost = t.atomicCost; timing.aaSpanCost = t.aaSpanCost;
  timing.writeOnlySpan = t.writeOnlySpan; timing.writeOnlySpanWide = t.writeOnlySpanWide;
  timing.blendOnlyTri = t.blendOnlyTri; timing.roundRow = t.roundRow;
  timing.writeOnlyTri = t.writeOnlyTri; timing.writeOnlyShade = t.writeOnlyShade; timing.writeOnlyTexture = t.writeOnlyTexture;
  timing.blendOnlySpan = t.blendOnlySpan; timing.blendOnlySpanWide = t.blendOnlySpanWide; timing.depthSpan = t.depthSpan; timing.depthSpanWide = t.depthSpanWide; timing.clipRow = t.clipRow; timing.rowAbove = t.rowAbove;
  timing.fillSpan = t.fillSpan; timing.fillSpanWide = t.fillSpanWide; timing.fillPixel = t.fillPixel;
  timing.sameBankNarrow = t.sameBankNarrow; timing.sameBank1 = t.sameBank1; timing.sameBank2 = t.sameBank2;
  timing.loadStride = t.loadStride; timing.loadStrideWide = t.loadStrideWide;
  timing.colorSize = 2;
  timing.colorWidth = 319;
  timing.textureSize = 2;
  timing.textureWidth = 0;
  timingMode();
}

//the AI fetched a sample from RDRAM while the RDP has work in flight (rdp_timing v54: the AI playing at 22050 /
//32000 / 44100 Hz beside four game lists costs the RDP 2.7 clocks per sample, 5.9 when its buffer is in the megabyte
//of the colour buffer and 5.4 in that of the command list)
auto RDP::timingAudio(u32 address) -> void {
  u32 megabyte = (address & 0xffffff) >> 20;
  f64 clocks = timing.audioSample;
  if(megabyte == (timing.colorAddress & 0xffffff) >> 20) clocks = timing.audioSampleColor;
  else if(!command.source && megabyte == (u32)command.current >> 20) {
    clocks = timing.audioSampleList;
    if(!rsp.status.halted) clocks = timing.audioSampleListTask * contendScale(ContendDma);  //a task feeding the list
  }
  timingDelay(clocks);
}

//queue 'cycles' RDP clocks of work (3 system clocks per RDP clock)
auto RDP::timingAdd(f64 cycles, f64 measured) -> void {
  if(!timing.enable || cycles + measured <= 0.0) return;
  timing.frameWork += cycles;
  //in AA mode 2 (resample only, the MGC demo's) the VI slows the whole list, not only its spans and loads: the console's
  //lists take 1.026 to 1.035 times as long with the VI on whatever they consist of (rdp_timing v29 / v42 / v53; the
  //factor on spans and loads alone gave 1.023 to 1.026, least for the lists of small triangles)
  if(vi.io.antialias == 2) { f64 part = cycles * (viPictureFactor() - 1.0); timing.viPart += part; cycles += part; }
  f64 viPart = min(timing.viPart, cycles) * timing.calibration;  //what the VI adds to this command while it reads the picture
  timing.viPart = 0.0;
  timing.pendingVi += viPart * 3.0;
  cycles = cycles * timing.calibration + measured;  //'measured' is in real clocks already
  timing.frameCycles += (u64)cycles;
  timing.accumulated += cycles * 3.0;
  u64 work = (u64)timing.accumulated;
  timing.accumulated -= work;
  timing.submitted += work;
  timing.pending += work;
}

//what a CPU transfer costs the RDP: 'clocks' in a megabyte the RDP does not use with the VI off, more where the
//RDP or the VI works (rdp_timing v59). 'address' is the RDRAM address of the transfer, ~0 when it is not known.
auto RDP::timingCpu(u32 kind, f64 clocks, u32 address) -> f64 {
  f64 extra = 0.0, place = 0.0;
  if(kind == CpuRegisterRead) return timing.contendRegister * (1.0 + (viModeFactor() - 1.0) * timing.contendRegisterVi);
  f64 scale = contendScale(ContendCpu);
  //a cache line transfer that falls into an SP DMA costs the RDP more, the same with the VI on and off; an RSP that
  //merely runs changes nothing (task_timing v78, v79)
  f64 task = kind <= CpuWriteBack && rsp.dma.busy.any() ? timing.cpuBesideDma : 0.0;
  //A cache line fill in the 2 KiB row of RDRAM the CPU used last in that megabyte is cheap, one in another row dear
  //(task_timing v31: lines up to 256 bytes apart 8.2 to 9.3 clocks, 2 KiB or more apart 12.6 to 14.1, in between in
  //proportion to the rows crossed; v32: the same with up to 1000 CPU cycles between the fills; v34 / v35: the same in
  //the megabyte of the game's code, FIFO and display list. A fill elsewhere in the megabyte makes the next one dear,
  //one in another megabyte does not).
  //The cheap fill costs what rdp_timing's straight-line instruction load cost (the instruction table; a 16-byte data
  //line a little less), the dear one a fixed amount more (v33: 4.4 to 4.5 clocks with the VI off, 5.1 to 5.7 with it).
  //In a megabyte the RDP or the VI uses, the place terms of the instruction load (same row) or of the data load apply.
  if(kind <= CpuInstructionFill && address < 0x0080'0000) {
    u32 megabyte = address >> 20;
    bool same = cpu.busSame;  //CPU::busRowUse()
    f64 lineSize = kind == CpuInstructionFill ? 0.0 : -timing.cpuLineSize;
    //The fixed amount of the dear fill is lost only while the RDP has a triangle or a rectangle in work. Beside a texture
    //load, a sync or a state command the dear fill costs 2.3 to 2.6 clocks in all (task_timing v59:
    //the time of every command of three Beetle Adventure Racing lists with one and with four dear data fills between
    //the reads of DPC_CURRENT; triangles lose 9.1 to 10.0 clocks a fill whatever their size, and the stretches between
    //two triangles lose in proportion to the drawing in them: 86% drawing +20.6%, 42% +9.8%, 14% +7.3%, where the
    //uniform charge gave +20 to +22% for all three. The lists as a whole then lose 7.0 to 7.5 ticks of Count a fill
    //for the console's 6.7 to 7.4; 7.6 to 8.1 before).
    //task_timing v60, the same with fills in line order (127 of 128 in the row of the one before): beside the stretches
    //between two triangles that are 14% / 42% / 86% drawing the RDP loses +0.6% / +3.6% / +11.7% with one fill a round
    //and +2.0% / +6.0% / +16.2% with four, where the frame's average gave +11 to +13% and +17 to +20% for all three:
    //a data fill in the same row costs nothing beside a load, a sync or a state command. With the VI on it costs
    //1.8 clocks there (+5.7% / +7.7% / +14.7%). The fill in another row comes to 2.3 clocks (v59 and v60: +6.8% / +9.9%).
    //task_timing v61, instruction fills (calls into a field of 32-byte lines): the same three kinds of stretch lose
    //+2.2% / +3.2% / +7.3% to one fill a round in line order, +6.1% / +8.4% / +13.2% to one in another row every time
    //and +6.7% / +7.0% / +10.3% in line order with the VI on: beside a load, a sync or a state command an instruction
    //fill costs 0.7 clocks in the same row, 3.9 in another and 4.4 in the same row with the VI on (a triangle: 5.5, 9.7
    //and 7.3). Write-backs beside such commands are not measured yet and keep the frame's average.
    bool drawing = timingDrawing();
    u32 fill = kind == CpuInstructionFill;
    //task_timing v72 to v75 (console; the RDP alone beside a loop that touches the bus for the fill only): beside the
    //drawing of eight lists of two games a fill costs the RDP nearly the same. Whole list less the part beside the
    //loads and state commands, data fill in the row used last, with the games' VI: Beetle Adventure Racing 8.0, 8.4,
    //7.8, 7.7 clocks (two frames of the first scene, one of the fourth, one heavy one), Donkey Kong 64 8.0, 8.0, 7.7,
    //8.4; with the VI off 5.2 to 5.8 and 5.3 to 5.5. The frame's average of the table (rdp_timing v60 to v73, loads in
    //a steady rhythm) put Donkey Kong 64 a clock and a half below Beetle Adventure Racing. One value for all drawing.
    f64 base = timing.cpuDrawBase;
    f64 otherRow = same ? 0.0 : (drawing ? timing.cpuOtherRow : timing.cpuOtherRowIdle[fill]) * (1.0 + (scale - 1.0) * timing.cpuOtherRowVi);
    if(!drawing) { base = (timing.cpuIdle[fill] + timing.cpuIdleVi[fill] * (scale - 1.0)) / scale; lineSize = 0.0; }
    u32 placeKind = same ? CpuInstructionFill : CpuDataFill;
    if(megabyte == (timing.colorAddress & 0xffffff) >> 20) place = timing.cpuColor[placeKind];
    else if((timing.depthSeen || timing.depthLast) && megabyte == (timing.depthAddress & 0xffffff) >> 20) place = timing.cpuDepth[placeKind];
    else if(!command.source && megabyte == (u32)command.current >> 20) place = timing.cpuList[placeKind];
    if(vi.picture() && megabyte == ((u32)vi.io.dramAddress & 0xffffff) >> 20) extra = (vi.io.antialias < 2 ? timing.cpuVi[placeKind] : timing.cpuViAA2[placeKind]) * timing.viPicture;
    //task_timing v64 to v66 (console): one data fill a round in line order, read from megabyte N of the game's image,
    //the VI off (VI_CTRL = 0) and on. What the megabyte adds to the fill in a megabyte no one uses, in clocks:
    //  depth buffer: beside wide spans +7.3 to +9.4 (+6.1 to +7.3 with two fills a round), spans up to 8 pixels
    //    +5.4 to +6.1, up to 2 pixels +4.2 to +6.1, beside a load, a sync or a state command +0.3 to +2.1;
    //  colour buffer: +7.4 to +8.9, +5.8 to +6.5, +3.4 to +5.6, and +2.7 to +4.2;
    //  what the VI shows: +2.4 to +3.5 beside a triangle (cpuVi) and +5.7 to +7.2 beside a load or a state command.
    //One amount for all triangles (the wide ones lose more, the small ones less) and one for the other commands.
    if(same && !drawing) {
      if(megabyte == (timing.colorAddress & 0xffffff) >> 20) place = timing.cpuColorIdle;
      else if((timing.depthSeen || timing.depthLast) && megabyte == (timing.depthAddress & 0xffffff) >> 20) place = timing.cpuDepthIdle;
      if(extra > 0.0 && vi.io.antialias < 2) extra = timing.cpuViIdle * timing.viPicture;
    }
    //task_timing v72 to v74 (console): beside a triangle or a rectangle a fill costs less than the frame's average of the
    //table says. The RDP alone beside a loop that waits on the Cause register and touches the bus for the fill only;
    //the loss a fill beside the drawing = what the whole list loses less what the list without its triangles and
    //rectangles loses. Model - console: VI off +0.8 clocks (three lists; data fills in the row used last and in
    //another row, instruction fills), with the game's VI +0.2 to +0.5 (four lists). The table (rdp_timing v60 to v73)
    //was measured with loads in a steady rhythm, which cost more than loads at uneven intervals (task_timing v37).
    //task_timing v96 (console; fills at uneven intervals): with the VI off the fill costs what the table says (model -
    //console -0.9 to -0.6 clocks with the trim, +0.3 to 0.0 without; the rows of v72 to v74 were locked to one phase by
    //their steady rhythm). With the game's VI the trim stays (-0.1 to +0.1).
    f64 trim = drawing && vi.picture() ? max(0.0, timing.cpuDrawTrim - timing.cpuDrawTrimVi * (scale - 1.0)) : 0.0;
    //task_timing v84 and v85 (console): the one value for all drawing is right beside large triangles only. Lists with
    //one kind of drawing kept, data fills / instruction fills, VI off and the games' VI: beside triangles of up to 8
    //lines a fill costs 1.9 to 2.4 / 0.8 to 1.4 clocks more, beside fill rectangles 1.5 to 1.9 / 0.1 to 0.6 more,
    //beside large triangles 0.2 to 0.8 less / the same, beside texture rectangles 4 to 5 less (see timingDrawing)
    f64 byKind = drawing ? timing.cpuKind[fill][timingKind()] : 0.0;
    //task_timing v95 (console): beside a 2-cycle triangle that neither reads the colour image nor uses depth (16 large
    //ones open a frame of Beetle Adventure Racing's second scene) a transfer costs the RDP a fraction of that. The list
    //with only these triangles left less the list without drawing, clocks a transfer, console / this model before:
    //data fill in the row used last 1.1 / 5.0 (2.6 / 7.6 with the game's VI), in another row 2.3 / 9.4 (4.7 / 13.0),
    //instruction fill 1.1 / 5.5 (2.1 / 8.2), store with its write-back 4.0 / 15.1 (8.4 / 20.8)
    f64 writeOnly = drawing && timingWriteOnly() ? (vi.picture() ? timing.cpuWriteOnlyVi : timing.cpuWriteOnly) : 1.0;
    return max(0.0, (base + lineSize + place) * scale + task + otherRow + extra - trim + byKind) * writeOnly;
  }
  if(kind < CpuUncachedWrite && address < 0x0080'0000) {
    u32 megabyte = address >> 20;
    if(megabyte == (timing.colorAddress & 0xffffff) >> 20) place = timing.cpuColor[kind];
    else if((timing.depthSeen || timing.depthLast) && megabyte == (timing.depthAddress & 0xffffff) >> 20) place = timing.cpuDepth[kind];
    else if(!command.source && megabyte == (u32)command.current >> 20) place = timing.cpuList[kind];
    if(vi.picture() && megabyte == ((u32)vi.io.dramAddress & 0xffffff) >> 20) extra = (vi.io.antialias < 2 ? timing.cpuVi[kind] : timing.cpuViAA2[kind]) * timing.viPicture;
  }
  //what the RDP did in the last finished frame decides what a transfer in an unused megabyte costs it (timingLoss)
  if(kind == CpuInstructionFill) clocks = timing.cpuLossInstruction;
  else clocks = clocks * timing.cpuLossData / timing.contendCpu;
  //task_timing v62 (console): a data fill in line order whose line is written to, so that 512 fills later it leaves
  //the cache by a write-back: a round has one write-back and one fill. The pair costs the RDP 14.9 to 16.3 clocks
  //beside a triangle (19.6 to 21.2 with the VI on) and 13.5 (19.3) beside the stretches that are 14% drawing, where
  //the fill alone costs nothing: the write-back is not absorbed by a load, a sync or a state command as the fill is.
  //The frame's average gave 14.2 to 14.9 (18.0 to 19.1) and 7.1 (12.4); with the amounts below 15.5 to 16.4 (19.9 to
  //20.9) and 12.9 (17.6).
  f64 writeBack = 0.0, writeBackIdle = 0.0;
  if(kind == CpuWriteBack) { if(timingDrawing()) writeBack = timing.cpuWriteBack; else writeBackIdle = timing.cpuWriteBackIdle; }
  f64 writeOnly = kind == CpuWriteBack && timingWriteOnly() ? (vi.picture() ? timing.cpuWriteOnlyVi : timing.cpuWriteOnly) : 1.0;  //v95
  return ((clocks + writeBack + place) * scale + task + extra + writeBackIdle) * writeOnly;
}

//'cost' clocks of work during which a CPU data / instruction cache line fill costs the RDP 'data' / 'instruction'
//clocks (rdp_timing v60 to v68). At each Sync_Full the frame's average becomes what the next frame's transfers cost.
auto RDP::timingLoss(f64 cost, f64 data, f64 instruction) -> void {
  timing.lossData += cost * data;
  timing.lossInstruction += cost * instruction;
  timing.lossWork += cost;
}

//the kind of the command the RDP has in work (the oldest unfinished record of the fetch pointer; KindUnknown when
//there is none, as after a state load)
auto RDP::timingKind() -> u32 {
  auto& t = timing;
  while(t.rangeCount > 1 && t.ranges[t.rangeHead].after + t.delayed <= t.completed) { t.rangeHead = (t.rangeHead + 1) & 4095; t.rangeCount--; }
  return t.rangeCount ? t.ranges[t.rangeHead].kind & 0x7f : (u32)Timing::KindUnknown;
}

//is it a 2-cycle triangle that only writes the colour image (no IMAGE_READ, no depth)? An SP DMA costs the RDP less
//beside one (task_timing v93)
auto RDP::timingWriteOnly() -> bool {
  timingKind();
  return timing.rangeCount && timing.ranges[timing.rangeHead].kind & Timing::KindWriteOnly;
}

//is it a triangle or a fill rectangle? Beside a texture rectangle a CPU transfer costs the RDP about what it costs
//beside a load (task_timing v84 and v85), so that counts as no drawing here
auto RDP::timingDrawing() -> bool {
  u32 kind = timingKind();
  return kind != Timing::KindNone && kind != Timing::KindTextureRectangle;
}

//another bus master held RDRAM for 'cycles' RDP clocks while the RDP had work in flight:
//everything queued, including the Sync_Full interrupts already waiting, completes that much later
//(real clocks: the losses in rdp.hpp are stated as measured, without the calibration of the list prices)
auto RDP::timingDelay(f64 cycles) -> void {
  if(!timing.enable || cycles <= 0.0 || timing.pending == 0 || command.freeze) return;
  timing.accumulated += cycles * 3.0;
  u64 work = (u64)timing.accumulated;
  timing.accumulated -= work;
  timing.submitted += work;
  timing.pending += work;
  timing.delayed += work;
  for(u32 n : range(timing.syncQueued)) timing.syncTargets[n] += work;
}

//pick the table row for the current Set_Other_Modes / Set_Color_Image state
auto RDP::timingMode() -> u32 {
  bool c32 = timing.colorSize == 3;
  u32 bytes = c32 ? 4 : timing.colorSize == 2 ? 2 : 1;
  u32 mode;
  switch(timing.cycleType) {
  case 3:  //fill: 64 bits per clock
    mode = c32 ? RDP_TM_FILL32 : RDP_TM_FILL16;
    timing.pipeCycles = bytes / 8.0;
    break;
  case 2:  //copy: 64 bits per clock
    mode = RDP_TM_COPY16;
    timing.pipeCycles = bytes / 8.0;
    break;
  case 1:  //2-cycle: one pixel per two clocks
    mode = c32 ? RDP_TM_2CYC32 : RDP_TM_2CYC16;
    timing.pipeCycles = 2.0;
    break;
  default: //1-cycle: one pixel per clock
    mode = c32 ? RDP_TM_1CYC32 : RDP_TM_1CYC16;
    timing.pipeCycles = 1.0;
    break;
  }
  if(timing.cycleType < 2) {
    bool z = timing.zCompare && timing.zUpdate;
    if(timing.imageRead && z) {
      mode = timing.cycleType ? (c32 ? RDP_TM_2CYC32_BLEND_ZPASS : RDP_TM_2CYC16_BLEND_ZPASS)
                              : (c32 ? RDP_TM_1CYC32_BLEND_ZPASS : RDP_TM_1CYC16_BLEND_ZPASS);
    } else if(timing.imageRead) {
      mode = timing.cycleType ? (c32 ? RDP_TM_2CYC32_BLEND : RDP_TM_2CYC16_BLEND)
                              : (c32 ? RDP_TM_1CYC32_BLEND : RDP_TM_1CYC16_BLEND);
    } else if(z || timing.zCompare || timing.zUpdate) {
      mode = timing.cycleType ? (c32 ? RDP_TM_2CYC32_ZPASS : RDP_TM_2CYC16_ZPASS)
                              : (c32 ? RDP_TM_1CYC32_ZPASS : RDP_TM_1CYC16_ZPASS);
    }
  }
  timing.memoryBound = timing.cycleType < 2 && (timing.imageRead || timing.zCompare || timing.zUpdate);
  return timing.mode = mode;
}

//how much the VI's framebuffer fetch slows the RDP just now: nothing while the VI is outside the picture
auto RDP::viModeFactor() -> f64 {
  return vi.picture() ? viPictureFactor() : 1.0;
}

//a span or a load in AA modes 0 / 1 / 3: priced as if the VI read the picture all the time; the part it adds is kept
//apart (timing.pendingVi) and not spent while the VI is outside the picture (timingStep)
auto RDP::timingVi(f64 cost, f64 share) -> f64 {
  if(vi.io.antialias == 2) return cost;  //AA mode 2: on the whole list (timingAdd)
  f64 part = cost * (viPictureFactor() - 1.0) * share;
  timing.viPart += part;
  return cost + part;
}

//a texture load: as timingVi, and more of it when the texture is in the megabyte the VI shows
auto RDP::timingLoad(f64 cost) -> f64 {
  cost *= timingScale(false);
  f64 priced = timingVi(cost);
  if(vi.active() && vi.io.antialias < 2 && (timing.textureAddress & 0xffffff) >> 20 == ((u32)vi.io.dramAddress & 0xffffff) >> 20) {
    f64 part = cost * timing.loadVi;
    timing.viPart += part;
    priced += part;
  }
  return priced;
}

//how much the VI's framebuffer fetch slows the RDP in the current VI mode while it reads the picture (see rdp.hpp)
auto RDP::viPictureFactor() -> f64 {
  if(!vi.active()) return 1.0;
  f64 f = vi.io.antialias == 3 ? timing.viFactorAA3 : vi.io.antialias == 2 ? timing.viFactorAA2 : timing.viFactorAA0;
  u32 bytes = ((u32)vi.io.width ? (u32)vi.io.width : 320u) * (vi.io.colorDepth == 3 ? 4u : 2u);
  if(bytes > 640 && vi.io.antialias < 2) f = 1.0 + (f - 1.0) * (1.0 + timing.viWidthScale * ((f64)bytes / 640.0 - 1.0));
  return 1.0 + (f - 1.0) * timing.viPicture;
}

//what a span or load costs in a running game relative to the idle-console tables
auto RDP::timingScale(bool memoryBound) -> f64 {
  return memoryBound ? timing.contentionZ : timing.contentionPlain;  //the VI's part: timingVi
}

//what a bus transfer of another master costs the RDP, scaled by the VI's own traffic (rdp_timing v56)
auto RDP::contendScale(u32 kind) -> f64 {
  bool aa2 = vi.io.antialias >= 2;  //no divot / dedither fetch
  f64 scale = kind == ContendDma ? (aa2 ? timing.viContendDmaAA2 : timing.viContendDma) : (aa2 ? timing.viContendCpuAA2 : timing.viContendCpu);
  return 1.0 + (viModeFactor() - 1.0) * scale;
}

//the RDP's depth buffer format: 18-bit depth stored as 3-bit exponent + 11-bit mantissa (and 2 bits of dz)
static auto zCompress(u32 z) -> u32 {
  if(z < 0x20000) return z >> 6;
  if(z < 0x30000) return 1 << 11 | (z - 0x20000) >> 5;
  if(z < 0x38000) return 2 << 11 | (z - 0x30000) >> 4;
  if(z < 0x3c000) return 3 << 11 | (z - 0x38000) >> 3;
  if(z < 0x3e000) return 4 << 11 | (z - 0x3c000) >> 2;
  if(z < 0x3f000) return 5 << 11 | (z - 0x3e000) >> 1;
  if(z < 0x3f800) return 6 << 11 | (z - 0x3f000);
  return 7 << 11 | (z - 0x3f800 > 0x7ff ? 0x7ff : z - 0x3f800);
}
static auto zDecompress(u32 c) -> u32 {
  static const u32 shift[8] = {6, 5, 4, 3, 2, 1, 0, 0};
  static const u32 base[8] = {0, 0x20000, 0x30000, 0x38000, 0x3c000, 0x3e000, 0x3f000, 0x3f800};
  u32 e = c >> 11 & 7;
  return base[e] + ((c & 0x7ff) << shift[e]);
}

//the depth test of a span on the shadow depth buffer: how many of its pixels pass (all, if it is not known)
auto RDP::zShadowTest(s32 x, s32 y, u32 pixels) -> u32 {
  if(!timing.zShadow || !timing.zPassAuto || !timing.spanZKnown || x < 0 || y < 0 || y >= 1024) return pixels;
  u32 width = timing.colorWidth + 1;
  if(timing.zShadowAddress != (timing.depthAddress & 0xffffff) || timing.zShadowWidth != width) {
    timing.zShadowAddress = timing.depthAddress & 0xffffff; timing.zShadowWidth = width;
    timing.zShadowBuffer.assign((size_t)width * 1024, (u16)zCompress(0x3ffff));
  }
  u16* row = timing.zShadowBuffer.data() + (size_t)y * width;
  u32 pass = 0;
  for(u32 i = 0; i < pixels; i++) {
    u32 px = (u32)x + i;
    if(px >= width) break;
    f64 zf = timing.spanZ + timing.spanDzdx * (px + 0.5);
    s64 zi = (s64)zf >> 13;
    u32 z = zi < 0 ? 0 : zi > 0x3ffff ? 0x3ffff : (u32)zi;
    u32 old = zDecompress(row[px]);
    bool ok = true;
    if(timing.zCompare) {
      if(timing.zModeT == 3) ok = (z > old ? z - old : old - z) <= (u32)timing.spanDz;  //decal: on the surface already there
      else {
        //the RDP lets a pixel pass that lies within dz behind what a primitive has stored, and the stored value has lost
        //its low bits (a second pass over the same surface must not fail); what a fill rectangle cleared has no dz.
        //Bit 14 of the shadow marks a value written by a primitive
        static const u32 step[8] = {64, 32, 16, 8, 4, 2, 1, 1};
        ok = old == 0x3ffff || (row[px] & 0x4000 ? z <= old + (u32)timing.spanDz + step[row[px] >> 11 & 7] : z < old);
      }
    }
    if(ok) {
      pass++;
      if(timing.zUpdate) row[px] = (u16)(zCompress(z) | 0x4000);
    }
  }
  return pass;
}

//a fill rectangle into the depth buffer (the games clear it so): the shadow takes the fill value
auto RDP::zShadowFill(s32 x0, s32 y0, s32 x1, s32 y1) -> void {
  if(!timing.zShadow || timing.zShadowAddress != (timing.colorAddress & 0xffffff)) return;
  u32 width = timing.zShadowWidth;
  u16 v = (u16)(timing.fillColorT >> 16 >> 2 & 0x3fff);
  for(s32 y = max(0, y0); y < min(1024, y1); y++)
    for(s32 x = max(0, x0); x < min((s32)width, x1); x++) timing.zShadowBuffer[(size_t)y * width + x] = v;
}

//cost of one span of 'pixels' pixels whose first pixel is at (x, y) of the color image
auto RDP::timingSpan(s32 x, s32 y, u32 pixels, bool rectangle) -> f64 {
  if(pixels == 0) return 0.0;
  u32 bytes = timing.colorSize == 3 ? 4 : timing.colorSize == 2 ? 2 : 1;
  u32 stride = (timing.colorWidth + 1) * bytes;
  u32 address = timing.colorAddress + y * stride + x * bytes;
  auto mode = (enum rdp_tm_mode)timing.mode;
  s32 w = pixels;
  if(bytes == 1) {
    //4/8-bit color images were not measured: use the 16-bit tables at the same byte count
    address = timing.colorAddress + y * stride + (x >> 1) * 2;
    w = (pixels + 1) >> 1;
  }
  if(timing.cycleType == 2 && bytes == 4) w = pixels * 2;  //copy mode was measured at 16-bit only
  if(w > 4096) w = 4096;

  f64 cost = rdp_tm_span(mode, address, w);
  bool compareBlend = false;
  //the depth test on the shadow of the depth buffer: the share of the span's pixels that pass, and whether all fail
  bool zDepth = timing.cycleType < 2 && (timing.zCompare || timing.zUpdate);
  bool zKnown = zDepth && timing.zShadow && timing.zPassAuto && timing.spanZKnown;
  u32 zPassed = zKnown ? zShadowTest(x, y, pixels) : pixels;
  if(zKnown && zPassed == 0) timing.spanHidden++;
  f64 zShare = zKnown ? (f64)zPassed / pixels : timing.zPassFraction;  //passing pixels
  f64 zHidden = zKnown ? (zPassed == 0 ? 1.0 : 0.0) : 1.0 - timing.zPassFraction;  //the whole span fails
  if(timing.cycleType < 2 && (timing.zCompare || timing.zUpdate)) {
    //the tables hold "every pixel passes" (zpass) and "every pixel fails" (zfail);
    //blend the two by the assumed pass rate. Compare-only and update-only were
    //measured for 1-cycle 16-bit; scale that row for the other modes.
    bool c32 = timing.colorSize == 3;
    bool both = timing.zCompare && timing.zUpdate;
    auto zpass = timing.cycleType ? (c32 ? RDP_TM_2CYC32_ZPASS : RDP_TM_2CYC16_ZPASS)
                                  : (c32 ? RDP_TM_1CYC32_ZPASS : RDP_TM_1CYC16_ZPASS);
    auto zfail = timing.cycleType ? (c32 ? RDP_TM_2CYC32_ZFAIL : RDP_TM_2CYC16_ZFAIL)
                                  : (c32 ? RDP_TM_1CYC32_ZFAIL : RDP_TM_1CYC16_ZFAIL);
    f64 pass = rdp_tm_span(zpass, address, w);
    f64 fail = rdp_tm_span(zfail, address, w);
    timing.frameZPixels += pixels;
    { f64 a = (f64)(timing.scissorX1 - timing.scissorX0) * (timing.scissorY1 - timing.scissorY0); if(a > timing.frameZArea) timing.frameZArea = a; }
    if(both) {
      //a span whose pixels all fail the depth test is 15-40 clocks cheaper (no writes), but a span
      //with even one passing pixel costs the full read-modify-write: the games' frames replayed with
      //the depth buffer preset so that only their own overdraw fails cost exactly what the real frames
      //cost (rdp_timing v24), so partial occlusion saves nothing. Only short spans are hidden as a
      //whole (Donkey Kong 64's small triangles: -17% on the console, v28), so the estimated pass rate
      //is applied to spans up to zFailWidth pixels and wider spans always pay the passing cost.
      //A failing span is 4 clocks cheaper than the tables' difference into a 320-pixel-wide colour image and 6 into
      //a wider one. A wider span is rarely hidden as a whole, but its failing pixels still save part of the writes:
      //a quarter of the difference at 16 pixels, half at 32 and three quarters from 64 on (rdp_timing v50: 512
      //overlapping triangles at one depth, 3-74% of their pixels failing).
      //A wide span that the depth shadow shows to fail as a whole does cost what the table of failing spans says:
      //the triangles with such spans of 17 pixels and more in twelve game lists (task_timing v56 to v58, every command
      //timed on the console: 508 triangles, 2679 such spans) took 9.3% less than the rule for wide spans below gave,
      //24 clocks a span; with the failing table 0.3%.
      if(w <= (s32)timing.zFailWidth || (zKnown && zPassed == 0)) cost += (fail - pass - (stride > 640 ? 6.0 : 4.0)) * zHidden;
      else {
        f64 g = w >= 64 ? 0.75 : w >= 32 ? 0.5 + 0.25 * (w - 32) / 32.0 : 0.25 + 0.25 * (w - 16) / 16.0;
        cost += (fail - pass) * g * (1.0 - zShare);
      }
    } else if(timing.zCompare && timing.imageRead) {
      //depth compare without update on a blended span (the MGC 2011 demo's particles, decals): on the console
      //it costs the blend-only span plus the depth read, +23 clocks up to 4 pixels, +28 at 8, +35 at 16, +49
      //at 32 and +80 at 64 when the test passes and +8 / +5 / +7 / +8 / +13 / +14 when it fails, the same in the
      //demo's, Donkey Kong 64's and Beetle Adventure Racing's modes, with the depth buffer in another megabyte
      //than the colour buffer as in all three games (rdp_timing v50; v49 had measured the same megabyte).
      //Adding "compare-only minus pass" to the blend-only table, as for the unblended case below, came out
      //cheaper than no depth test.
      auto lerp = [&](f64 a2, f64 a4, f64 a8, f64 a16, f64 a32, f64 a64) -> f64 {
        if(w <= 2) return a2;
        if(w <= 4) return a2 + (a4 - a2) * (w - 2) / 2.0;
        if(w <= 8) return a4 + (a8 - a4) * (w - 4) / 4.0;
        if(w <= 16) return a8 + (a16 - a8) * (w - 8) / 8.0;
        if(w <= 32) return a16 + (a32 - a16) * (w - 16) / 16.0;
        return a32 + (a64 - a32) * (w - 32) / 32.0;  //and on at the 32-64 slope
      };
      f64 f = w <= (s32)timing.zFailWidth || (zKnown && zPassed == 0) ? 1.0 - zHidden : 1.0;  //a wide span failing as a whole: as above
      cost += lerp(23.0, 23.2, 28.0, 35.1, 49.2, 79.8) * f + lerp(7.6, 5.4, 6.7, 7.8, 12.6, 13.7) * (1.0 - f);
      //in 2-cycle mode, in a game's list, the passing span is 6 clocks cheaper than that, and beyond 64 pixels it grows
      //half as fast (task_timing v88 / v89)
      if(timing.cycleType == 1) cost -= (timing.compareSpan + (w > 64 ? timing.compareSpanWide * (w - 64) : 0.0)) * f;
      compareBlend = true;
    } else {
      auto partial = timing.zCompare ? RDP_TM_1CYC16_ZCMP : RDP_TM_1CYC16_ZUPD;
      f64 ref = rdp_tm_span(RDP_TM_1CYC16_ZPASS, address, w);
      f64 scaled = rdp_tm_span(partial, address, w) * (ref > 0.0 ? pass / ref : 1.0);
      cost += scaled - pass;
      //a compare-only span whose pixels all fail costs what a failing compare + update span costs (rdp_timing v50)
      if(timing.zCompare && w <= (s32)timing.zFailWidth) cost += (fail - scaled - (stride > 640 ? 6.0 : 3.0)) * zHidden;
    }
  }

  //2-cycle spans in a game's list against the tables (task_timing v89): the passing pixels of a span that reads the
  //colour image and updates the depth buffer, and the spans of a blended rectangle without depth
  if(timing.cycleType == 1 && timing.zCompare && timing.zUpdate && timing.imageRead) cost *= 1.0 + (timing.depthReadScale - 1.0) * (zKnown ? zShare : 1.0);
  if(rectangle && timing.cycleType == 1 && timing.imageRead && !timing.zCompare && !timing.zUpdate) cost *= timing.blendRectScale;

  //other bus masters (CPU, RSP, VI) lengthen every span: measured as a factor on the span
  f64 pipe = pixels * timing.pipeCycles;
  if(cost < pipe) cost = pipe;
  //the VI's part of this span (see Timing::viFill, viSpanColour)
  f64 share = timing.cycleType == 3 && vi.io.antialias < 2 ? timing.viFill : 1.0;
  if(vi.active() && vi.io.antialias < 2) {
    u32 megabyte = ((u32)vi.io.dramAddress & 0xffffff) >> 20;
    if((timing.colorAddress & 0xffffff) >> 20 == megabyte) share += timing.viSpanColour;
    if(timing.cycleType < 2 && (timing.zCompare || timing.zUpdate) && (timing.depthAddress & 0xffffff) >> 20 == megabyte) share += timing.viSpanDepth;
  }
  //the blended texture rectangles of Beetle Adventure Racing's captions and HUD (2-cycle, IMAGE_READ, no depth) lose
  //much less to the VI than a triangle's spans: the tail of two lists, 91 / 180 such rectangles and their texture
  //loads, takes 1.097 / 1.095 times as long with the VI on (task_timing v56, v57, v64, v65; 1.145 / 1.139 without
  //this factor, 1.097 / 1.091 with it)
  if(rectangle && timing.cycleType < 2 && timing.imageRead && !timing.zCompare && !timing.zUpdate && vi.io.antialias < 2) share *= timing.viRectBlend;
  //so does a 2-cycle triangle without depth (task_timing v88)
  if(!rectangle && timing.cycleType == 1 && !timing.zCompare && !timing.zUpdate && vi.io.antialias < 2) share *= timing.viTriangleNoDepth;
  cost = timingVi(cost * timingScale(timing.memoryBound), share);
  if(timing.memoryBound) {
    cost += timing.spanPenalty;
    //with the pixels outside the scissor charged (timingTriangle), the per-span prices can follow the
    //synthetic frames instead of making up for them: a blend-only span (IMAGE_READ, no depth) is 10 clocks
    //cheaper than the tables + 15 into a 320-pixel-wide colour image and 7 into a wider one, a depth span 10
    //and 5 (rdp_timing v49/v50: spans of 2-64 pixels in three games' modes, depth buffer in another megabyte)
    if(!(timing.zCompare || timing.zUpdate) || compareBlend) cost -= stride > 640 ? timing.blendOnlySpanWide : timing.blendOnlySpan;
    else cost -= stride > 640 ? timing.depthSpanWide : timing.depthSpan;
    if(timing.zCompare || timing.zUpdate) {
      //the depth buffer in the same megabyte of RDRAM as the colour buffer: every depth-tested span costs
      //10% more up to 8 pixels and 16.5% (2-cycle) / 20% (1-cycle) more beyond, whatever the distance inside
      //the megabyte (rdp_timing v24/v35); 4 MiB games commonly place both in the same megabyte. Into a colour
      //image wider than 320 pixels it is 5% up to 8 pixels and 11.5% up to 16, and a compare-only blended span
      //pays 10% (320 wide; 11.5% beyond 16 pixels) or 5% (wider; 9% beyond 16) (rdp_timing v50).
      u32 depthRow = timing.depthAddress + y * (timing.colorWidth + 1) * 2;
      if((depthRow >> 20) == (address >> 20)) {
        if(compareBlend) cost *= stride > 640 ? (w <= 16 ? 1.05 : 1.09) : (w <= 16 ? timing.sameBankNarrow : 1.115);
        else if(stride > 640) cost *= w <= 8 ? 1.05 : w <= 16 ? 1.115 : timing.cycleType ? timing.sameBank2 : timing.sameBank1;
        else cost *= w <= 8 ? timing.sameBankNarrow : timing.cycleType ? timing.sameBank2 : timing.sameBank1;
      }
    }
  }
  else if(timing.cycleType < 2) {
    //write-only 1/2-cycle spans (no image read, no depth) cost a little more than the tables on the
    //console: +1.2 clocks per span into a 320-pixel-wide colour image and +2.8 into a 640-pixel-wide
    //one (rdp_timing v31/v32: the MGC 2011 demo's 640x480 parts)
    cost += stride > 640 ? timing.writeOnlySpanWide : timing.writeOnlySpan;
  }
  else if(timing.cycleType == 3) {
    //fill spans cost more than the tables on the console: +1.0 clocks per span into a 320-pixel-wide colour
    //image, +2.7 into a wider one, and +0.014 per pixel (rdp_timing v44: widths 16-638; v50: fill triangles)
    cost += (stride > 640 ? timing.fillSpanWide : timing.fillSpan) + timing.fillPixel * w;
  }

  { //what a CPU cache line fill costs the RDP while it draws this span (data fill, instruction fill), by span width up
    //to 2, 4, 8, 16, 32, 64 pixels and beyond. Measured beside lists of one kind of span each, VI off, the fills back to
    //back in a megabyte the list does not use, read from DPC_PIPEBUSY, which stops with the RDP (rdp_timing v72 / v73;
    //the widths v72 did not measure again are v60's, read from DPC_CLOCK: at most 0.1 clocks high for data fills)
    static const f64 zReadPass[2][7]    = {{12.4, 12.4, 11.8, 11.1,  9.8, 10.5, 11.5}, {6.7, 6.7, 6.4, 6.8, 6.1, 6.5,  7.8}};  //depth compare + update, IMAGE_READ, passing (drawn far to near)
    static const f64 zWritePass[2][7]   = {{11.8, 11.8, 11.4, 11.0, 10.7, 10.5, 12.2}, {6.5, 6.5, 6.6, 6.7, 6.5, 6.25, 8.6}};  //the same without IMAGE_READ
    static const f64 zComparePass[2][7] = {{10.7, 11.7, 11.1, 10.4,  9.0,  9.2,  9.4}, {6.7, 7.3, 7.4, 6.5, 5.8, 5.6,  5.4}};  //depth compare without update, passing
    static const f64 zReadFail[2][7]    = {{ 9.7,  9.3,  8.6,  8.4,  6.3,  5.2,  4.0}, {5.1, 6.3, 6.1, 5.8, 4.5, 3.4,  2.9}};  //failing the depth test, IMAGE_READ
    static const f64 zWriteFail[2][7]   = {{ 9.7,  9.3,  8.6,  7.5,  5.0,  3.2,  3.0}, {5.1, 6.0, 5.8, 5.0, 3.0, 1.65, 1.6}};  //failing, no IMAGE_READ
    //IMAGE_READ without depth compare or update (v73; up to series v24 this row held the values of spans that still
    //update the depth buffer): alike in both cycle types up to 32 pixels; texture rectangles apart from 33 pixels on
    static const f64 blend1[2][7]       = {{9.65, 9.65, 10.0, 10.4, 10.0, 10.33, 8.94}, {4.45, 4.45, 5.3, 6.1, 5.3, 4.94, 3.2}};   //1-cycle
    static const f64 blend2[2][7]       = {{9.65, 9.65, 10.0, 10.4, 10.0,  9.04, 9.06}, {4.45, 4.45, 5.3, 6.1, 5.3, 3.97, 1.67}};  //2-cycle
    //no IMAGE_READ, no depth. Beyond 64 pixels the back-to-back fills cost 14 clocks and sparse ones 5.2 to 6.8: the
    //sparse value is used (what Beetle Adventure Racing's second scene draws without depth costs 5.3 to 5.9: v68)
    static const f64 writeOnly[2][7]    = {{13.5, 13.5, 13.2, 12.9, 13.4, 14.0,  5.7}, {7.8, 7.8, 7.4, 7.0, 6.4, 5.75, 3.4}};
    u32 n = pixels <= 2 ? 0 : pixels <= 4 ? 1 : pixels <= 8 ? 2 : pixels <= 16 ? 3 : pixels <= 32 ? 4 : pixels <= 64 ? 5 : 6;
    f64 data, instruction;
    if(timing.cycleType == 3) { data = n >= 5 ? 12.1 : 7.1; instruction = n >= 5 ? 11.7 : 5.4; }  //fill: 33 pixels and more, narrower
    else if(timing.cycleType == 2) { data = 6.0; instruction = 4.3; }                             //copy
    else if(!timing.zCompare && !timing.zUpdate) {
      if(timing.imageRead) {
        auto blend = timing.cycleType == 1 ? blend2 : blend1;
        data = blend[0][n]; instruction = blend[1][n];
        if(rectangle && n >= 5) {  //a 320-pixel-wide blended texture rectangle
          data = timing.cycleType == 1 ? 8.76 : 8.83; instruction = timing.cycleType == 1 ? 1.33 : 3.02;
        }
      }
      else if(rectangle) { data = 8.7; instruction = 4.5; }
      else { data = writeOnly[0][n]; instruction = writeOnly[1][n]; }
    } else {
      //a depth-compared span counts as passing for the share 1 / overdraw of the last frame and as failing for the rest.
      //The share itself is not measured: with it the game lists agree best (rdp_timing v61 to v65 against this table)
      auto pass = !timing.zUpdate ? zComparePass : timing.imageRead ? zReadPass : zWritePass;
      auto fail = timing.imageRead ? zReadFail : zWriteFail;
      f64 q = !timing.zCompare ? 1.0 : zKnown ? zShare : timing.zPassLoss;
      data = q * pass[0][n] + (1.0 - q) * fail[0][n];
      instruction = q * pass[1][n] + (1.0 - q) * fail[1][n];
    }
    timingLoss(cost, data, instruction);
  }

  timing.framePixels += pixels;
  return cost;
}

//a primitive whose command words are read from the megabyte of RDRAM it then draws into costs more, as if that
//megabyte's open row were lost once each way (rdp_timing v53: the same list read from the megabyte of its colour
//buffer, of its depth buffer and from two others). The VI reading its picture from the megabyte of the command
//list costs the command fetch in the same way. Where the RSP's output buffer is makes no other difference.
auto RDP::timingPlacement(s32 row) -> f64 {
  if(command.source) return 0.0;  //XBUS: the commands come from DMEM
  u32 pixel = timing.colorSize == 3 ? 4 : timing.colorSize == 2 ? 2 : 1;
  u32 width = timing.colorWidth + 1;
  u32 y = row < 0 ? 0 : row;
  u32 list = (u32)command.current >> 20;
  bool depth = timing.cycleType < 2 && (timing.zCompare || timing.zUpdate);
  if(depth) timing.depthSeen = 1;  //for the SP DMA's placement (rsp/dma.cpp)
  f64 clocks = 0.0;
  if(list == (timing.colorAddress + y * width * pixel & 0xffffff) >> 20) clocks += timing.listColor;
  if(depth && list == (timing.depthAddress + y * width * 2 & 0xffffff) >> 20) clocks += timing.listDepth;
  if(vi.active() && list == (vi.io.dramAddress & 0xffffff) >> 20) clocks += vi.io.antialias < 2 ? timing.listViAA : timing.listVi;
  return clocks;
}

auto RDP::timingTriangle(const u64* ops, bool shade, bool texture, bool zbuffer) -> void {
  //edge coefficients: Y in 11.2 signed fixed point, X in 16.16 signed fixed point
  auto s14 = [](u64 v) -> s32 { s32 r = v & 0x3fff; if(r & 0x2000) r -= 0x4000; return r; };
  s32 yl = s14(ops[0] >> 32);
  s32 ym = s14(ops[0] >> 16);
  s32 yh = s14(ops[0] >>  0);
  s32 xl    = (s32)(u32)(ops[1] >> 32), dxldy = (s32)(u32)(ops[1] >> 0);
  s32 xh    = (s32)(u32)(ops[2] >> 32), dxhdy = (s32)(u32)(ops[2] >> 0);
  s32 xm    = (s32)(u32)(ops[3] >> 32), dxmdy = (s32)(u32)(ops[3] >> 0);

  f64 fyh = yh / 4.0, fym = ym / 4.0, fyl = yl / 4.0;
  f64 fxh = xh / 65536.0, fdxhdy = dxhdy / 65536.0;
  f64 fxm = xm / 65536.0, fdxmdy = dxmdy / 65536.0;
  f64 fxl = xl / 65536.0, fdxldy = dxldy / 65536.0;

  timing.spanHidden = 0;
  s32 rowStart = (s32)floor(fyh);
  s32 rowEnd   = (s32)ceil(fyl);
  //rows cut off by the scissor in Y: the RDP steps a triangle down from its top one row at a time and stops at
  //the scissor's bottom, so the rows above the scissor cost 9 clocks each and the rows below nothing (rdp_timing
  //v50; the MGC 2011 demo's background triangles start 10-20 rows above the screen: 1-3% of a list, v46)
  s32 rowsAbove = (rowEnd < (s32)timing.scissorY0 ? rowEnd : (s32)timing.scissorY0) - rowStart;
  if(rowsAbove < 0) rowsAbove = 0;
  if(rowsAbove > 1024) rowsAbove = 1024;  //guard against garbage
  if(rowStart < timing.scissorY0) rowStart = timing.scissorY0;
  if(rowEnd   > timing.scissorY1) rowEnd   = timing.scissorY1;
  if(rowEnd - rowStart > 1024) rowEnd = rowStart + 1024;  //guard against garbage
  bool rowsInside = rowEnd > rowStart;

  f64 cycles = 0.0;
  if(rowsAbove && rowsInside) {
    //the first span's start-up overlaps the walk: 7 clocks (write-only, fill), 36 (IMAGE_READ), 45 (depth)
    f64 overlap = timing.cycleType < 2 && (timing.zCompare || timing.zUpdate) ? 45.0 : timing.cycleType < 2 && timing.imageRead ? 36.0 : 7.0;
    f64 walk = timing.rowAbove * rowsAbove - overlap;
    if(walk > 0.0) cycles += walk;
  }
  //the depth coefficients (after the shade and texture ones), for the depth test on the shadow buffer; primitive depth
  //when the other modes say so
  f64 zTop = 0.0, dzdx = 0.0, dzde = 0.0;
  if(zbuffer) {
    u32 k = 4 + (shade ? 8 : 0) + (texture ? 8 : 0);
    zTop = (s32)(u32)(ops[k] >> 32); dzdx = (s32)(u32)ops[k]; dzde = (s32)(u32)(ops[k + 1] >> 32);
    f64 dzdy = (s32)(u32)ops[k + 1];
    timing.spanZKnown = true;
    if(timing.zSourceT) { timing.spanZ = (f64)timing.primZ * 65536.0; timing.spanDzdx = 0.0; timing.spanDz = 1.0; }
    else { timing.spanDzdx = dzdx; timing.spanDz = (fabs(dzdx) + fabs(dzdy)) / 8192.0 + 1.0; }
  } else timing.spanZKnown = timing.zSourceT && (timing.zCompare || timing.zUpdate);
  if(!zbuffer && timing.spanZKnown) { timing.spanZ = (f64)timing.primZ * 65536.0; timing.spanDzdx = 0.0; timing.spanDz = 1.0; }
  //a row in which no pixel is written (see Timing::emptyRow): the row's
  //first sub-scanline lies above the triangle's top, or the span on it, its edges taken in eighths of a pixel (left
  //down, right up), holds no whole pixel position
  //where the rows and fixed costs below were measured: 1-cycle mode, no anti-aliasing, a colour image wider than 320 pixels
  bool sampled = timing.cycleType == 0 && !timing.antialias && (timing.colorWidth + 1) * (timing.colorSize == 3 ? 4 : timing.colorSize == 2 ? 2 : 1) > 640;
  auto rowSpan = [&](s32 x, s32 row, u32 pixels) -> f64 {
    u32 hidden = timing.spanHidden;
    f64 span = timingSpan(x, row, pixels);
    if(!sampled || timing.spanHidden != hidden) return span;
    f64 ys = row;
    bool empty = ys < fyh || ys >= fyl;
    if(!empty) {
      f64 ea = fxh + fdxhdy * (ys - fyh);
      f64 eb = ys < fym ? fxm + fdxmdy * (ys - fyh) : fxl + fdxldy * (ys - fym);
      if(ea > eb) { f64 t = ea; ea = eb; eb = t; }
      empty = ceil(ceil(eb * 8.0) / 8.0) - ceil(floor(ea * 8.0) / 8.0) <= 0.0;
    }
    if(!empty) return span;
    span -= timing.emptyRow[timing.zUpdate ? 3 : timing.zCompare ? 2 : timing.imageRead ? 1 : 0];
    return span < timing.clipRow ? timing.clipRow : span;
  };
  u32 edgeSpans = 0, edgeWidest = 0, rounds = 0; f64 edgeCycles = 0.0;
  {
    //a row that is walked all the way round. The RDP walks a row from where the major edge (XH) stands on the row's
    //reference sub-scanline towards the far end of the span, counting the pixels in 12 bits. A row is drawn when one of
    //its four sub-scanlines is valid and the four do not all lie beyond the same side of the scissor - and that is tested
    //with the edges as they are on all four, the sub-scanlines above YH and below YL included, where the edges have
    //crossed. So the tip of a sliver just outside the scissor can be a drawn row whose span, clamped to the scissor, ends
    //on the scissor's edge behind the start of the walk: the counter goes round, 4096 pixels at the pipeline rate (2
    //clocks each in 2-cycle mode) with nothing drawn. Timed one by one on the console, 9 rows of 1634 triangles of Beetle
    //Adventure Racing's intro took 8106 to 8289 clocks more than the triangle's few pixels; this test finds those nine
    //and no other (task_timing v47 / v48). A frame of the intro has 0 to 4 of them: up to 2.6% of its list.
    //The edge walk is the one of parallel-rdp's span_setup.comp (ares/n64/vulkan/parallel-rdp, MIT licence).
    auto sx = [](s64 v, u32 bits) -> s32 { v &= (1ll << bits) - 1; if(v >> (bits - 1)) v -= 1ll << bits; return (s32)v; };
    bool flip = ops[0] >> 55 & 1;
    s64 XL = sx(ops[1] >> 32, 28) >> 1, DXL = sx((u32)ops[1] >> 2, 28) >> 1;
    s64 XH = sx(ops[2] >> 32, 28) >> 1, DXH = sx((u32)ops[2] >> 2, 28) >> 1;
    s64 XM = sx(ops[3] >> 32, 28) >> 1, DXM = sx((u32)ops[3] >> 2, 28) >> 1;
    bool offset = flip == (bool)(ops[2] >> 31 & 1);  //the reference sub-scanline is the row's last instead of its first
    s32 lo = timing.scissorQuarter[0] << 1, hi = timing.scissorQuarter[2] << 1;  //in eighths of a pixel
    s32 ylo = yh > timing.scissorQuarter[1] ? yh : timing.scissorQuarter[1], yhi = yl < timing.scissorQuarter[3] ? yl : timing.scissorQuarter[3];
    s32 yBase = yh & ~3;
    auto snap = [&](s64 x) -> s32 { s32 v = sx(x, 27); return v >> 12 | ((v & 0xfff) != 0); };
    u32 round = 0;
    for(s32 y = ylo >> 2; y <= (yhi - 1) >> 2 && yhi > ylo && y - (ylo >> 2) < 1024; y++) {
      s32 left = 0xffff, right = 0; bool any = false, over = true, under = true;
      for(s32 ys = y * 4; ys < y * 4 + 4; ys++) {
        s32 major = snap(XH + (ys - yBase) * DXH);
        s32 minor = snap(ys < ym ? XM + (ys - yBase) * DXM : XL + (ys - ym) * DXL);
        s32 l = flip ? major : minor, r = flip ? minor : major;
        over &= (l < r ? l : r) >= hi; under &= (l > r ? l : r) < lo;
        if(ys < ylo || ys >= yhi || (l >> 1) > (r >> 1)) continue;  //outside the triangle in Y, or the edges have crossed
        l = l < lo ? lo : l > hi ? hi : l; r = r < lo ? lo : r > hi ? hi : r;
        if(l < left) left = l; if(r > right) right = r; any = true;
      }
      if(!any || over || under) continue;
      s32 start = (s32)(u32)(XH + (s64)(y - (yh >> 2)) * (DXH << 2) + (offset ? 3 * DXH : 0)) >> 15;
      s32 length = flip ? (right >> 3) - start : start - (left >> 3);
      if(length < 0) { round += length & 0xfff; rounds++; continue; }
      //a drawn row whose centre line lies outside [YH, YL): the first and the last row of a triangle whose corners are
      //not on whole rows. The loop below goes by the centre line and does not see them; the RDP draws them like any
      //other row. Timed one by one behind their predecessors, 1767 depth-tested triangles of Beetle Adventure Racing
      //were 15 / 64 / 121 clocks short with 0 / 1 / 2 such rows (task_timing v49)
      f64 yc = y + 0.5;
      if((yc < fyh || yc >= fyl) && y >= rowStart && y < rowEnd) {
        s32 px0 = left >> 3, px1 = right >> 3;
        if(px1 > timing.scissorX1 - 1) px1 = timing.scissorX1 - 1;
        u32 pixels = px1 >= px0 ? px1 - px0 + 1 : 1;
        f64 ycz = yc < fyh ? fyh : fyl;
        if(zbuffer && !timing.zSourceT) timing.spanZ = zTop + dzde * (ycz - fyh) - dzdx * (fxh + fdxhdy * (ycz - fyh));
        edgeCycles += rowSpan(px0, y, pixels); edgeSpans++; if(pixels > edgeWidest) edgeWidest = pixels;
      }
    }
    //a row walked all the way round costs 128 to 161 clocks beyond its pixels (task_timing v49)
    if(round) cycles += (timing.cycleType == 0 ? 1.0 : timing.cycleType == 1 ? 2.0 : 0.5) * round + timing.roundRow * rounds;
  }
  u32 widest = edgeWidest, spans = edgeSpans;
  cycles += edgeCycles;
  for(s32 row = rowStart; row < rowEnd; row++) {
    f64 yc = row + 0.5;
    if(yc < fyh || yc >= fyl) continue;
    f64 xMajor = fxh + fdxhdy * (yc - fyh);
    f64 xMinor = yc < fym ? fxm + fdxmdy * (yc - fyh) : fxl + fdxldy * (yc - fym);
    f64 x0 = xMajor < xMinor ? xMajor : xMinor;
    f64 x1 = xMajor < xMinor ? xMinor : xMajor;
    //the RDP walks each row as four sub-scanlines and the span it writes runs from the leftmost to the
    //rightmost edge position among them, so a slanted edge widens the span: on the console a triangle whose
    //edges move 8 px per row costs like one 6 px wider (rdp_timing v36), and the games' lists come out
    //1-3% dearer than the centre-line width says (v37/v38). Write-only spans narrower than 16 pixels do not
    //widen: apex triangles 1-32 pixels wide cost no more than rectangles of their mean width (v32)
    f64 x0c = x0, x1c = x1;
    for(s32 k = 0; k < 4; k++) {
      f64 ys = row + 0.125 + 0.25 * k;
      if(ys < fyh || ys >= fyl) continue;
      f64 a = fxh + fdxhdy * (ys - fyh);
      f64 b = ys < fym ? fxm + fdxmdy * (ys - fyh) : fxl + fdxldy * (ys - fym);
      if(a > b) { f64 t = a; a = b; b = t; }
      if(a < x0) x0 = a;
      if(b > x1) x1 = b;
    }
    if(x1c - x0c < 16.0 && !timing.memoryBound) { x0 = x0c; x1 = x1c; }
    //the scissor does not make the cut-off part of a span free (rdp_timing v46-v48). The RDP walks a span from
    //the major edge (XH): the pixels in front of the scissor on that side go by at the pipeline rate (1 clock
    //per pixel in 1-cycle mode, 2 in 2-cycle, about 0.5 in fill / copy), what sticks out beyond the far scissor
    //edge is free, and a row without a single visible pixel is not walked at all: 11 clocks whatever its width
    //and side. A span that reads memory overlaps part of its start-up with the walk (15 clocks x rate with
    //IMAGE_READ, 6 x rate more with depth). The large background triangles of the MGC 2011 demo extend
    //hundreds of pixels beyond the screen: 4-10% of a list.
    if(x1 < timing.scissorX0 || x0 >= timing.scissorX1) {
      cycles += timing.clipRow;
    } else {
      bool majorLeft = ops[0] >> 55 & 1;
      f64 cut = majorLeft ? (x0 < timing.scissorX0 ? (f64)timing.scissorX0 - x0 : 0.0) : (x1 > timing.scissorX1 ? x1 - (f64)timing.scissorX1 : 0.0);
      if(cut > 2048.0) cut = 2048.0;  //guard against garbage
      if(cut > 0.0) {
        bool touching = majorLeft && x1 <= timing.scissorX0;  //ends on the scissor edge: walked, nothing drawn below
        bool depth = timing.cycleType < 2 && (timing.zCompare || timing.zUpdate);
        f64 rate = timing.cycleType == 0 ? 1.0 : timing.cycleType == 1 ? 2.0 : 0.5;
        f64 overlap = timing.cycleType < 2 ? ((timing.imageRead ? 15.0 : 0.0) + (depth ? 6.0 : 0.0)) * rate : 0.0;
        cycles += touching ? rate * cut + 4.0 + overlap * (depth ? 1.0 : 0.67) : rate * cut - overlap;
      }
    }
    if(x0 < timing.scissorX0) x0 = timing.scissorX0;
    if(x1 > timing.scissorX1) x1 = timing.scissorX1;
    if(x1 <= x0) continue;
    u32 pixels = (u32)(x1 - x0 + 0.5);
    if(pixels == 0) pixels = 1;
    if(pixels > widest) widest = pixels;
    spans++;
    if(zbuffer && !timing.zSourceT) timing.spanZ = zTop + dzde * (yc - fyh) - dzdx * xMajor;
    cycles += rowSpan((s32)floor(x0), row, pixels);
  }
  timing.spanZKnown = false;
  //per-primitive overhead (can be slightly negative: setup overlaps the previous primitive)
  cycles += rdp_tm_prim_overhead((enum rdp_tm_mode)timing.mode, widest ? widest : 1);
  if(shade || texture) cycles += 3.0;
  //ATOMIC_PRIM serialises the primitives: 20 clocks each (Donkey Kong 64 sets it; rdp_timing v24/v25:
  //-3.3% / -1.5..1.9% of its frames with the bit cleared). Anti-aliasing costs about 3.5 clocks per
  //span in 1-cycle mode (DK64 -3.2%) and nothing in 2-cycle mode (Beetle Adventure Racing: 0).
  if(timing.atomicPrim) cycles += timing.atomicCost;
  if(timing.antialias && timing.cycleType == 0) cycles += timing.aaSpanCost * (f64)spans;
  //a blend-only triangle (IMAGE_READ, no depth); the fixed costs of the kinds measured with strips: Timing::blendOnlyTri1
  if(timing.memoryBound && !(timing.zCompare || timing.zUpdate) && timing.cycleType < 2) {
    if(sampled) cycles += timing.blendOnlyTri1 + (texture ? timing.blendOnlyTexture : 0.0) - timing.blendOnlyRow * (f64)spans;
    else cycles += timing.blendOnlyTri;
  }
  if(sampled && spans) {
    if(timing.zUpdate) cycles += timing.depthTri1[1];
    else if(timing.zCompare && timing.imageRead) cycles += timing.depthTri1[0];
    else if(!timing.memoryBound) cycles += timing.writeOnlyTri1;
  }
  //a 2-cycle depth triangle: one whose spans all fail the depth test takes 36 clocks more than its spans say (with
  //Z_UPDATE), one without IMAGE_READ that draws 31 clocks less (task_timing v89)
  if(timing.cycleType == 1 && timing.zCompare && timing.zUpdate && spans) {
    if(timing.spanHidden >= spans) cycles += timing.hiddenTri;
    else if(!timing.imageRead) cycles += timing.depthWriteTri;
  }
  if(!timing.memoryBound && timing.cycleType < 2) {
    //a write-only triangle (no image read, no depth): the texture words add 6 clocks to an 8-row triangle
    //(rdp_timing v44/v47/v48: 33.4 against 32.7 clocks per span with and without texture)
    cycles += timing.writeOnlyTri;
    if(shade) cycles += timing.writeOnlyShade;
    if(texture) cycles += timing.writeOnlyTexture;
  }
  if(timing.cycleType < 2 && spans) {
    //a triangle cannot finish before its command words are taken in and each of its rows has had its 11
    //clocks: 15 clocks for the edge words, +9 with shade, +31 with texture, +10 when the spans read the
    //colour image. One-row write-only triangles cost 26 / 35 / 65 clocks on the console, two rows 77, four
    //103 (from there on the spans' own cost is the larger), a one-row blended one 76 (rdp_timing v32). The
    //42 clocks this used to add to every write-only triangle stood in for the scissor cost above.
    f64 least = 15.0 + (shade ? 9.0 : 0.0) + (texture ? 31.0 : 0.0) + (timing.imageRead ? 10.0 : 0.0) + 11.0 * (f64)spans;
    if(cycles < least) cycles = least;
  }
  if(spans == 0) {
    //a triangle without a visible span still has its command words taken in: 23.5 clocks for the edge words alone,
    //66 with shade and texture, 76 with depth, whatever the number of rows below the scissor; one wholly above the
    //scissor is walked down to its last row: 16 clocks + 9 per row (+43 with ATOMIC_PRIM) (rdp_timing v50)
    f64 least = shade || texture || zbuffer ? 16.3 + (shade ? 9.0 : 0.0) + (texture ? 31.0 : 0.0) + (zbuffer ? 10.0 : 0.0) + 11.0 : 23.5;
    if(rowsAbove && !rowsInside) cycles = 16.0 + timing.rowAbove * rowsAbove + (timing.atomicPrim ? 43.0 : 0.0);
    if(cycles < least) cycles = least;
  }
  timingAdd(cycles, timingPlacement(rowStart));
}

auto RDP::timingRectangle(s32 x0, s32 y0, s32 x1, s32 y1, bool fill) -> void {
  //coordinates in 10.2 fixed point; fill/copy rectangles are inclusive of the end coordinate
  s32 px0 = x0 >> 2, px1 = (x1 >> 2) + (timing.cycleType >= 2 ? 1 : 0);
  s32 py0 = y0 >> 2, py1 = (y1 >> 2) + (timing.cycleType >= 2 ? 1 : 0);
  if(px0 < timing.scissorX0) px0 = timing.scissorX0;
  if(py0 < timing.scissorY0) py0 = timing.scissorY0;
  if(px1 > timing.scissorX1) px1 = timing.scissorX1;
  if(py1 > timing.scissorY1) py1 = timing.scissorY1;
  f64 cycles = 0.0;
  u32 width = px1 > px0 ? px1 - px0 : 0;
  if(fill && timing.cycleType == 3 && (timing.colorAddress & 0xffffff) == timing.zShadowAddress) zShadowFill(px0, py0, px1, py1);
  timing.spanZKnown = timing.zCompare || timing.zUpdate;
  timing.spanZ = timing.zSourceT ? (f64)timing.primZ * 65536.0 : 0.0; timing.spanDzdx = 0.0; timing.spanDz = 1.0;
  if(width && py1 > py0) {
    for(s32 row = py0; row < py1; row++) cycles += timingSpan(px0, row, width, true);
  }
  timing.spanZKnown = false;
  cycles += rdp_tm_prim_overhead((enum rdp_tm_mode)timing.mode, width ? width : 1);
  timingAdd(cycles, timingPlacement(py0));
}

auto RDP::timingSyncFull() -> void {
  if(!timing.enable) return;
  timing.syncFullCount++;
  timingAdd(RDP_TM_LIST_BASE);  //list start + Sync_Full
  if(timing.syncQueued == 8) {
    //should never happen (games wait for the DP interrupt); complete the oldest one
    timing.syncQueued--;
    for(u32 n : range(timing.syncQueued)) timing.syncTargets[n] = timing.syncTargets[n + 1];
    timingComplete();
  }
  timing.syncTargets[timing.syncQueued++] = timing.submitted;
  //what a CPU cache line fill costs the RDP beside the next frame: this frame's average over its time (timingLoss);
  //the time that is neither span nor load counts with cpuRest
  if(timing.frameWork > 0.0) {
    f64 rest = timing.frameWork > timing.lossWork ? timing.frameWork - timing.lossWork : 0.0;
    timing.cpuLossData = (timing.lossData + rest * timing.cpuRest[0]) / (timing.lossWork + rest);
    timing.cpuLossInstruction = (timing.lossInstruction + rest * timing.cpuRest[1]) / (timing.lossWork + rest);
  }
  timing.lossData = timing.lossInstruction = timing.lossWork = timing.frameWork = 0.0;
}

//advance the RDP by up to 'clocks' system clocks of queued work; returns the clocks consumed
auto RDP::timingStep(u32 clocks) -> u32 {
  if(timing.pending == 0) return 0;
  u64 work = clocks;
  if(timing.pendingVi > 0.0 && !vi.picture()) {
    //the VI is outside the picture: the queued work goes without the part the VI's traffic adds to it
    f64 rest = max(1.0, (f64)timing.pending - timing.pendingVi);
    f64 done = clocks * ((f64)timing.pending / rest) + timing.viCarry;
    work = (u64)done;
    timing.viCarry = done - (f64)work;
    if(work > timing.pending) {
      clocks = max(1u, (u32)(rest + 0.5));  //what is left takes its time without the VI's part
      work = timing.pending;
      timing.viCarry = 0.0;
    }
  } else if(work > timing.pending) {
    work = timing.pending;
    clocks = (u32)work;
  }
  timing.pendingVi = work < timing.pending ? timing.pendingVi * (1.0 - (f64)work / (f64)timing.pending) : 0.0;
  timing.pending -= work;
  timing.completed += work;
  while(timing.syncQueued && timing.completed >= timing.syncTargets[0]) {
    timing.syncQueued--;
    for(u32 n : range(timing.syncQueued)) timing.syncTargets[n] = timing.syncTargets[n + 1];
    timingComplete();
  }
  return clocks;
}

//a Sync_Full has finished executing: signal the CPU
auto RDP::timingComplete() -> void {
  if(!command.crashed) {
    mi.raise(MI::IRQ::DP);
    if(timing.pending == 0) {
      command.bufferBusy = 0;
      command.pipeBusy = 0;
      command.startGclk = 0;
    }
  }
  if(timing.zPassAuto) {
    //estimate the share of depth-tested pixels that pass from the overdraw of the frame just
    //finished: drawing n layers in random order, the k-th layer passes with probability 1/k,
    //so the fraction is H(n)/n (1.0 for a single layer, 0.75 for two, ~0.6 for three)
    //over the area the depth-tested spans were drawn in: the scissor in force at the Sync_Full is often another one
    //(Beetle Adventure Racing draws its 3D view in 276 x 148 and its 2D overlay full screen: 1.9 times the area)
    f64 area = timing.frameZArea > 0.0 ? timing.frameZArea : (f64)(timing.scissorX1 - timing.scissorX0) * (timing.scissorY1 - timing.scissorY0);
    if(area > 0 && timing.frameZPixels > 0) {
      f64 n = timing.frameZPixels / area;
      if(n < 1.0) n = 1.0;
      f64 h = log(n) + 0.5772 + 0.5 / n;  //harmonic number
      f64 f = h / n;
      if(f > 1.0) f = 1.0;
      if(f < 0.5) f = 0.5;
      timing.zPassFraction = f;
      timing.zPassLoss = 1.0 / n;  //for what a CPU transfer costs: what is drawn over something else is taken to fail
    }
  }
  timing.frameZPixels = 0;
  timing.frameZArea = 0.0;
  timing.framePixels = 0;
  timing.frameCycles = 0;
}

//account for one complete RDP command (ops[0] holds the first 64-bit word)
auto RDP::timingCommand(const u64* ops, u32 length) -> void {
  if(!timing.enable) return;
  auto& t = timing;
  u64 before = t.submitted - t.delayed;
  timingWork(ops, length);
  u64 after = t.submitted - t.delayed;

  //the fetch pointer (see Timing::ranges): one record per command, or per run of short commands
  u32 start = t.rangeCursor;
  u32 end = start + length * 8;
  if(end > command.end) end = command.end;
  t.rangeCursor = end;
  bool fresh = t.rangeFresh;
  u32 code = ops[0] >> 56 & 0x3f;
  //the kind of drawing, for what a CPU transfer beside it costs: a triangle of more than 8 lines, a smaller one, a
  //fill rectangle, a texture rectangle (task_timing v84)
  u8 kind = Timing::KindNone;
  if(code >= 0x08 && code <= 0x0f) kind = (((i32)(ops[0] >> 32 << 18) >> 18) - ((i32)(ops[0] << 18) >> 18)) >> 2 > 8 ? Timing::KindLargeTriangle : Timing::KindSmallTriangle;
  else if(code == 0x36) kind = Timing::KindFillRectangle;
  else if(code == 0x24 || code == 0x25) kind = Timing::KindTextureRectangle;
  if(code >= 0x08 && code <= 0x0f && t.cycleType == 1 && !t.imageRead && !t.zCompare && !t.zUpdate) kind |= Timing::KindWriteOnly;
  if(t.rangeCount && !fresh) {
    auto& last = t.ranges[(t.rangeHead + t.rangeCount - 1) & 4095];
    if(last.kind == kind && last.end == start && last.after == before && (last.after - last.before) + (after - before) <= 256) {
      last.end = end;
      last.after = after;
      return;
    }
  }
  if(fresh) { t.rangeFreshBefore = before; t.rangeFresh = 0; }
  if(t.rangeCount == 4096) { t.rangeHead = (t.rangeHead + 1) & 4095; t.rangeCount--; }
  t.ranges[(t.rangeHead + t.rangeCount) & 4095] = {start, end, before, after, fresh, kind, t.segment};
  t.rangeCount++;
}

auto RDP::timingWork(const u64* ops, u32 length) -> void {
  u64 op = ops[0];
  u32 code = op >> 56 & 0x3f;
  const f64 state = rdp_tm_state_cmd(command.source);

  //bytes per texel of the texture image, times two (so that 4bpp is 1)
  auto texelBytes2 = [&](u32 texels) -> u32 {
    return timing.textureSize == 3 ? texels * 8 : timing.textureSize == 2 ? texels * 4 : timing.textureSize == 1 ? texels * 2 : texels;
  };

  switch(code) {
  case 0x08: timingTriangle(ops, 0, 0, 0); break;
  case 0x09: timingTriangle(ops, 0, 0, 1); break;
  case 0x0a: timingTriangle(ops, 0, 1, 0); break;
  case 0x0b: timingTriangle(ops, 0, 1, 1); break;
  case 0x0c: timingTriangle(ops, 1, 0, 0); break;
  case 0x0d: timingTriangle(ops, 1, 0, 1); break;
  case 0x0e: timingTriangle(ops, 1, 1, 0); break;
  case 0x0f: timingTriangle(ops, 1, 1, 1); break;

  case 0x24:   //Texture_Rectangle
  case 0x25: { //Texture_Rectangle_Flip
    s32 x1 = n12(op >> 44), y1 = n12(op >> 32);
    s32 x0 = n12(op >> 12), y0 = n12(op >>  0);
    timingRectangle(x0, y0, x1, y1, false);
  } break;

  case 0x26:   //Sync_Load
  case 0x27:   //Sync_Pipe
  case 0x28:   //Sync_Tile
    timingAdd(rdp_tm_sync(code));
    break;
  case 0x29: timingSyncFull(); break;  //Sync_Full

  case 0x2d: { //Set_Scissor: XH/YH (upper-left) in the high bits, XL/YL (lower-right) in the low bits
    timing.scissorX0 = (s32)n12(op >> 44) >> 2;
    timing.scissorY0 = (s32)n12(op >> 32) >> 2;
    timing.scissorX1 = ((s32)n12(op >> 12) + 3) >> 2;
    timing.scissorY1 = ((s32)n12(op >>  0) + 3) >> 2;
    timing.scissorQuarter[0] = n12(op >> 44); timing.scissorQuarter[1] = n12(op >> 32); timing.scissorQuarter[2] = n12(op >> 12); timing.scissorQuarter[3] = n12(op >> 0);
    timingAdd(state);
  } break;

  case 0x2f: { //Set_Other_Modes
    timing.cycleType = n2(op >> 52);
    timing.imageRead = n1(op >>  6);
    timing.zUpdate   = n1(op >>  5);
    timing.zCompare  = n1(op >>  4);
    timing.atomicPrim = n1(op >> 55);
    timing.antialias  = n1(op >>  3);
    timing.zModeT     = n2(op >> 10);
    timing.zSourceT   = n1(op >>  2);
    timingMode();
    timingAdd(state);
  } break;

  case 0x30: { //Load_TLUT
    s32 s0 = n12(op >> 44) >> 2, s1 = n12(op >> 12) >> 2;
    u32 count = s1 >= s0 ? s1 - s0 + 1 : 0;
    f64 cost = timingLoad(rdp_tm_load_tlut(count));
    timingLoss(cost, timing.cpuLoad[0], timing.cpuLoad[1]);
    timingAdd(cost);
  } break;

  case 0x33: { //Load_Block
    s32 s0 = n12(op >> 44), s1 = n12(op >> 12);
    u32 texels = s1 >= s0 ? s1 - s0 + 1 : 0;
    u32 bytes = texelBytes2(texels) >> 1;
    f64 cost = timingLoad(rdp_tm_load_block((bytes + 1) >> 1));
    timingLoss(cost, timing.cpuLoad[0], timing.cpuLoad[1]);
    timingAdd(cost);
  } break;

  case 0x34: { //Load_Tile
    s32 s0 = n12(op >> 44) >> 2, t0 = n12(op >> 32) >> 2;
    s32 s1 = n12(op >> 12) >> 2, t1 = n12(op >>  0) >> 2;
    u32 w = s1 >= s0 ? s1 - s0 + 1 : 0;
    u32 h = t1 >= t0 ? t1 - t0 + 1 : 0;
    u32 stride   = texelBytes2(timing.textureWidth + 1) >> 1;
    u32 rowBytes = texelBytes2(w) >> 1;
    u32 address  = timing.textureAddress + t0 * stride + (texelBytes2(s0) >> 1);
    if(h > 1024) h = 1024;  //guard against garbage
    //rows of the source image further apart than 512 / 1024 bytes cost 1.2 / 2.3 clocks more each (rdp_timing v34: a 32x32
    //RGBA16 tile out of a 320-pixel-wide image +4.8%, out of a 640-pixel-wide one +8.5%)
    f64 strideCost = stride >= 1024 ? timing.loadStrideWide : stride >= 512 ? timing.loadStride : 0.0;
    f64 cost = timingLoad(rdp_tm_load_tile(address, stride, rowBytes, h) + strideCost * h);
    timingLoss(cost, timing.cpuLoad[0], timing.cpuLoad[1]);
    timingAdd(cost);
  } break;

  case 0x2e: { //Set_Prim_Depth
    timing.primZ = n15(op >> 16);
    timingAdd(state);
  } break;

  case 0x37: { //Set_Fill_Color
    timing.fillColorT = (u32)op;
    timingAdd(state);
  } break;

  case 0x36: { //Fill_Rectangle
    s32 x1 = n12(op >> 44), y1 = n12(op >> 32);
    s32 x0 = n12(op >> 12), y0 = n12(op >>  0);
    timingRectangle(x0, y0, x1, y1, true);
  } break;

  case 0x3d: { //Set_Texture_Image
    timing.textureSize    = n2(op >> 51);
    timing.textureWidth   = n10(op >> 32);
    timing.textureAddress = n26(op >> 0);
    timingAdd(state);
  } break;

  case 0x3e: { //Set_Mask_Image
    timing.depthAddress = n26(op >> 0);
    timingAdd(state);
  } break;

  case 0x3f: { //Set_Color_Image
    timing.colorSize    = n2(op >> 51);
    timing.colorWidth   = n10(op >> 32);
    timing.colorAddress = n26(op >> 0);
    timingMode();
    timingAdd(state);
  } break;

  default:
    timingAdd(state);
    break;
  }
}
