#pragma once

// Addr - 0.4.169 (user: support more game versions). Every SkyrimSE.exe address in the plugin is written as its
// 1.6.1170 RVA. Game(rva): on 1.6.1170 = base + rva (as before); on another 1.6 build = that build's address of the
// Address Library ID the RVA belongs to (AddrTable.inl, Tools\gen_addr_table.py) + the offset inside it - every hook
// still checks its bytes, so code that changed in that build switches its feature off (Plugin status).
// 0.5.109 (SE port): Skyrim SE 1.5.97 too - Game(rva) maps the 1.6.1170 RVA to its 1.5.97 twin (AddrTableSE.inl,
// Tools\se1597\gen_se_tables.py); byte checks take the 1.5.97 bytes from Expect().
// 0.5.115: Skyrim 1.7.104 the same way (AddrTable17.inl, Tools\ae1704\gen_17_tables.py; Expect() = 1.7.104 bytes).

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

    // 0.5.109: Skyrim SE 1.5.97 (the SE tables are in use).
    bool IsSE();

    // 0.5.115: Skyrim 1.7.104 (the 1.7.104 tables are in use; PlayerCharacter is 8 bytes longer from 0x2D0 on).
    bool Is17();

    // 0.5.109: the bytes a byte check expects at Game(a_rva1170): a_hex1170 on 1.6, on 1.5.97 (0.5.115: and 1.7.104) the same number of bytes
    // of its 1.5.97 twin (from the dump); a_hex1170 if the RVA has no twin (the check then fails, feature off).
    std::string_view Expect(std::uintptr_t a_rva1170, std::string_view a_hex1170);

    // 0.5.116: the player's BGSActorCellEvent source. 1.7.104 has a new BSTEventSink<BSSystemEvent> at +0x2D8 (ctor, both
    // exes checked), so the source is at +0x2E0 there; CommonLib 3.7's AsBGSActorCellEventSource gives +0x2D8 (AE).
    RE::BSTEventSource<RE::BGSActorCellEvent>* PlayerCellEvents(RE::PlayerCharacter* a_player);

    // 0.5.124: the address of an AE Address Library ID in this 1.6 / 1.7.104 build, 0 when the build has no such ID (or SE).
    std::uintptr_t ById(std::uint64_t a_idAE);
    // 0.5.109: base + an RVA of THIS build (tables written for one build only, e.g. the 1.5.97 player-read sites).
    std::uintptr_t Here(std::uintptr_t a_rva);
}
