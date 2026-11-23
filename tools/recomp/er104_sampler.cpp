// ER-104: a small sampling profiler for the recompiled exe (or any x64 process of the same user).
// No install, no admin rights: it opens the process by PID, suspends each thread briefly, reads its
// context, walks the stack with DbgHelp (the exe's PDB gives the names), resumes it, and counts.
//
// Build (x64 Native Tools prompt):  cl /O2 /EHsc /W3 er104_sampler.cpp dbghelp.lib
// Usage: er104_sampler <pid> <seconds> <hz> <out.txt> [window_seconds=5] [thread_name_filter]
//   thread_name_filter: only threads whose description contains it get stack walks (others: CPU time only).
//
// Output (text, one record per line, tab separated):
//   H  <key>=<value> ...                       header
//   T  <tid>  <name>                            thread
//   C  <window>  <tid>  <cpu_ms>  <samples>     CPU time the thread used in that window, samples taken
//   S  <window>  <tid>  <count>  <outer;...;leaf>  folded stack, function names (module!name)
//   O  <total_samples>  <suspended_us_total>    sampler overhead
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <unordered_map>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "winmm.lib")

struct ThreadInfo {
    DWORD tid = 0;
    HANDLE h = nullptr;
    std::string name;
    bool walk = false;
    ULONGLONG lastCpu100ns = 0;
    bool gone = false;
};

static ULONGLONG threadCpu(HANDLE h) {
    FILETIME c, e, k, u;
    if (!GetThreadTimes(h, &c, &e, &k, &u)) return 0;
    ULARGE_INTEGER kk, uu;
    kk.LowPart = k.dwLowDateTime; kk.HighPart = k.dwHighDateTime;
    uu.LowPart = u.dwLowDateTime; uu.HighPart = u.dwHighDateTime;
    return kk.QuadPart + uu.QuadPart;
}

static std::string threadName(HANDLE h) {
    using Fn = HRESULT(WINAPI *)(HANDLE, PWSTR *);
    static Fn fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription"));
    if (!fn) return "";
    PWSTR w = nullptr;
    if (FAILED(fn(h, &w)) || !w) return "";
    char buf[256] = {};
    WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, sizeof(buf) - 1, nullptr, nullptr);
    LocalFree(w);
    return buf;
}

int main(int argc, char **argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: er104_sampler <pid> <seconds> <hz> <out.txt> [window_s=5] [thread_filter]\n");
        return 1;
    }
    const DWORD pid = static_cast<DWORD>(std::strtoul(argv[1], nullptr, 10));
    const double seconds = std::atof(argv[2]);
    const double hz = std::atof(argv[3]);
    const char *outPath = argv[4];
    const double windowS = argc > 5 ? std::atof(argv[5]) : 5.0;
    const std::string filter = argc > 6 ? argv[6] : "";

    HANDLE proc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!proc) { std::fprintf(stderr, "OpenProcess failed %lu\n", GetLastError()); return 2; }

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
    if (!SymInitialize(proc, nullptr, FALSE)) { std::fprintf(stderr, "SymInitialize failed %lu\n", GetLastError()); return 3; }
    if (!SymRefreshModuleList(proc)) std::fprintf(stderr, "SymRefreshModuleList: %lu (continuing)\n", GetLastError());

    timeBeginPeriod(1);
    LARGE_INTEGER freq, t0;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    auto nowS = [&]() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart - t0.QuadPart) / double(freq.QuadPart); };

    std::map<DWORD, ThreadInfo> threads;
    auto refresh = [&]() {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        THREADENTRY32 te{}; te.dwSize = sizeof(te);
        for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
            if (te.th32OwnerProcessID != pid || threads.count(te.th32ThreadID)) continue;
            HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
            if (!h) continue;
            ThreadInfo ti; ti.tid = te.th32ThreadID; ti.h = h; ti.name = threadName(h);
            ti.walk = filter.empty() || ti.name.find(filter) != std::string::npos;
            ti.lastCpu100ns = threadCpu(h);
            threads[ti.tid] = ti;
        }
        CloseHandle(snap);
        for (auto &kv : threads) {  // names can be set after the thread starts
            if (kv.second.name.empty()) {
                kv.second.name = threadName(kv.second.h);
                kv.second.walk = filter.empty() || kv.second.name.find(filter) != std::string::npos;
            }
        }
    };

    using Stack = std::vector<DWORD64>;
    struct StackHash { size_t operator()(const Stack &s) const { size_t h = 1469598103934665603ull; for (auto a : s) { h ^= a; h *= 1099511628211ull; } return h; } };
    std::map<std::pair<int, DWORD>, std::unordered_map<Stack, uint32_t, StackHash>> folded;
    std::map<std::pair<int, DWORD>, std::pair<double, uint32_t>> cpu;  // cpu ms, samples
    uint64_t totalSamples = 0;
    double suspendedUs = 0;

    refresh();
    const double period = 1.0 / hz;
    double next = 0, nextRefresh = 0.5;
    int window = 0;
    double windowEnd = windowS;
    auto closeWindow = [&](int w) {
        for (auto &kv : threads) {
            if (kv.second.gone) continue;
            ULONGLONG c = threadCpu(kv.second.h);
            cpu[{w, kv.first}].first += double(c - kv.second.lastCpu100ns) / 10000.0;
            kv.second.lastCpu100ns = c;
        }
    };

    while (true) {
        double t = nowS();
        if (t >= seconds) break;
        DWORD code = 0;
        if (GetExitCodeProcess(proc, &code) && code != STILL_ACTIVE) break;
        if (t >= windowEnd) { closeWindow(window); ++window; windowEnd += windowS; }
        if (t >= nextRefresh) { refresh(); nextRefresh = t + 0.5; }
        if (t < next) {
            double wait = next - t;
            if (wait > 0.0015) Sleep(DWORD((wait - 0.001) * 1000));
            continue;
        }
        next += period;
        if (next < t) next = t + period;  // fell behind: do not burst

        for (auto &kv : threads) {
            ThreadInfo &ti = kv.second;
            if (ti.gone || !ti.walk) continue;
            LARGE_INTEGER a, b; QueryPerformanceCounter(&a);
            if (SuspendThread(ti.h) == DWORD(-1)) { ti.gone = true; continue; }
            CONTEXT ctx{}; ctx.ContextFlags = CONTEXT_FULL;
            Stack st;
            if (GetThreadContext(ti.h, &ctx)) {
                STACKFRAME64 f{};
                f.AddrPC.Offset = ctx.Rip; f.AddrPC.Mode = AddrModeFlat;
                f.AddrFrame.Offset = ctx.Rbp; f.AddrFrame.Mode = AddrModeFlat;
                f.AddrStack.Offset = ctx.Rsp; f.AddrStack.Mode = AddrModeFlat;
                for (int i = 0; i < 128; ++i) {
                    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, ti.h, &f, &ctx, nullptr,
                                     SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
                    if (f.AddrPC.Offset == 0) break;
                    // return addresses point after the call: step back one byte to land inside the caller
                    st.push_back(i == 0 ? f.AddrPC.Offset : f.AddrPC.Offset - 1);
                }
            }
            ResumeThread(ti.h);
            QueryPerformanceCounter(&b);
            suspendedUs += double(b.QuadPart - a.QuadPart) * 1e6 / double(freq.QuadPart);
            if (!st.empty()) folded[{window, ti.tid}][st]++;
            cpu[{window, ti.tid}].second++;
            ++totalSamples;
        }
    }
    closeWindow(window);
    SymRefreshModuleList(proc);  // modules loaded after the start

    // resolve every address once
    std::unordered_map<DWORD64, std::string> names;
    auto resolve = [&](DWORD64 addr) -> const std::string & {
        auto it = names.find(addr);
        if (it != names.end()) return it->second;
        char buf[sizeof(SYMBOL_INFO) + 512] = {};
        auto *sym = reinterpret_cast<SYMBOL_INFO *>(buf);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO); sym->MaxNameLen = 511;
        DWORD64 disp = 0;
        IMAGEHLP_MODULE64 mod{}; mod.SizeOfStruct = sizeof(mod);
        std::string modName = SymGetModuleInfo64(proc, addr, &mod) ? mod.ModuleName : "?";
        std::string s;
        if (SymFromAddr(proc, addr, &disp, sym)) s = modName + "!" + sym->Name;
        else { char tmp[64]; std::snprintf(tmp, sizeof(tmp), "!0x%llx", (unsigned long long)(addr - mod.BaseOfImage)); s = modName + tmp; }
        for (auto &ch : s) if (ch == ';' || ch == '\t' || ch == '\n') ch = '_';
        return names.emplace(addr, s).first->second;
    };

    FILE *out = std::fopen(outPath, "wb");
    if (!out) { std::fprintf(stderr, "cannot write %s\n", outPath); return 4; }
    std::fprintf(out, "H\tpid=%lu\tseconds=%.3f\thz=%.1f\twindow_s=%.1f\tfilter=%s\telapsed=%.3f\n", pid, seconds, hz, windowS, filter.c_str(), nowS());
    for (auto &kv : threads) std::fprintf(out, "T\t%lu\t%s\n", kv.first, kv.second.name.c_str());
    for (auto &kv : cpu) std::fprintf(out, "C\t%d\t%lu\t%.1f\t%u\n", kv.first.first, kv.first.second, kv.second.first, kv.second.second);
    for (auto &kv : folded) {
        std::map<std::string, uint32_t> byName;  // merge stacks that differ only in the return address inside a function
        for (auto &sv : kv.second) {
            std::string line;
            for (size_t i = sv.first.size(); i-- > 0;) { if (!line.empty()) line += ';'; line += resolve(sv.first[i]); }
            byName[line] += sv.second;
        }
        for (auto &bn : byName) std::fprintf(out, "S\t%d\t%lu\t%u\t%s\n", kv.first.first, kv.first.second, bn.second, bn.first.c_str());
    }
    std::fprintf(out, "O\t%llu\t%.0f\n", (unsigned long long)totalSamples, suspendedUs);
    std::fclose(out);
    std::fprintf(stderr, "samples=%llu suspended_ms=%.1f windows=%d -> %s\n", (unsigned long long)totalSamples, suspendedUs / 1000.0, window + 1, outPath);
    SymCleanup(proc);
    timeEndPeriod(1);
    return 0;
}
