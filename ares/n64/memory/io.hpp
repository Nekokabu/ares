template<typename T>
struct RCP {  //A device which is part of RCP
  const u32 DefaultReadClocks = 42;  //an RCP register read takes 21 CPU cycles from the edge of the system clock it starts on (cpu_timing v23: SP_STATUS; MI: 10). Clocks = half cycles
  const u32 DefaultWriteCycles = 0;  //not implemented until we implement the CPU write queue
  u32 readCycles = 0;  //a device whose registers answer faster sets this (MI)

  template<u32 Size>
  auto read(u32 address, Thread& thread) -> u64 {
    thread.step(readCycles ? readCycles * 2 : DefaultReadClocks);
    if constexpr(Size == Byte) {
      auto data = ((T*)this)->readWord(address, thread);
      switch(address & 3) {
      case 0: return data >> 24;
      case 1: return data >> 16;
      case 2: return data >>  8;
      case 3: return data >>  0;
      }
    }
    if constexpr(Size == Half) {
      auto data = ((T*)this)->readWord(address, thread);
      switch(address & 2) {
      case 0: return data >> 16;
      case 2: return data >>  0;
      }
    }
    if constexpr(Size == Word) {
      return ((T*)this)->readWord(address, thread);
    }
    if constexpr(Size == Dual) {
      u64 data = ((T*)this)->readWord(address, thread);
      return data << 32 | ((T*)this)->readWord(address + 4, thread);
    }
    unreachable;
  }

  template<u32 Size>
  auto write(u32 address, u64 data, Thread& thread) -> void {
    thread.step(DefaultWriteCycles * 2);
    if constexpr(Size == Byte) {
      switch(address & 3) {
      case 0: return ((T*)this)->writeWord(address, data << 24, thread);
      case 1: return ((T*)this)->writeWord(address, data << 16, thread);
      case 2: return ((T*)this)->writeWord(address, data <<  8, thread);
      case 3: return ((T*)this)->writeWord(address, data <<  0, thread);
      }
    }
    if constexpr(Size == Half) {
      switch(address & 2) {
      case 0: return ((T*)this)->writeWord(address, data << 16, thread);
      case 2: return ((T*)this)->writeWord(address, data <<  0, thread);
      }
    }
    if constexpr(Size == Word) {
      ((T*)this)->writeWord(address, data, thread);
    }
    if constexpr(Size == Dual) {
      ((T*)this)->writeWord(address, data >> 32, thread);
    }
  }
};

template<typename T>
struct SI {  //A device which is reachable only behind SI
  template<u32 Size>
  auto read(u32 address) -> u64 {
    static_assert(Size == Word);  //SI bus will do 32-bit (CPU/DMA)
    if constexpr(Size == Word) {
      return ((T*)this)->readWord(address);
    }
    unreachable;
  }
  
  template<u32 Size>
  auto write(u32 address, u64 data) -> void {
    static_assert(Size == Word);  //SI bus will do 32-bit (CPU/DMA)
    if constexpr(Size == Word) {
      return ((T*)this)->writeWord(address, data);
    }
    unreachable;
  }
};
