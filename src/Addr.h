#pragma once

// Addr - 0.4.169 (user: support more game versions). Every SkyrimSE.exe address in the plugin is written as its
// 1.6.1170 RVA. Game(rva): on 1.6.1170 = base + rva (as before); on another 1.6 build = that build's address of the
// Address Library ID the RVA belongs to (AddrTable.inl, Tools\gen_addr_table.py) + the offset inside it - every hook
// still checks its bytes, so code that changed in that build switches its feature off (Plugin status).

namespace Addr
{
    // Plugin load: reads this game build's Address Library file if it is not 1.6.1170.
    void Init();

    // A game address the plugin can use here: 1.6.1170, or another 1.6 build whose Address Library file was read.
    bool Supported();

    // The address of a 1.6.1170 RVA in this game build. Not mapped (ID missing in this build): the address of a
    // zeroed block, so byte checks fail and nothing is patched there - never call through it (Mapped() first).
    std::uintptr_t Game(std::uintptr_t a_rva1170);

    // a_rva1170 has an address in this build.
    bool Mapped(std::uintptr_t a_rva1170);
}
