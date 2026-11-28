auto RDP::readWord(u32 address, Thread& thread) -> u32 {
  address = (address & 0x1f) >> 2;
  n32 data;

  if(address == 0) {
    //DPC_START
    data.bit(0,23) = command.start;
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 1) {
    //DPC_END
    data.bit(0,23) = command.end;
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 2) {
    //DPC_CURRENT: where the RDP has got to in the ranges it was given (see Timing::ranges)
    data.bit(0,23) = command.current;
    if(timing.enable && timing.pending) {
      auto& t = timing;
      while(t.rangeCount > 1 && t.ranges[t.rangeHead].after + t.delayed <= t.completed) { t.rangeHead = (t.rangeHead + 1) & 4095; t.rangeCount--; }
      if(t.rangeCount) {
        //the command in work has been fetched whole, and what follows it up to FetchAhead bytes on is in the RDP's
        //command buffer already. Those bytes follow the stream: past the end of the range before a new DPC_START
        //they come from the new range
        auto& range = t.ranges[t.rangeHead];
        u32 position = range.end + Timing::FetchAhead;
        if(range.segment == t.segment) { if(position > command.current) position = command.current; }
        else if(position > t.wrapEnd) { position = t.wrapStart + (position - t.wrapEnd); if(position > command.current) position = command.current; }
        data.bit(0,23) = position & ~7;
      }
    }
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 3) {
    //DPC_STATUS
    data.bit( 0) = command.source;
    data.bit( 1) = command.freeze || command.crashed;
    data.bit( 2) = command.flush;
    data.bit( 3) = command.startGclk;
    data.bit( 4) = command.tmemBusy > 0;
    data.bit( 5) = command.pipeBusy > 0;
    data.bit( 6) = command.bufferBusy > 0;
    data.bit( 7) = command.ready;
    data.bit( 8) = 0;  //DMA busy
    data.bit( 9) = command.endValid;
    //START_VALID: a DPC_START written while the RDP is busy stays pending until the RDP has worked through everything it
    //was given before (task_timing v21: on the console F3DEX2, which waits for this bit before it rewinds its 8 KiB
    //output buffer again, never gets more than the buffer ahead of the RDP; with the bit cleared at the next DPC_END
    //write it got up to five buffers ahead here and finished its task 3 to 8% early)
    data.bit(10) = command.startValid;
    //(the ranges are queued in the order of their work, so the last one that began at a new DPC_START decides.
    //Looking through all of them at every read made a microcode that polls this register and never reads
    //DPC_CURRENT, libdragon's, run at a twentieth of the speed)
    if(timing.enable && timing.pending && timing.rangeFreshBefore + timing.delayed > timing.completed) data.bit(10) = 1;
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 4) {
    //DPC_CLOCK
    data.bit(0,23) = command.clock - (Thread::clock - thread.clock) / 3;
    cpu.forceSynchronize();
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 5) {
    //DPC_BUSY
    data.bit(0,23) = command.bufferBusy;
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 6) {
    //DPC_PIPE_BUSY
    data.bit(0,23) = command.pipeBusy;
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 7) {
    //DPC_TMEM_BUSY
    data.bit(0,23) = command.tmemBusy;
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  debugger.ioDPC(Read, address, data);
  return data;
}

auto RDP::writeWord(u32 address, u32 data_, Thread& thread) -> void {
  address = (address & 0x1f) >> 2;
  n32 data = data_;

  if(address == 0) {
    //DPC_START
    if(!command.startValid) command.start = data.bit(0,23) & ~7;
    command.startValid = 1;
  }

  if(address == 1) {
    //DPC_END
    command.end = data.bit(0,23) & ~7;
    if(command.startValid) { timing.rangeFresh = 1; timing.wrapEnd = command.current; timing.wrapStart = command.start; timing.segment++; }
    if(command.startValid) {
      command.current = command.start;
      command.startValid = 0;
    }
    timing.rangeCursor = command.current;
    flushCommands();
    if(&thread == &cpu) cpu.forceSynchronize();
  }

  if(address == 2) {
    //DPC_CURRENT (read-only)
  }

  if(address == 3) {
    //DPC_STATUS
    if(data.bit(0)) command.source = 0;
    if(data.bit(1)) command.source = 1;
    if(data.bit(2)) command.freeze = 0, flushCommands();
    if(data.bit(3)) command.freeze = 1;
    if(data.bit(4)) command.flush = 0;
    if(data.bit(5)) command.flush = 1;
    if(data.bit(6) && !command.crashed) command.tmemBusy = 0;
    if(data.bit(7) && !command.crashed) command.pipeBusy = 0;
    if(data.bit(8) && !command.crashed) command.bufferBusy = 0;
    if(data.bit(9)) { command.clock = (Thread::clock - thread.clock) / 3; timing.clockRemainder = 0; }
  }

  if(address == 4) {
    //DPC_CLOCK (read-only)
  }

  if(address == 5) {
    //DPC_BUSY (read-only)
  }

  if(address == 6) {
    //DPC_PIPE_BUSY (read-only)
  }

  if(address == 7) {
    //DPC_TMEM_BUSY (read-only)
  }

  debugger.ioDPC(Write, address, data);
}

auto RDP::IO::readWord(u32 address, Thread& thread) -> u32 {
  address = (address & 0xfffff) >> 2;
  n32 data;

  if(address == 0) {
    //DPS_TBIST
    data.bit(0)    = bist.check;
    data.bit(1)    = bist.go;
    data.bit(2)    = bist.done;
    data.bit(3,10) = bist.fail;
  }

  if(address == 1) {
    //DPS_TEST_MODE
    data.bit(0) = test.enable;
  }

  if(address == 2) {
    //DPS_BUFTEST_ADDR
    data.bit(0,6) = test.address;
  }

  if(address == 3) {
    //DPS_BUFTEST_DATA
    data.bit(0,31) = test.data[test.address];
  }

  self.debugger.ioDPS(Read, address, data);
  return data;
}

auto RDP::IO::writeWord(u32 address, u32 data_, Thread& thread) -> void {
  address = (address & 0xfffff) >> 2;
  n32 data = data_;

  if(address == 0) {
    //DPS_TBIST
    bist.check = data.bit(0);
    bist.go    = data.bit(1);
    if(data.bit(2)) bist.done = 0;
  }

  if(address == 1) {
    //DPS_TEST_MODE
    test.enable = data.bit(0);
  }

  if(address == 2) {
    //DPS_BUFTEST_ADDR
    test.address = data.bit(0,6);
  }

  if(address == 3) {
    //DPS_BUFTEST_DATA
    u32 value = data.bit(0,31);
    u32 column = test.address % 4;
    
    if(column == 2) {
      value &= 0xFF;
    } else if(column == 3) {
      value = 0;
    }

    test.data[test.address] = value;
  }

  self.debugger.ioDPS(Write, address, data);
}

auto RDP::flushCommands() -> void {
  if(command.freeze || command.crashed) return;
  command.bufferBusy = 1;
  command.pipeBusy = 1;
  command.startGclk = 1;
  if(command.end > command.current) {
    if(!mapIdentityWarned && !rdram.mapIdentity) {
      debug(unusual, "[RDP] started while RDRAM DeviceId map is non-identity");
      mapIdentityWarned = 1;
    }
    render();
  }
  if(!timing.enable || timing.pending == 0) command.bufferBusy = 0;
  command.ready = 1;
}
