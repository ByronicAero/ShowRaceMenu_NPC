# PatchCommonLib.cmake - 0.5.116 (Skyrim 1.7.104 port step 3, user 2026-12-16): two edits to the fetched CommonLibSSE-NG
# 3.7.0 source (build\release\_deps\commonlibsse-src, fetched fresh each build) so it runs on Skyrim 1.7.x:
#  1. REL::Module::load_version: a 1.7 game is AE (3.7 knows minor 4 = VR, 6 = AE, else SE -> 1.7 was "SE": SE IDs, SE file
#     name version-*.bin, SE struct offsets).
#  2. REL::IDDatabase::load_file: Address Library format 5 (versionlib-1-7-*.bin: 0x60-byte header - format, version[4],
#     "SkyrimSE.exe", pointer size, ID count at 0x5C - then one u32 RVA per ID, 0 = none). Read into the same sorted
#     {id, offset} table, in a shared mapping of its own name (CommonLib's v2 name is left to format 2 readers).
# Each edit checks its anchor text; a changed CommonLib stops the configure (no silent half patch).

set(SRMNPC_REL_FILE "${commonlibsse_SOURCE_DIR}/include/REL/Relocation.h")
file(READ "${SRMNPC_REL_FILE}" SRMNPC_REL_TEXT)
string(REPLACE "\r\n" "\n" SRMNPC_REL_TEXT "${SRMNPC_REL_TEXT}")  # git on Windows checks it out CRLF

if (NOT SRMNPC_REL_TEXT MATCHES "ShowRaceMenuNPC 1\\.7 patch")
    # 1. 1.7 = AE
    set(SRMNPC_ANCHOR1 "                    case 6:\n                        _runtime = Runtime::AE;")
    string(FIND "${SRMNPC_REL_TEXT}" "${SRMNPC_ANCHOR1}" SRMNPC_AT1)
    if (SRMNPC_AT1 EQUAL -1)
        message(FATAL_ERROR "PatchCommonLib: REL::Module::load_version anchor not found - CommonLib changed")
    endif ()
    string(REPLACE "${SRMNPC_ANCHOR1}"
        "                    case 6:\n                    case 7:  // ShowRaceMenuNPC 1.7 patch: Skyrim 1.7.x is AE\n                        _runtime = Runtime::AE;"
        SRMNPC_REL_TEXT "${SRMNPC_REL_TEXT}")

    # 2. format 5
    set(SRMNPC_ANCHOR2 "        bool load_file(stl::zwstring a_filename, Version a_version, std::uint8_t a_formatVersion, bool a_failOnError) {\n            try {")
    string(FIND "${SRMNPC_REL_TEXT}" "${SRMNPC_ANCHOR2}" SRMNPC_AT2)
    if (SRMNPC_AT2 EQUAL -1)
        message(FATAL_ERROR "PatchCommonLib: REL::IDDatabase::load_file anchor not found - CommonLib changed")
    endif ()
    set(SRMNPC_V5 [=[
        bool load_file(stl::zwstring a_filename, Version a_version, std::uint8_t a_formatVersion, bool a_failOnError) {
            // ShowRaceMenuNPC 1.7 patch: Address Library format 5 (Skyrim 1.7.99+): flat u32 RVA per ID after a 0x60 header.
            {
                std::ifstream peek(a_filename.data(), std::ios::binary);
                std::int32_t  fileFormat{};
                if (peek && peek.read(reinterpret_cast<char*>(&fileFormat), sizeof(fileFormat)) && fileFormat == 5) {
                    peek.seekg(0, std::ios::end);
                    const auto fileSize = static_cast<std::size_t>(peek.tellg());
                    if (fileSize < 0x60) {
                        return stl::report_and_error("address library file (format 5) too short"sv, a_failOnError);
                    }
                    std::vector<char> data(fileSize);
                    peek.seekg(0);
                    peek.read(data.data(), static_cast<std::streamsize>(fileSize));
                    std::int32_t fileVersion[4]{};
                    std::memcpy(fileVersion, data.data() + 4, sizeof(fileVersion));
                    if (Version(static_cast<std::uint16_t>(fileVersion[0]), static_cast<std::uint16_t>(fileVersion[1]),
                            static_cast<std::uint16_t>(fileVersion[2]), static_cast<std::uint16_t>(fileVersion[3])) != a_version) {
                        return stl::report_and_error("version mismatch"sv, a_failOnError);
                    }
                    std::uint32_t count{};
                    std::memcpy(&count, data.data() + 0x5C, sizeof(count));
                    if (0x60 + static_cast<std::size_t>(count) * 4 > fileSize) {
                        return stl::report_and_error("address library file (format 5) too short for its ID count"sv, a_failOnError);
                    }
                    std::vector<std::uint32_t> rvas(count);
                    std::memcpy(rvas.data(), data.data() + 0x60, static_cast<std::size_t>(count) * 4);
                    std::size_t used = 0;
                    for (const auto rva : rvas) {
                        used += rva != 0 ? 1 : 0;
                    }
                    auto mapname = L"ShowRaceMenuNPC-AddressLibrary-v5-"s;
                    mapname += a_version.wstring();
                    const auto byteSize = used * sizeof(mapping_t);
                    if (_mmap.open(mapname, byteSize)) {
                        _id2offset = { static_cast<mapping_t*>(_mmap.data()), used };
                    } else if (_mmap.create(mapname, byteSize)) {
                        _id2offset = { static_cast<mapping_t*>(_mmap.data()), used };
                        std::size_t j = 0;
                        for (std::size_t id = 0; id < rvas.size(); ++id) {
                            if (rvas[id] != 0) {
                                _id2offset[j++] = { static_cast<std::uint64_t>(id), static_cast<std::uint64_t>(rvas[id]) };
                            }
                        }
                    } else {
                        return stl::report_and_error("failed to create shared mapping"sv, a_failOnError);
                    }
                    return true;
                }
            }
            try {]=])
    string(REPLACE "${SRMNPC_ANCHOR2}" "${SRMNPC_V5}" SRMNPC_REL_TEXT "${SRMNPC_REL_TEXT}")
    file(WRITE "${SRMNPC_REL_FILE}" "${SRMNPC_REL_TEXT}")
    message(STATUS "PatchCommonLib: REL patched for Skyrim 1.7 (AE runtime, Address Library format 5)")
endif ()

# 3. (0.5.117) SkyrimVM::impl (the Papyrus VM) is at +0x210 on 1.7, not +0x200: 1.7.99 added two event sink bases
#    (Amiibo events) before it. 1.6.1170 exe: 61 reads of [SkyrimVM + 0x200] right after the singleton load; 1.7.104: the
#    same 61 at 0x210 (CommonLib 20.1 has the same +0x10). 3.7 read +0x200 -> wrong pointer -> every Papyrus call refused.
#    The two places that read impl get it at +0x10 on 1.7 (SkyrimVM's other members are not used by the plugin).
set(SRMNPC_VM_GET [=[
			inline BSScript::IVirtualMachine* SrmnpcVMImpl(const SkyrimVM* a_vm)
			{
				// ShowRaceMenuNPC 1.7 patch: impl +0x10 on Skyrim 1.7.x (two event sink bases added before it)
				auto at = reinterpret_cast<std::uintptr_t>(std::addressof(a_vm->impl));
				if (REL::Module::get().version() >= REL::Version(1, 7, 0, 0)) {
					at += 0x10;
				}
				return reinterpret_cast<const BSTSmartPointer<BSScript::IVirtualMachine>*>(at)->get();
			}
]=])
foreach (SRMNPC_VM_FILE "src/RE/V/VirtualMachine.cpp" "src/RE/S/SkyrimVM.cpp")
    set(SRMNPC_VM_PATH "${commonlibsse_SOURCE_DIR}/${SRMNPC_VM_FILE}")
    file(READ "${SRMNPC_VM_PATH}" SRMNPC_VM_TEXT)
    string(REPLACE "\r\n" "\n" SRMNPC_VM_TEXT "${SRMNPC_VM_TEXT}")
    if (SRMNPC_VM_TEXT MATCHES "ShowRaceMenuNPC 1\\.7 patch")
        continue()
    endif ()
    if (SRMNPC_VM_FILE MATCHES "VirtualMachine")
        set(SRMNPC_VM_OLD "return vm ? static_cast<VirtualMachine*>(vm->impl.get()) : nullptr;")
        set(SRMNPC_VM_NEW "return vm ? static_cast<VirtualMachine*>(SrmnpcVMImpl(vm)) : nullptr;")
        set(SRMNPC_VM_AT "			VirtualMachine* VirtualMachine::GetSingleton()")
    else ()
        set(SRMNPC_VM_OLD "impl.get()->SendEvent(a_handle, *a_event, a_args);")
        set(SRMNPC_VM_NEW "SrmnpcVMImpl(this)->SendEvent(a_handle, *a_event, a_args);")
        set(SRMNPC_VM_AT "	SkyrimVM* SkyrimVM::GetSingleton()")
    endif ()
    string(FIND "${SRMNPC_VM_TEXT}" "${SRMNPC_VM_OLD}" SRMNPC_AT3)
    string(FIND "${SRMNPC_VM_TEXT}" "${SRMNPC_VM_AT}" SRMNPC_AT4)
    if (SRMNPC_AT3 EQUAL -1 OR SRMNPC_AT4 EQUAL -1)
        message(FATAL_ERROR "PatchCommonLib: SkyrimVM impl anchor not found in ${SRMNPC_VM_FILE} - CommonLib changed")
    endif ()
    string(REPLACE "${SRMNPC_VM_OLD}" "${SRMNPC_VM_NEW}" SRMNPC_VM_TEXT "${SRMNPC_VM_TEXT}")
    string(REPLACE "${SRMNPC_VM_AT}" "${SRMNPC_VM_GET}${SRMNPC_VM_AT}" SRMNPC_VM_TEXT "${SRMNPC_VM_TEXT}")
    file(WRITE "${SRMNPC_VM_PATH}" "${SRMNPC_VM_TEXT}")
    message(STATUS "PatchCommonLib: ${SRMNPC_VM_FILE} reads SkyrimVM::impl at +0x210 on Skyrim 1.7")
endforeach ()
