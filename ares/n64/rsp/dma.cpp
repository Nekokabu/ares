auto RSP::dmaQueue(u32 clocks, Thread& thread, u32 head) -> void {
  if(rdp.timing.enable && vi.picture()) clocks = (u32)(clocks * (1.0 + ((vi.io.antialias < 2 ? DmaViFactor : DmaViFactorAA3) - 1.0) * rdp.timing.viPicture));  //only while the VI reads the picture
  dma.clock = (Thread::clock - thread.clock) - clocks;
  dma.data = dma.clock + head;
}

auto RSP::dmaStep(u32 clocks) -> void {
  if(dma.busy.any()) {
    dma.clock += clocks;
    if(dma.clock >= 0) {
      dmaTransferStep();
    }
  } else if(dma.idle < 1 << 24) {
    dma.idle += clocks;
  }
}

//what one row of a transfer costs the RDP while it has work in flight (rdp_timing v52: transfers started by the CPU
//beside four game lists, by direction, length and spacing; v53: the same when a microcode feeds the RDP through its
//output buffer, 300 clocks per 1 KiB read + write against 293 here; v54: 344 B at a time with a DP_END write after
//each, 81 to 101 against 99). 'start' is the first row of a transfer.
auto RSP::dmaContention(bool start) -> f64 {
  auto& t = rdp.timing;
  u32 units = (dma.current.length + 8) / 8;
  f64 clocks = dma.busy.read ? t.contendDmaRead + units * t.contendDmaReadUnit : t.contendDmaWrite + units * t.contendDmaWriteUnit;
  u32 gap = dma.idle / 3;  //RDP clocks since the previous transfer ended
  //not while the VI reads the picture in AA modes 0 / 1: a graphics task's own transfers, replayed by a microcode beside
  //the RDP on the finished list with the pauses between them times 1 to 16 (four lists of Beetle Adventure Racing, its
  //VI mode; 82 to 2400 transfers a row, counted), cost the RDP 39 to 62 clocks each whatever the pause; the term fitted
  //to them comes out at -0.03 of this one (task_timing v91). With the VI off the same rows leave it undecided.
  if(start && gap >= 38 && !(vi.picture() && vi.io.antialias < 2)) clocks += (dma.busy.read ? t.contendDmaReadGap : t.contendDmaWriteGap) * log2((f64)(gap > 8192 ? 8192 : gap) / 38.0);
  f64 extra = 0.0;
  if(start) {
    //where the transfer's RDRAM side is (rdp_timing v57, with the VI off and in the titles' VI modes): in the megabyte
    //of the colour buffer it costs 3.0 to 6.2 clocks more, in that of the depth buffer of a list that uses depth 3.5 to
    //5.1; in the megabyte the VI shows, in AA modes 0/1, 4.1 to 4.7 more for 168 B / 344 B back to back, 10.3 / 12.0
    //for 1024 B and 6.5 to 7.8 after a pause; in the MGC demo's AA mode 2 1.9 to 2.4, 4.3 / 4.8 and 1.5 to 3.5
    u32 megabyte = (u32)dma.current.dramAddress >> 20;
    bool depth = t.depthSeen || t.depthLast;  //the frame being drawn, or the one before it, uses the depth buffer
    if(megabyte == (t.colorAddress & 0xffffff) >> 20) clocks += t.dmaColor;
    else if(depth && megabyte == (t.depthAddress & 0xffffff) >> 20) clocks += t.dmaDepth;
    if(vi.picture() && megabyte == ((u32)vi.io.dramAddress & 0xffffff) >> 20) {
      if(vi.io.antialias < 2) extra = (dma.busy.read ? t.dmaVi : t.dmaViWrite) + units * t.dmaViUnit + (gap >= 38 ? (dma.busy.read ? t.dmaViGap : t.dmaViGapWrite) : 0.0);
      else extra = t.dmaViAA2 + units * t.dmaViUnitAA2 + (gap >= 38 && dma.busy.read ? t.dmaViGapAA2 : 0.0);
    }
  }
  //beside a write-only triangle the RDP loses about half of that, three quarters while the VI reads the picture: the 25
  //triangles without depth of a Beetle Adventure Racing list (16 of them large and write-only) drawn alone, the task's
  //transfers replayed beside them: 19 clocks a transfer with the VI off, 33 with the game's VI, where the model had
  //37 and 44 (task_timing v93)
  if(rdp.timingWriteOnly()) clocks *= vi.picture() ? t.dmaWriteOnlyVi : t.dmaWriteOnly;
  return clocks * rdp.contendScale(RDP::ContendDma) + extra * t.viPicture;
}

auto RSP::dmaTransferStart(Thread& thread, bool chained) -> void {
  if(dma.busy.any()) return;
  if(dma.full.any()) {
    dma.current = dma.pending;
    dma.busy    = dma.full;
    dma.full    = {0,0};
    bool halted = status.halted;
    u32 clocks = dmaClocks(dma.current.length, dma.busy.read, halted), head = 0;
    if(!chained) head += dma.busy.read ? (halted ? DmaClocksReadHalted : DmaClocksRead) : (halted ? DmaClocksWriteHalted : DmaClocksWrite);
    u32 megabyte = (u32)dma.current.dramAddress >> 20 & 7, row = (u32)dma.current.dramAddress >> 11;
    if(dma.row[megabyte] != row) head += DmaClocksRow;
    clocks += ((((u32)dma.current.dramAddress + (u32)dma.current.length + 7) >> 11) - row) * DmaClocksCross;
    dma.row[megabyte] = ((u32)dma.current.dramAddress + (u32)dma.current.length) >> 11;
    dmaQueue(clocks + head, thread, head);
    rdp.timingDelay(dmaContention(true));  //the RDP loses the bus meanwhile
  }
}

auto RSP::dmaTransferStep() -> void {
  if(dma.busy.read) {
    if constexpr(Accuracy::RSP::Recompiler) {
      if(dma.current.pbusRegion) {
        recompiler.invalidate(dma.current.pbusAddress, dma.current.length + 8);
      }
    }
    for(u32 i = 0; i <= dma.current.length; i += 8) {
      if(dma.current.pbusRegion) {
        u64 data = rdram.ram.read<Dual>(dma.current.dramAddress, RBusDevice::SP_DMA);
        imem.write<Dual>(dma.current.pbusAddress, data);
      } else {
        u32 dataLo = rdram.ram.read<Word>(dma.current.dramAddress + 0, RBusDevice::SP_DMA);
        u32 dataHi = rdram.ram.read<Word>(dma.current.dramAddress + 4, RBusDevice::SP_DMA);
        dmem.write<Word>(dma.current.pbusAddress + 0, dataLo);
        dmem.write<Word>(dma.current.pbusAddress + 4, dataHi);
      }
      if(system.homebrewMode) {
        rsp.debugger.dmaReadWord(dma.current.dramAddress, dma.current.pbusRegion, dma.current.pbusAddress);
      }
      dma.current.dramAddress += 8;
      dma.current.pbusAddress += 8;
    }
  }
  if(dma.busy.write) {
    for(u32 i = 0; i <= dma.current.length; i += 8) {
      if(dma.current.pbusRegion) {
        u64 data = imem.read<Dual>(dma.current.pbusAddress);
        rdram.ram.write<Dual>(dma.current.dramAddress, data, RBusDevice::SP_DMA);
      } else {
        u32 dataLo = dmem.read<Word>(dma.current.pbusAddress + 0);
        u32 dataHi = dmem.read<Word>(dma.current.pbusAddress + 4);
        rdram.ram.write<Word>(dma.current.dramAddress + 0, dataLo, RBusDevice::SP_DMA);
        rdram.ram.write<Word>(dma.current.dramAddress + 4, dataHi, RBusDevice::SP_DMA);
      }
      dma.current.dramAddress += 8;
      dma.current.pbusAddress += 8;
    }
  }

  if(dma.current.count) {
    dma.current.count -= 1;
    dma.current.dramAddress += dma.current.skip;
    dmaQueue(dmaClocks(dma.current.length, dma.busy.read), *this);
    rdp.timingDelay(dmaContention(false));
  } else {
    dma.busy = {0,0};
    dma.idle = 0;
    dma.current.length = 0xFF8;
    dmaTransferStart(*this, true);  //the transfer that was waiting starts at once
  }
}
