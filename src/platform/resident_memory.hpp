#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
#else
#include <unistd.h>
#endif

// OS page attribution, not engine allocator tags. Explicit capture only: scanning
// mappings can be expensive and allocates its own small report buffers.
struct ResidentMemory {
    struct Row {
        std::string name;
        std::uint64_t rss = 0, pss = 0, privateBytes = 0, sharedBytes = 0, swap = 0,
                      virtualBytes = 0;
        std::size_t mappings = 0;
    };
    std::vector<Row> rows;
    Row total;
    std::string error, method;
    bool available = false, hasPss = false;
    void capture() {
        rows.clear();
        total = {};
        error.clear();
        available = false;
        hasPss = false;
        std::map<std::string, Row> grouped;
        auto add = [&](const Row& row) {
            auto& out = grouped[row.name];
            out.name = row.name;
            for (auto* target : {&out, &total}) {
                target->rss += row.rss;
                target->pss += row.pss;
                target->privateBytes += row.privateBytes;
                target->sharedBytes += row.sharedBytes;
                target->swap += row.swap;
                target->virtualBytes += row.virtualBytes;
                target->mappings += row.mappings;
            }
        };
#ifdef _WIN32
        method =
            "Windows resident-page scan: VirtualQuery + QueryWorkingSetEx (non-atomic). Shared means ShareCount > 1; OS grouping, not subsystem ownership.";
        using Query = BOOL(WINAPI*)(HANDLE, PVOID, DWORD);
        const auto query = reinterpret_cast<Query>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32QueryWorkingSetEx"));
        if (!query) {
            error = "K32QueryWorkingSetEx unavailable";
            return;
        }
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        std::uintptr_t address = 0,
                       maximum =
                           reinterpret_cast<std::uintptr_t>(system.lpMaximumApplicationAddress);
        const auto page = std::uintptr_t(system.dwPageSize);
        if (!page) {
            error = "Invalid page size";
            return;
        }
        std::vector<PSAPI_WORKING_SET_EX_INFORMATION> pages(4096);
        while (address < maximum) {
            MEMORY_BASIC_INFORMATION info{};
            if (!VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info))) {
                break;
            }
            const auto start = reinterpret_cast<std::uintptr_t>(info.BaseAddress);
            const auto end = start + info.RegionSize;
            if (end <= address) {
                break;
            }
            if (info.State == MEM_COMMIT) {
                Row row;
                row.name = info.Type == MEM_IMAGE ? "Image mappings"
                           : info.Type == MEM_MAPPED
                               ? "Mapped files/shared mappings"
                               : "Private allocations (heaps, stacks, runtime, driver)";
                row.virtualBytes = info.RegionSize;
                row.mappings = 1;
                for (auto current = start; current < end;) {
                    const auto count =
                        std::min<std::uintptr_t>(pages.size(), (end - current + page - 1) / page);
                    for (std::size_t i = 0; i < count; ++i) {
                        pages[i] = {};
                        pages[i].VirtualAddress = reinterpret_cast<void*>(current + i * page);
                    }
                    if (!query(
                            GetCurrentProcess(), pages.data(), DWORD(count * sizeof(pages[0])))) {
                        error = "Working-set query failed; scan is incomplete";
                        return;
                    }
                    for (std::size_t i = 0; i < count; ++i) {
                        if (pages[i].VirtualAttributes.Valid) {
                            row.rss += page;
                            if (pages[i].VirtualAttributes.ShareCount > 1) {
                                row.sharedBytes += page;
                            } else {
                                row.privateBytes += page;
                            }
                        }
                    }
                    current += count * page;
                }
                add(row);
            }
            address = end;
        }
        available = !grouped.empty();
#else
        method =
            "Linux /proc/self/smaps: RSS per mapped pathname; anonymous mappings grouped. PSS apportions shared pages. Non-atomic OS snapshot.";
        std::ifstream input("/proc/self/smaps");
        if (!input) {
            error = "Cannot read /proc/self/smaps";
            return;
        }
        Row current;
        bool mapping = false;
        std::string line;
        while (std::getline(input, line)) {
            unsigned long long begin = 0, end = 0;
            char permissions[5]{};
            if (std::sscanf(line.c_str(), "%llx-%llx %4s", &begin, &end, permissions) == 3) {
                if (mapping) {
                    add(current);
                }
                current = {};
                mapping = true;
                current.mappings = 1;
                current.virtualBytes = end - begin;
                std::istringstream header(line);
                std::string range, perms, offset, device, inode;
                header >> range >> perms >> offset >> device >> inode;
                std::getline(header, current.name);
                const auto first = current.name.find_first_not_of(" \t");
                current.name = first == current.name.npos ? "[anonymous: allocator/runtime/driver]"
                                                          : current.name.substr(first);
            } else if (mapping) {
                std::istringstream field(line);
                std::string name;
                std::uint64_t kb = 0;
                if (!(field >> name >> kb)) {
                    continue;
                }
                const auto bytes = kb * 1024;
                if (name == "Rss:") {
                    current.rss = bytes;
                } else if (name == "Pss:") {
                    current.pss = bytes;
                    hasPss = true;
                } else if (name == "Private_Clean:" || name == "Private_Dirty:") {
                    current.privateBytes += bytes;
                } else if (name == "Shared_Clean:" || name == "Shared_Dirty:") {
                    current.sharedBytes += bytes;
                } else if (name == "Swap:") {
                    current.swap = bytes;
                }
            }
        }
        if (mapping) {
            add(current);
        }
        if (input.bad()) {
            error = "Incomplete smaps read";
            return;
        }
        available = mapping;
#endif
        for (auto& entry : grouped) {
            rows.push_back(std::move(entry.second));
        }
        std::sort(
            rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.rss > b.rss; });
        if (!available && error.empty()) {
            error = "No resident mappings available";
        }
    }
    std::string text() const {
        std::ostringstream out;
        out << method << "\n";
        if (!error.empty()) {
            out << "ERROR: " << error << "\n";
        }
        out << "All values in bytes. Engine allocation estimates must NOT be added to these OS resident totals.\n";
        out << "RSS=" << total.rss << " PSS=" << total.pss << " private=" << total.privateBytes
            << " shared=" << total.sharedBytes << " swap=" << total.swap << "\n";
        out << "rss\tpss\tprivate\tshared\tswap\tvirtual\tmappings\tname\n";
        for (const auto& r : rows) {
            out << r.rss << '\t' << r.pss << '\t' << r.privateBytes << '\t' << r.sharedBytes << '\t'
                << r.swap << '\t' << r.virtualBytes << '\t' << r.mappings << '\t' << r.name << '\n';
        }
        return out.str();
    }
};
