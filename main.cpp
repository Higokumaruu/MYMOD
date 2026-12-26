#include <mod/amlmod.h>
#include <android/log.h>
#include <jni.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <mutex>
#include <pthread.h>
#include <signal.h>
#include <string>
#include <strings.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <type_traits>
#include <unistd.h>
#include <ucontext.h>
#include <vector>

MYMOD(net.higokumaruu.dffunlock, DFF Unlock, 0.9, Higokumaruu)
NEEDGAME(com.rockstargames.gtasa)

// =======================================================
// 1. STATUS SLOT VTABLE AML 1.4 & KONFIGURASI
// =======================================================
static bool gBisaShowToast = false;
static bool gBisaGetJNIEnv = false;
static bool gBisaDoVibro = false;
static bool gBisaPushUI = false;
static bool gBisaDisplaySize = false;
static bool gBisaCurrentActivity = false;
static bool gBisaDisplayDPI = false;
static bool gBisaForeground = false;

struct PengaturanDffUnlock
{
    bool aktif = true;
    bool selaluTampil = false;
    float jarakDeteksi = 6.5f;

    int lebarDp = 86;
    int tinggiDp = 40;
    int transparansi = 88;
    int posX = -1;
    int posY = -1;

    // [Export]
    int sumberClump = 0;      // 0=auto (prefer template modelInfo+0x40), 1=instance ent+0x20, 2=keduanya
    bool binMeshTriList = true;
    bool stripJunkExt = true;
    bool stampRwVersion = true;
    bool simpanRaw = false;
    bool injectNodeName = false;

    // [Diag] v0.8
    bool preFlightDump = true;
    bool skipForAllAtomics = true;
    bool dryRunStream = false;
    int streamBackend = 0;    // 0=rwSTREAMCUSTOM (mmap), 1=rwSTREAMFILENAME (native), 2=_rwStreamInitialize (stack 512B)
    bool breadcrumbFsync = true;
    int maxWriteCalls = 200000;
    int maxSkipCalls = 50000;
    bool dumpOpcodes = true;
    bool dumpAllAtomics = true;
    bool dumpOnly = false;
    bool dumpCrashDetail = true;
    bool dumpNativeDetail = true;
    bool dumpStreamStruct = true;
    bool dumpAutoTargetOp = true;
    bool dumpV9 = true;
};

static PengaturanDffUnlock gCfg;

static std::string gPathConfigDir;
static std::string gPathIni;
static std::string gPathLog;
static std::string gPathRecon;
static std::string gWritableUnprotectedDir;
static std::string gPathOutDir;

// Path statis fixed-buffer untuk breadcrumb & fault handler zero-malloc
static char gPathLogCStr[512] = {};
static char gPathReconCStr[512] = {};

// =======================================================
// 2. STATE RUNTIME, JNI OVERLAY & SINKRONISASI
// =======================================================
static std::atomic<int> gTargetMode(0);
static std::atomic<int> gTargetKind(0);
static std::atomic<bool> gMintaExport(false);
static std::atomic<bool> gMintaVibro(false);
static std::atomic<bool> gTombolDibuat(false);
static std::atomic<bool> gTaskSedangJalan(false);
static std::atomic<int> gLayarW(2400);
static std::atomic<int> gLayarH(1080);
static std::atomic<std::int64_t> gLastTouchHitMs(0);

struct PesanToast
{
    std::string teks;
    bool panjang = false;
};

static std::mutex gToastMutex;
static std::deque<PesanToast> gAntreanToast;
static std::atomic<bool> gAdaToastMenunggu(false);
static constexpr std::size_t kMaxAntreanToast = 6;

static int gUiModeApplied = -1;
static int gExportCounter = 0;
static bool gSudahLogTungguActivity = false;
static bool gSudahLogTungguToken = false;
static bool gGameLoopPernahJalan = false;
static bool gSudahInitSimbol = false;
static double gWaktuCobaBuat = -10.0;
static double gWaktuPollTerakhir = -10.0;
static double gWaktuScanTargetTerakhir = -10.0;
static double gWaktuExportTerakhir = -10.0;

static bool gPakaiWindowManager = false;
static jobject gActivityRef = nullptr;
static jobject gAppCtxRef = nullptr;
static jobject gWmRef = nullptr;
static jobject gContainerRef = nullptr;
static jobject gBtnRef = nullptr;
static jobject gBtnWmParamsRef = nullptr;

static jmethodID gMidIsChecked = nullptr;
static jmethodID gMidSetChecked = nullptr;
static jmethodID gMidIsPressed = nullptr;
static jmethodID gMidSetText = nullptr;
static jmethodID gMidSetTextOn = nullptr;
static jmethodID gMidSetTextOff = nullptr;
static jmethodID gMidSetAlpha = nullptr;
static jmethodID gMidSetBackground = nullptr;
static jmethodID gMidSetClickable = nullptr;
static jmethodID gMidSetLongClickable = nullptr;
static jmethodID gMidSetVisibility = nullptr;
static jmethodID gMidWmUpdateLayout = nullptr;
static jmethodID gMidWmRemoveView = nullptr;
static jfieldID gFidLpFlags = nullptr;

static jint gFlagNotTouchable = 0x00000010;
static int gSudutPxRuntime = 32;
static int gTebalPxRuntime = 5;
static float gAlphaSiap = 0.88f;
static bool gBtnWasPressed = false;
static bool gBtnFiredWhileHeld = false;
static int gPrevKotak[4] = { -1, -1, -1, -1 };

struct KotakTombol
{
    std::atomic<float> x1{0.0f}, y1{0.0f}, x2{0.0f}, y2{0.0f};
    std::atomic<float> pad{16.0f};
    std::atomic<bool> siap{false};
};
static KotakTombol gKotakUnlock;
static bool gTouchWasDown[5] = {};
static double gWaktuTouchTerakhir = -100.0;

struct LepasTaskGuard
{
    ~LepasTaskGuard() { gTaskSedangJalan.store(false); }
};

// =======================================================
// 3. TIPE & SIMBOL LIBGTASA.SO
// =======================================================
struct CVector { float x, y, z; };
struct DffVec2 { float x, y; };

enum RwStreamType : std::int32_t
{
    rwNASTREAM = 0,
    rwSTREAMFILE = 1,
    rwSTREAMFILENAME = 2,
    rwSTREAMMEMORY = 3,
    rwSTREAMCUSTOM = 4
};

enum RwStreamAccessType : std::int32_t
{
    rwNASTREAMACCESS = 0,
    rwSTREAMREAD = 1,
    rwSTREAMWRITE = 2,
    rwSTREAMAPPEND = 3
};

struct RwStreamCustom
{
    std::int32_t (*sfnclose)(void* data);
    std::uint32_t (*sfnread)(void* data, void* buffer, std::uint32_t length);
    std::int32_t (*sfnwrite)(void* data, const void* buffer, std::uint32_t length);
    std::int32_t (*sfnskip)(void* data, std::uint32_t offset);
    void* data;
};

using FnGameProcess = void (*)();
using FnFindPlayerPed = void* (*)(int);
using FnFindPlayerVehicle = void* (*)(int, bool);
using FnFindPlayerCoors = CVector (*)(int);
using FnFindObjectsInRange = void (*)(const CVector*, float, bool, short*, short, void**, bool, bool, bool, bool, bool);
using FnGetBoundCentre = void (*)(void*, CVector*);
using FnGetColModel = void* (*)(void*);
using FnTouchIsDown = bool (*)(int);
using FnTouchGetPos = DffVec2 (*)(int);

using FnRwStreamOpen = void* (*)(RwStreamType, RwStreamAccessType, const void*);
using FnRwStreamClose = std::int32_t (*)(void*, void*);
using FnRwStreamInit = void* (*)(void*, std::int32_t, RwStreamType, RwStreamAccessType, const void*);
using FnRwStreamWrite = void* (*)(void*, const void*, std::uint32_t);
using FnRpClumpStreamWrite = void* (*)(void*, void*);
using FnRpAtomicCB = void* (*)(void*, void*);
using FnRpClumpForAllAtomics = void* (*)(void*, FnRpAtomicCB, void*);
using FnGetFrameNodeName = const char* (*)(void*);
using FnRpAnimFrameGetName = const char* (*)(void*);
using FnGetPipelineID = std::uint32_t (*)(void*);

static FnGameProcess Orig_CGameProcess = nullptr;
static FnFindPlayerPed gFnFindPlayerPed = nullptr;
static FnFindPlayerVehicle gFnFindPlayerVehicle = nullptr;
static FnFindPlayerCoors gFnFindPlayerCoors = nullptr;
static FnFindObjectsInRange gFnFindObjectsInRange = nullptr;
static FnGetBoundCentre gFnGetBoundCentre = nullptr;
static FnGetColModel gFnGetColModel = nullptr;
static FnTouchIsDown gFnTouchIsDown = nullptr;
static FnTouchGetPos gFnTouchGetPos = nullptr;

static FnRwStreamOpen gFnRwStreamOpen = nullptr;
static FnRwStreamClose gFnRwStreamClose = nullptr;
static FnRwStreamInit gFnRwStreamInit = nullptr;
static FnRwStreamWrite gFnRwStreamWrite = nullptr;
static FnRpClumpStreamWrite gFnRpClumpStreamWrite = nullptr;
static FnRpClumpForAllAtomics gFnRpClumpForAllAtomics = nullptr;
static FnGetFrameNodeName gFnGetFrameNodeName = nullptr;
static FnRpAnimFrameGetName gFnRpAnimFrameGetName = nullptr;
static FnGetPipelineID gFnGetPipelineID = nullptr;

static const char* gSymHitRwStreamClose = "none";
static const char* gSymHitRwStreamWrite = "none";

static std::uintptr_t gZtvAutomobile = 0;
static std::uintptr_t gZtvVehicle = 0;
static std::uintptr_t gZtvBike = 0;
static std::uintptr_t gZtvBmx = 0;
static std::uintptr_t gZtvBoat = 0;
static std::uintptr_t gZtvHeli = 0;
static std::uintptr_t gZtvPlane = 0;
static std::uintptr_t gZtvTrain = 0;
static std::uintptr_t gZtvMonster = 0;
static std::uintptr_t gZtvTrailer = 0;
static std::uintptr_t gZtvQuad = 0;

static std::atomic<std::uintptr_t> gLibGtasaBase{0};
static std::uintptr_t gPtrStreamingInfoBase = 0;
static std::string gStreamingInfoSrc = "none";
static std::uintptr_t gPtrModelInfoPtrs = 0;
static std::string gModelInfoSrc = "none";
static std::uintptr_t gPtrStreamingFiles = 0;

enum VehKind : int
{
    VK_NONE = 0,
    VK_AUTO = 1,
    VK_BIKE = 2,
    VK_BMX = 3,
    VK_MONSTER = 4,
    VK_TRAILER = 5,
    VK_QUAD = 6,
    VK_BOAT = 7,
    VK_HELI = 8,
    VK_PLANE = 9,
    VK_TRAIN = 10
};

// =======================================================
// 4. BANTUAN ZERO-MALLOC (ASYNC-SIGNAL-SAFE), MEMORI AMAN & LOG
// =======================================================
static double waktuSekarangDetik()
{
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

static std::int64_t waktuSekarangMs()
{
    return static_cast<std::int64_t>(std::llround(waktuSekarangDetik() * 1000.0));
}

static inline std::uintptr_t stripTbiPtr(std::uintptr_t p)
{
    return p & 0x00FFFFFFFFFFFFFFULL;
}

static int batasiInt(int v, int lo, int hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static float batasiFloat(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static void salinCStrAman(char* dst, std::size_t dstSize, const char* src)
{
    if (dst == nullptr || dstSize == 0) return;
    if (src == nullptr) { dst[0] = '\0'; return; }
    std::size_t i = 0;
    while (i + 1 < dstSize && src[i] != '\0')
    {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

// Buffer formatter murni stack (tanpa malloc, tanpa snprintf, tanpa locale/float)
struct StackBuf
{
    char* buf;
    std::size_t cap;
    std::size_t len;

    StackBuf(char* b, std::size_t c) : buf(b), cap(c), len(0)
    {
        if (cap > 0) buf[0] = '\0';
    }

    void addChar(char c)
    {
        if (len + 1 < cap)
        {
            buf[len++] = c;
            buf[len] = '\0';
        }
    }

    void addStr(const char* s)
    {
        if (s == nullptr) { addStr("(null)"); return; }
        while (*s != '\0' && len + 1 < cap)
            buf[len++] = *s++;
        if (cap > 0) buf[len] = '\0';
    }

    void addBytesHex(const unsigned char* data, std::size_t count, bool pakaiSpasi)
    {
        static const char kHex[] = "0123456789ABCDEF";
        for (std::size_t i = 0; i < count; ++i)
        {
            if (pakaiSpasi && i > 0) addChar(' ');
            unsigned char b = data[i];
            addChar(kHex[(b >> 4) & 0xFu]);
            addChar(kHex[b & 0xFu]);
        }
    }

    void addHexByte(unsigned char b)
    {
        static const char kHex[] = "0123456789ABCDEF";
        addChar(kHex[(b >> 4) & 0xFu]);
        addChar(kHex[b & 0xFu]);
    }

    void addHex64(std::uint64_t v, bool prefix0x = true)
    {
        static const char kHex[] = "0123456789ABCDEF";
        if (prefix0x) { addChar('0'); addChar('x'); }
        if (v == 0) { addChar('0'); return; }
        char tmp[16];
        int n = 0;
        while (v != 0 && n < 16)
        {
            tmp[n++] = kHex[v & 0xFu];
            v >>= 4;
        }
        while (n > 0) addChar(tmp[--n]);
    }

    void addU64(std::uint64_t v)
    {
        if (v == 0) { addChar('0'); return; }
        char tmp[24];
        int n = 0;
        while (v != 0 && n < 24)
        {
            tmp[n++] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        }
        while (n > 0) addChar(tmp[--n]);
    }

    void addU64Pad2(std::uint64_t v)
    {
        addChar(static_cast<char>('0' + ((v / 10u) % 10u)));
        addChar(static_cast<char>('0' + (v % 10u)));
    }

    void addI64(std::int64_t v)
    {
        if (v < 0)
        {
            addChar('-');
            std::uint64_t uv = static_cast<std::uint64_t>(-(v + 1)) + 1u;
            addU64(uv);
        }
        else
        {
            addU64(static_cast<std::uint64_t>(v));
        }
    }

    void addTimestampPrefix()
    {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        std::uint64_t sec = (ts.tv_sec >= 0) ? static_cast<std::uint64_t>(ts.tv_sec) : 0u;
        std::uint64_t cs = (ts.tv_nsec >= 0) ? (static_cast<std::uint64_t>(ts.tv_nsec) / 10000000u) : 0u;
        if (cs > 99u) cs = 99u;
        addChar('[');
        addU64(sec);
        addChar('.');
        addU64Pad2(cs);
        addStr("s] ");
    }
};

static bool tulisAllFd(int fd, const char* data, std::size_t len)
{
    std::size_t off = 0;
    while (off < len)
    {
        ssize_t w = write(fd, data + off, len - off);
        if (w < 0)
        {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        off += static_cast<std::size_t>(w);
    }
    return true;
}

static void tulisRawKePath(const char* path, const char* data, std::size_t len, bool timpaBaru, bool doFsync)
{
    if (path == nullptr || path[0] == '\0') return;
    int flags = O_WRONLY | O_CREAT | (timpaBaru ? O_TRUNC : O_APPEND);
    int fd = open(path, flags, 0664);
    if (fd < 0) return;
    if (len > 0 && data != nullptr)
        (void)tulisAllFd(fd, data, len);
    if (doFsync)
        (void)fsync(fd);
    close(fd);
}

static void tulisLogRawLine(const char* pesan, bool timpaBaru = false, bool forceFsync = true)
{
    if (gPathLogCStr[0] == '\0' || pesan == nullptr) return;
    char line[512];
    StackBuf sb(line, sizeof(line));
    sb.addTimestampPrefix();
    sb.addStr(pesan);
    sb.addChar('\n');
    tulisRawKePath(gPathLogCStr, sb.buf, sb.len, timpaBaru, forceFsync && gCfg.breadcrumbFsync);
}

static void tulisReconRawLine(const char* pesan, bool timpaBaru = false, bool forceFsync = true)
{
    if (gPathReconCStr[0] == '\0' || pesan == nullptr) return;
    char line[512];
    StackBuf sb(line, sizeof(line));
    sb.addStr(pesan);
    sb.addChar('\n');
    tulisRawKePath(gPathReconCStr, sb.buf, sb.len, timpaBaru, forceFsync && gCfg.breadcrumbFsync);
}

// Kompatibilitas pemanggilan log normal
static void tulisLog(const char* pesan, bool timpaBaru = false)
{
    tulisLogRawLine(pesan, timpaBaru, false);
}

static void tulisRecon(const char* pesan, bool timpaBaru = false)
{
    tulisReconRawLine(pesan, timpaBaru, false);
}

static std::string rapikanTeks(const std::string& teks)
{
    std::size_t a = teks.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    std::size_t b = teks.find_last_not_of(" \t\r\n");
    return teks.substr(a, b - a + 1);
}

static std::string bersihkanNamaFile(const std::string& raw, std::uint16_t modelId)
{
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size() && out.size() < 32; ++i)
    {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (std::isalnum(c) || c == '_' || c == '-')
            out.push_back(static_cast<char>(c));
    }
    if (out.empty())
    {
        char tmp[32];
        std::snprintf(tmp, sizeof(tmp), "veh_%u", static_cast<unsigned>(modelId));
        out = tmp;
    }
    return out;
}

static bool fileSudahAda(const std::string& path)
{
    struct stat st{};
    return (stat(path.c_str(), &st) == 0);
}

static std::string buatPathUnik(const std::string& dir, const std::string& base, const std::string& ext)
{
    std::string p = dir + base + ext;
    if (!fileSudahAda(p)) return p;
    for (int i = 2; i <= 999; ++i)
    {
        char suf[24];
        std::snprintf(suf, sizeof(suf), "_%d", i);
        p = dir + base + suf + ext;
        if (!fileSudahAda(p)) return p;
    }
    return dir + base + "_last" + ext;
}

static bool bacaMemAman(std::uintptr_t addr, void* outBuf, std::size_t len)
{
    if (addr == 0 || outBuf == nullptr || len == 0) return false;
    std::uintptr_t clean = stripTbiPtr(addr);
    if (clean <= 0x10000ULL) return false;
    int pfd[2] = { -1, -1 };
    if (pipe(pfd) != 0) return false;
    ssize_t w = write(pfd[1], reinterpret_cast<const void*>(clean), len);
    bool ok = false;
    if (w == static_cast<ssize_t>(len))
    {
        ssize_t r = read(pfd[0], outBuf, len);
        ok = (r == static_cast<ssize_t>(len));
    }
    close(pfd[0]);
    close(pfd[1]);
    return ok;
}

static bool bacaCStrAman(std::uintptr_t addr, std::string* out, std::size_t maxLen = 64)
{
    if (out == nullptr) return false;
    out->clear();
    std::uintptr_t clean = stripTbiPtr(addr);
    if (clean <= 0x10000ULL) return false;
    char buf[128] = {};
    if (maxLen >= sizeof(buf)) maxLen = sizeof(buf) - 1;
    std::size_t pos = 0;
    while (pos < maxLen)
    {
        std::size_t step = (maxLen - pos < 16) ? (maxLen - pos) : 16;
        if (!bacaMemAman(clean + pos, buf + pos, step))
        {
            for (std::size_t k = 0; k < step && pos + k < maxLen; ++k)
            {
                unsigned char ch = 0;
                if (!bacaMemAman(clean + pos + k, &ch, 1)) return (pos + k > 0);
                buf[pos + k] = static_cast<char>(ch);
                if (ch == 0)
                {
                    out->assign(buf, pos + k);
                    return true;
                }
            }
            return (pos > 0);
        }
        for (std::size_t k = 0; k < step; ++k)
        {
            if (buf[pos + k] == '\0')
            {
                out->assign(buf, pos + k);
                return true;
            }
        }
        pos += step;
    }
    out->assign(buf, maxLen);
    return true;
}

// Hex dump murni zero-malloc + 1x fsync per blok
static void hexDumpZeroMalloc(const char* path, const char* judul, std::uintptr_t addr, std::size_t len)
{
    if (path == nullptr || path[0] == '\0' || judul == nullptr) return;
    if (len > 256) len = 256;
    std::uintptr_t clean = stripTbiPtr(addr);
    unsigned char buf[256] = {};

    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0664);
    if (fd < 0) return;

    char line[256];
    if (clean <= 0x10000ULL || !bacaMemAman(clean, buf, len))
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr(judul);
        sb.addStr(" @ ");
        sb.addHex64(clean);
        sb.addStr(" -> GAGAL BACA\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
        if (gCfg.breadcrumbFsync) (void)fsync(fd);
        close(fd);
        return;
    }

    {
        StackBuf sb(line, sizeof(line));
        sb.addStr(judul);
        sb.addStr(" @ ");
        sb.addHex64(clean);
        sb.addStr(" (");
        sb.addU64(len);
        sb.addStr(" byte):\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    for (std::size_t off = 0; off < len; off += 16)
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("  +");
        sb.addHexByte(static_cast<unsigned char>(off));
        sb.addStr(": ");
        for (std::size_t k = 0; k < 16 && (off + k) < len; ++k)
        {
            sb.addHexByte(buf[off + k]);
            sb.addChar(' ');
        }
        sb.addStr(" |");
        for (std::size_t k = 0; k < 16 && (off + k) < len; ++k)
        {
            unsigned char c = buf[off + k];
            sb.addChar((c >= 32 && c <= 126) ? static_cast<char>(c) : '.');
        }
        sb.addStr("|\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    if (gCfg.breadcrumbFsync) (void)fsync(fd);
    close(fd);
}

static bool tulisFileBiner(const std::string& path, const void* data, std::size_t len, std::string* outErr)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr)
    {
        if (outErr != nullptr) *outErr = std::strerror(errno);
        return false;
    }
    bool ok = true;
    if (len > 0)
        ok = (std::fwrite(data, 1, len, f) == len);
    if (!ok && outErr != nullptr) *outErr = std::strerror(errno);
    if (std::fclose(f) != 0 && ok)
    {
        ok = false;
        if (outErr != nullptr) *outErr = std::strerror(errno);
    }
    return ok;
}

static bool bacaFileBiner(const char* path, std::size_t maxBytes, std::vector<std::uint8_t>* out, std::string* outErr)
{
    if (path == nullptr || out == nullptr) return false;
    out->clear();
    int fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        if (outErr != nullptr) *outErr = std::strerror(errno);
        return false;
    }
    struct stat st{};
    if (fstat(fd, &st) != 0 || st.st_size < 0)
    {
        if (outErr != nullptr) *outErr = std::strerror(errno);
        close(fd);
        return false;
    }
    std::size_t fsz = static_cast<std::size_t>(st.st_size);
    if (fsz > maxBytes)
    {
        if (outErr != nullptr) *outErr = "File raw melebihi batas 32 MB.";
        close(fd);
        return false;
    }
    out->resize(fsz);
    std::size_t off = 0;
    while (off < fsz)
    {
        ssize_t r = read(fd, out->data() + off, fsz - off);
        if (r < 0)
        {
            if (errno == EINTR) continue;
            if (outErr != nullptr) *outErr = std::strerror(errno);
            close(fd);
            out->clear();
            return false;
        }
        if (r == 0) break;
        off += static_cast<std::size_t>(r);
    }
    out->resize(off);
    close(fd);
    return true;
}

static bool cekErrorJNI(JNIEnv* env, const char* tahap)
{
    if (env == nullptr || !env->ExceptionCheck()) return false;
    env->ExceptionDescribe();
    env->ExceptionClear();
    char buf[160];
    std::snprintf(buf, sizeof(buf), "JNI ERROR di tahap: %s", tahap);
    tulisLog(buf);
    return true;
}

static void antreToast(bool panjang, const char* fmt, ...)
{
    if (fmt == nullptr || fmt[0] == '\0') return;
    char buf[256] = {};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (buf[0] == '\0') return;

    {
        std::lock_guard<std::mutex> lock(gToastMutex);
        if (gAntreanToast.size() >= kMaxAntreanToast)
            gAntreanToast.pop_front();
        PesanToast item;
        item.teks = buf;
        item.panjang = panjang;
        gAntreanToast.push_back(item);
    }
    gAdaToastMenunggu.store(true);
}

static void tampilkanToastDiUI(JNIEnv* env, jobject ctx, const char* teks, bool panjang)
{
    if (env == nullptr || ctx == nullptr || teks == nullptr || teks[0] == '\0') return;
    if (env->ExceptionCheck()) env->ExceptionClear();

    jclass clsToast = env->FindClass("android/widget/Toast");
    if (cekErrorJNI(env, "FindClass Toast") || clsToast == nullptr)
    {
        if (clsToast != nullptr) env->DeleteLocalRef(clsToast);
        return;
    }
    jmethodID midMakeText = env->GetStaticMethodID(
        clsToast, "makeText",
        "(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;");
    jmethodID midShow = env->GetMethodID(clsToast, "show", "()V");
    if (cekErrorJNI(env, "GetMethodID Toast") || midMakeText == nullptr || midShow == nullptr)
    {
        env->DeleteLocalRef(clsToast);
        return;
    }
    jstring jTeks = env->NewStringUTF(teks);
    if (cekErrorJNI(env, "NewStringUTF Toast") || jTeks == nullptr)
    {
        if (jTeks != nullptr) env->DeleteLocalRef(jTeks);
        env->DeleteLocalRef(clsToast);
        return;
    }
    jobject toastObj = env->CallStaticObjectMethod(clsToast, midMakeText, ctx, jTeks, panjang ? 1 : 0);
    if (!cekErrorJNI(env, "Toast.makeText") && toastObj != nullptr)
    {
        env->CallVoidMethod(toastObj, midShow);
        cekErrorJNI(env, "Toast.show");
    }
    if (toastObj != nullptr) env->DeleteLocalRef(toastObj);
    env->DeleteLocalRef(jTeks);
    env->DeleteLocalRef(clsToast);
}

static void kurasAntreanToastDiUI(JNIEnv* env, jobject fallbackCtx)
{
    if (env == nullptr || !gAdaToastMenunggu.load()) return;

    std::deque<PesanToast> lokal;
    {
        std::lock_guard<std::mutex> lock(gToastMutex);
        if (gAntreanToast.empty())
        {
            gAdaToastMenunggu.store(false);
            return;
        }
        lokal.swap(gAntreanToast);
        gAdaToastMenunggu.store(false);
    }

    jobject ctx = gAppCtxRef;
    if (ctx == nullptr && aml != nullptr && gBisaCurrentActivity)
        ctx = aml->GetCurrentActivity();
    if (ctx == nullptr)
        ctx = fallbackCtx;
    if (ctx == nullptr)
    {
        tulisLog("TOAST DILEWATI: Context UI NULL.");
        return;
    }
    for (std::size_t i = 0; i < lokal.size(); ++i)
        tampilkanToastDiUI(env, ctx, lokal[i].teks.c_str(), lokal[i].panjang);
}

static void setTeksTombol(JNIEnv* env, jobject btn, const char* teks)
{
    if (env == nullptr || btn == nullptr || teks == nullptr) return;
    jstring jt = env->NewStringUTF(teks);
    if (jt == nullptr) return;
    if (gMidSetTextOff != nullptr) env->CallVoidMethod(btn, gMidSetTextOff, jt);
    if (gMidSetTextOn != nullptr) env->CallVoidMethod(btn, gMidSetTextOn, jt);
    if (gMidSetText != nullptr) env->CallVoidMethod(btn, gMidSetText, jt);
    env->DeleteLocalRef(jt);
    cekErrorJNI(env, "setTeksTombol");
}

static const char* namaJenisKendaraan(int kind)
{
    switch (kind)
    {
        case VK_AUTO: return "Auto";
        case VK_BIKE: return "Bike";
        case VK_BMX: return "BMX";
        case VK_MONSTER: return "Monster";
        case VK_TRAILER: return "Trailer";
        case VK_QUAD: return "Quad";
        case VK_BOAT: return "Boat";
        case VK_HELI: return "Heli";
        case VK_PLANE: return "Plane";
        case VK_TRAIN: return "Train";
        default: return "None";
    }
}

// =======================================================
// 5. BACA / BUAT DffUnlock.ini & FOLDER OUTPUT
// =======================================================
static void buatConfigBawaan(const std::string& pathIni)
{
    FILE* f = std::fopen(pathIni.c_str(), "w");
    if (f == nullptr) return;
    std::fprintf(f, "[Umum]\nAktif=%d\nSelaluTampil=%d\nJarakDeteksi=%.1f\n\n",
                 gCfg.aktif ? 1 : 0, gCfg.selaluTampil ? 1 : 0, gCfg.jarakDeteksi);
    std::fprintf(f, "[Tombol]\nLebarDp=%d\nTinggiDp=%d\nTransparansi=%d\nPosX=%d\nPosY=%d\n\n",
                 gCfg.lebarDp, gCfg.tinggiDp, gCfg.transparansi, gCfg.posX, gCfg.posY);
    std::fprintf(f, "[Export]\nSumberClump=%d\nBinMeshTriList=%d\nStripJunkExt=%d\nStampRwVersion=%d\nSimpanRaw=%d\nInjectNodeName=%d\n\n",
                 gCfg.sumberClump, gCfg.binMeshTriList ? 1 : 0, gCfg.stripJunkExt ? 1 : 0,
                 gCfg.stampRwVersion ? 1 : 0, gCfg.simpanRaw ? 1 : 0, gCfg.injectNodeName ? 1 : 0);
    std::fprintf(f, "[Diag]\nPreFlightDump=%d\nSkipForAllAtomics=%d\nDryRunStream=%d\nStreamBackend=%d\nBreadcrumbFsync=%d\nMaxWriteCalls=%d\nMaxSkipCalls=%d\nDumpOpcodes=%d\nDumpAllAtomics=%d\nDumpOnly=%d\nDumpCrashDetail=%d\nDumpNativeDetail=%d\nDumpStreamStruct=%d\nDumpAutoTargetOp=%d\nDumpV9=%d\n",
                 gCfg.preFlightDump ? 1 : 0, gCfg.skipForAllAtomics ? 1 : 0, gCfg.dryRunStream ? 1 : 0,
                 gCfg.streamBackend, gCfg.breadcrumbFsync ? 1 : 0, gCfg.maxWriteCalls, gCfg.maxSkipCalls,
                 gCfg.dumpOpcodes ? 1 : 0, gCfg.dumpAllAtomics ? 1 : 0, gCfg.dumpOnly ? 1 : 0,
                 gCfg.dumpCrashDetail ? 1 : 0, gCfg.dumpNativeDetail ? 1 : 0,
                 gCfg.dumpStreamStruct ? 1 : 0, gCfg.dumpAutoTargetOp ? 1 : 0,
                 gCfg.dumpV9 ? 1 : 0);
    std::fclose(f);
}

static void terapkanKeyDiag(const std::string& k, const std::string& v)
{
    if (k == "PreFlightDump") gCfg.preFlightDump = (std::atoi(v.c_str()) != 0);
    else if (k == "SkipForAllAtomics") gCfg.skipForAllAtomics = (std::atoi(v.c_str()) != 0);
    else if (k == "DryRunStream") gCfg.dryRunStream = (std::atoi(v.c_str()) != 0);
    else if (k == "StreamBackend") gCfg.streamBackend = batasiInt(std::atoi(v.c_str()), 0, 2);
    else if (k == "BreadcrumbFsync") gCfg.breadcrumbFsync = (std::atoi(v.c_str()) != 0);
    else if (k == "MaxWriteCalls") gCfg.maxWriteCalls = batasiInt(std::atoi(v.c_str()), 1000, 5000000);
    else if (k == "MaxSkipCalls") gCfg.maxSkipCalls = batasiInt(std::atoi(v.c_str()), 1000, 1000000);
    else if (k == "DumpOpcodes") gCfg.dumpOpcodes = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpAllAtomics") gCfg.dumpAllAtomics = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpOnly") gCfg.dumpOnly = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpCrashDetail") gCfg.dumpCrashDetail = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpNativeDetail") gCfg.dumpNativeDetail = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpStreamStruct") gCfg.dumpStreamStruct = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpAutoTargetOp") gCfg.dumpAutoTargetOp = (std::atoi(v.c_str()) != 0);
    else if (k == "DumpV9") gCfg.dumpV9 = (std::atoi(v.c_str()) != 0);
    
}


static void muatConfig(const std::string& pathIni)
{
    FILE* f = std::fopen(pathIni.c_str(), "r");
    if (f == nullptr)
    {
        buatConfigBawaan(pathIni);
        gAlphaSiap = static_cast<float>(gCfg.transparansi) / 100.0f;
        return;
    }
    char buf[256];
    std::string sec;
    while (std::fgets(buf, sizeof(buf), f) != nullptr)
    {
        std::string baris = rapikanTeks(buf);
        if (baris.empty() || baris[0] == ';' || baris[0] == '#') continue;
        if (baris.front() == '[' && baris.back() == ']')
        {
            sec = rapikanTeks(baris.substr(1, baris.size() - 2));
            continue;
        }
        std::size_t eq = baris.find('=');
        if (eq == std::string::npos) continue;
        std::string k = rapikanTeks(baris.substr(0, eq));
        std::string v = rapikanTeks(baris.substr(eq + 1));

        if (sec == "Umum")
        {
            if (k == "Aktif") gCfg.aktif = (std::atoi(v.c_str()) != 0);
            else if (k == "SelaluTampil") gCfg.selaluTampil = (std::atoi(v.c_str()) != 0);
            else if (k == "JarakDeteksi") gCfg.jarakDeteksi = batasiFloat(static_cast<float>(std::atof(v.c_str())), 2.0f, 30.0f);
        }
        else if (sec == "Tombol")
        {
            if (k == "LebarDp") gCfg.lebarDp = batasiInt(std::atoi(v.c_str()), 52, 180);
            else if (k == "TinggiDp") gCfg.tinggiDp = batasiInt(std::atoi(v.c_str()), 28, 96);
            else if (k == "Transparansi") gCfg.transparansi = batasiInt(std::atoi(v.c_str()), 25, 100);
            else if (k == "PosX") gCfg.posX = std::atoi(v.c_str());
            else if (k == "PosY") gCfg.posY = std::atoi(v.c_str());
        }
        else if (sec == "Export")
        {
            if (k == "SumberClump") gCfg.sumberClump = batasiInt(std::atoi(v.c_str()), 0, 2);
            else if (k == "BinMeshTriList") gCfg.binMeshTriList = (std::atoi(v.c_str()) != 0);
            else if (k == "StripJunkExt") gCfg.stripJunkExt = (std::atoi(v.c_str()) != 0);
            else if (k == "StampRwVersion") gCfg.stampRwVersion = (std::atoi(v.c_str()) != 0);
            else if (k == "SimpanRaw") gCfg.simpanRaw = (std::atoi(v.c_str()) != 0);
            else if (k == "InjectNodeName") gCfg.injectNodeName = (std::atoi(v.c_str()) != 0);
            else terapkanKeyDiag(k, v);
        }
        else if (sec == "Diag")
        {
            terapkanKeyDiag(k, v);
        }
    }
    std::fclose(f);
    gAlphaSiap = static_cast<float>(gCfg.transparansi) / 100.0f;
}

static bool tesTulisFile(const std::string& dir, std::string* outErr)
{
    std::string testPath = dir;
    if (testPath.empty()) return false;
    if (testPath.back() != '/') testPath += '/';
    testPath += ".dffunlock_write_test";
    FILE* f = std::fopen(testPath.c_str(), "w");
    if (f == nullptr)
    {
        if (outErr != nullptr) *outErr = std::strerror(errno);
        return false;
    }
    std::fputs("ok", f);
    std::fclose(f);
    unlink(testPath.c_str());
    return true;
}

static void siapkanFolderOutput()
{
    const char* kCands[] = {
        "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files",
        "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files",
        "/sdcard/android_unprotected/data/com.rockstargames.gtasa/files",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files"
    };
    for (int i = 0; i < 4; ++i)
    {
        struct stat st{};
        std::string err;
        if (stat(kCands[i], &st) == 0 && S_ISDIR(st.st_mode) && tesTulisFile(kCands[i], &err))
        {
            gWritableUnprotectedDir = kCands[i];
            if (gWritableUnprotectedDir.back() != '/') gWritableUnprotectedDir += '/';
            break;
        }
    }
    if (gWritableUnprotectedDir.empty())
        gWritableUnprotectedDir = gPathConfigDir;

    std::string subDir = gWritableUnprotectedDir + "dff_unlock/";
    struct stat st{};
    if (stat(subDir.c_str(), &st) != 0)
        mkdir(subDir.c_str(), 0775);

    std::string err;
    if (stat(subDir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && tesTulisFile(subDir, &err))
        gPathOutDir = subDir;
    else
        gPathOutDir = gWritableUnprotectedDir;

    char line[300];
    std::snprintf(line, sizeof(line), "OUTPUT_DIR: %s", gPathOutDir.c_str());
    tulisLog(line);
}

// =======================================================
// 6. PROBE VTABLE AML 1.4
// =======================================================
template <typename TMemFn>
static bool ambilSlotVirtual(TMemFn fn, std::size_t* outSlot)
{
    struct PmfABI { std::uintptr_t ptr; std::ptrdiff_t adj; };
    if (sizeof(TMemFn) != sizeof(PmfABI)) return false;
    PmfABI pmf{};
    std::memcpy(&pmf, &fn, sizeof(pmf));
    if ((pmf.adj & 1) == 0) return false;
    if (outSlot != nullptr) *outSlot = static_cast<std::size_t>(pmf.ptr / sizeof(void*));
    return true;
}

static std::size_t hitungSlotVtableAML()
{
    if (aml == nullptr) return 0;
    std::uintptr_t* vtable = *reinterpret_cast<std::uintptr_t**>(aml);
    if (vtable == nullptr || vtable[0] == 0) return 0;

    Dl_info baseInfo{};
    if (dladdr(reinterpret_cast<void*>(vtable[0]), &baseInfo) == 0 || baseInfo.dli_fbase == nullptr)
        return 0;

    std::uintptr_t baseAddr = reinterpret_cast<std::uintptr_t>(baseInfo.dli_fbase);
    std::uintptr_t vtableAddr = reinterpret_cast<std::uintptr_t>(vtable);
    bool cekBatasAtas = (vtable[0] >= baseAddr && vtable[0] < vtableAddr);

    std::size_t count = 0;
    for (std::size_t i = 0; i < 250; ++i)
    {
        std::uintptr_t fnPtr = vtable[i];
        if (fnPtr < 0x10000u || (fnPtr >> 48) != 0 || (fnPtr & 3u) != 0) break;
        if (cekBatasAtas && (fnPtr < baseAddr || fnPtr >= vtableAddr)) break;
        Dl_info info{};
        if (dladdr(reinterpret_cast<void*>(fnPtr), &info) == 0 || info.dli_fbase != baseInfo.dli_fbase)
            break;
        ++count;
    }
    return count;
}

template <typename TMemFn>
static bool cekSatuSlot(const char* nama, std::size_t totalSlot, TMemFn fn)
{
    std::size_t slot = 0;
    bool ada = ambilSlotVirtual(fn, &slot);
    bool aman = (ada && slot < totalSlot);
    char buf[128];
    std::snprintf(buf, sizeof(buf), "VTABLE %-18s slot=%zu -> %s",
                  nama, slot, aman ? "AMAN" : "TIDAK ADA DI AML 1.4");
    tulisLog(buf);
    return aman;
}

static void cekSemuaSlotAML()
{
    using AmlCls = std::remove_pointer<decltype(aml)>::type;
    std::size_t total = hitungSlotVtableAML();
    char head[100];
    std::snprintf(head, sizeof(head), "Slot vtable libAML.so terdeteksi: %zu", total);
    tulisLog(head);

    gBisaShowToast = cekSatuSlot("ShowToast", total, &AmlCls::ShowToast);
    gBisaGetJNIEnv = cekSatuSlot("GetJNIEnvironment", total, &AmlCls::GetJNIEnvironment);
    gBisaDoVibro = cekSatuSlot("DoVibro(int)", total, static_cast<void (AmlCls::*)(int)>(&AmlCls::DoVibro));
    gBisaPushUI = cekSatuSlot("PushToJavaUIThread", total, &AmlCls::PushToJavaUIThread);
    gBisaDisplaySize = cekSatuSlot("GetDisplaySize", total, &AmlCls::GetDisplaySize);
    gBisaCurrentActivity = cekSatuSlot("GetCurrentActivity", total, &AmlCls::GetCurrentActivity);
    gBisaDisplayDPI = cekSatuSlot("GetDisplayDPI", total, &AmlCls::GetDisplayDPI);
    gBisaForeground = cekSatuSlot("IsAppInForeground", total, &AmlCls::IsAppInForeground);
    tulisLog("TOAST_MODE: JNI android.widget.Toast (UI thread); aml->ShowToast() dinonaktifkan.");
}

// =======================================================
// 7. RESOLUSI SIMBOL, OFFSET RELATIF & TABEL libGTASA.SO
// =======================================================
static std::uintptr_t cariSimbol(void* handle, const char* nama)
{
    if (handle == nullptr || nama == nullptr) return 0;
    std::uintptr_t addr = (aml != nullptr) ? aml->GetSym(handle, nama) : 0;
    if (addr == 0) addr = reinterpret_cast<std::uintptr_t>(dlsym(handle, nama));
    return addr;
}

static void logOffsetSimbolRW(const char* label, const char* queryName, std::uintptr_t addr)
{
    char buf[320];
    StackBuf sb(buf, sizeof(buf));
    sb.addStr("SYM ");
    sb.addStr(label);
    sb.addStr(" q=");
    sb.addStr(queryName);
    sb.addStr(" addr=");
    sb.addHex64(stripTbiPtr(addr));

    if (addr != 0)
    {
        const std::uintptr_t libBase = gLibGtasaBase.load(std::memory_order_acquire);
        std::uintptr_t clean = stripTbiPtr(addr);
        if (libBase != 0 && clean >= libBase)
        {
            sb.addStr(" off=+");
            sb.addHex64(clean - libBase);
        }
        Dl_info di{};
        if (dladdr(reinterpret_cast<void*>(clean), &di) != 0)
        {
            sb.addStr(" dl=");
            sb.addStr((di.dli_sname != nullptr) ? di.dli_sname : "(no_sname)");
            if (di.dli_saddr != nullptr)
            {
                std::uintptr_t saddr = stripTbiPtr(reinterpret_cast<std::uintptr_t>(di.dli_saddr));
                if (libBase != 0 && saddr >= libBase)
                {
                    sb.addStr(" sOff=+");
                    sb.addHex64(saddr - libBase);
                }
            }
        }
    }
    tulisLogRawLine(sb.buf, false, false);
}

static bool cekPasanganModelInfoTable(std::uintptr_t tableAddr)
{
    if (tableAddr == 0) return false;
    std::uintptr_t p400 = 0, p411 = 0;
    if (!bacaMemAman(tableAddr + 400u * sizeof(void*), &p400, sizeof(p400))) return false;
    if (!bacaMemAman(tableAddr + 411u * sizeof(void*), &p411, sizeof(p411))) return false;
    p400 = stripTbiPtr(p400);
    p411 = stripTbiPtr(p411);
    if (p400 <= 0x10000ULL || p411 <= 0x10000ULL || (p400 & 7u) != 0 || (p411 & 7u) != 0)
        return false;
    std::uintptr_t vt400 = 0, vt411 = 0;
    return bacaMemAman(p400, &vt400, sizeof(vt400)) && bacaMemAman(p411, &vt411, sizeof(vt411)) &&
           stripTbiPtr(vt400) > 0x10000ULL && stripTbiPtr(vt411) > 0x10000ULL;
}

static void resolveTabelMesin(void* handle)
{
    gPtrStreamingInfoBase = cariSimbol(handle, "_ZN10CStreaming16ms_aInfoForModelE");
    gStreamingInfoSrc = (gPtrStreamingInfoBase != 0) ? "sym" : "none";

    std::uintptr_t setDelAddr = cariSimbol(handle, "_ZN10CStreaming19SetModelIsDeletableEi");
    if (setDelAddr != 0)
    {
        std::uintptr_t clean = stripTbiPtr(setDelAddr);
        std::uint32_t op[4] = {};
        if (bacaMemAman(clean, op, sizeof(op)) &&
            (op[0] & 0x9F000000u) == 0x90000000u &&
            (op[1] & 0xFFC00000u) == 0xF9400000u)
        {
            std::uint32_t rd = op[0] & 0x1Fu;
            std::uint32_t rn = (op[1] >> 5) & 0x1Fu;
            if (rd == rn && rd != 31u)
            {
                std::int64_t immlo = static_cast<std::int64_t>((op[0] >> 29) & 0x3u);
                std::int64_t immhi = static_cast<std::int64_t>((op[0] >> 5) & 0x7FFFFu);
                std::int64_t imm = (immhi << 2) | immlo;
                if (imm & (1LL << 20)) imm -= (1LL << 21);
                std::uintptr_t page = static_cast<std::uintptr_t>(
                    static_cast<std::int64_t>(clean & ~static_cast<std::uintptr_t>(0xFFFu)) + (imm << 12));
                std::uintptr_t ldrOff = static_cast<std::uintptr_t>((op[1] >> 10) & 0xFFFu) * 8u;
                std::uintptr_t ptrVal = 0;
                if (bacaMemAman(page + ldrOff, &ptrVal, sizeof(ptrVal)))
                {
                    std::uintptr_t cleanPtr = stripTbiPtr(ptrVal);
                    unsigned char r400[20] = {}, r411[20] = {};
                    if (cleanPtr > 0x10000ULL && (cleanPtr & 3u) == 0u &&
                        bacaMemAman(cleanPtr + 400u * 20u, r400, 20) &&
                        bacaMemAman(cleanPtr + 411u * 20u, r411, 20))
                    {
                        std::uint32_t cd400 = 0, cd411 = 0;
                        std::memcpy(&cd400, r400 + 12, 4);
                        std::memcpy(&cd411, r411 + 12, 4);
                        if ((cd400 > 0 && cd400 < 50000u && r400[7] < 16u && r400[16] <= 4u) ||
                            (cd411 > 0 && cd411 < 50000u && r411[7] < 16u && r411[16] <= 4u))
                        {
                            gPtrStreamingInfoBase = cleanPtr;
                            gStreamingInfoSrc = "got";
                        }
                    }
                }
            }
        }
    }

    std::uintptr_t symMi = cariSimbol(handle, "_ZN10CModelInfo16ms_modelInfoPtrsE");
    if (symMi != 0)
    {
        if (cekPasanganModelInfoTable(symMi))
        {
            gPtrModelInfoPtrs = symMi;
            gModelInfoSrc = "sym_direct";
        }
        else
        {
            std::uintptr_t deref = 0;
            if (bacaMemAman(symMi, &deref, sizeof(deref)) && cekPasanganModelInfoTable(deref))
            {
                gPtrModelInfoPtrs = stripTbiPtr(deref);
                gModelInfoSrc = "sym_indirect";
            }
        }
    }

    gPtrStreamingFiles = cariSimbol(handle, "_ZN10CStreaming8ms_filesE");

    char buf[240];
    std::snprintf(buf, sizeof(buf),
                  "TABLES: streamingInfo=0x%llX (%s) | modelInfoPtrs=0x%llX (%s) | ms_files=0x%llX",
                  static_cast<unsigned long long>(gPtrStreamingInfoBase), gStreamingInfoSrc.c_str(),
                  static_cast<unsigned long long>(gPtrModelInfoPtrs), gModelInfoSrc.c_str(),
                  static_cast<unsigned long long>(gPtrStreamingFiles));
    tulisLog(buf);
}

static void muatSimbolDasarDanExport(void* handle)
{
    gFnFindPlayerPed = reinterpret_cast<FnFindPlayerPed>(cariSimbol(handle, "_Z13FindPlayerPedi"));
    gFnFindPlayerVehicle = reinterpret_cast<FnFindPlayerVehicle>(cariSimbol(handle, "_Z17FindPlayerVehicleib"));
    gFnFindPlayerCoors = reinterpret_cast<FnFindPlayerCoors>(cariSimbol(handle, "_Z15FindPlayerCoorsi"));
    gFnFindObjectsInRange = reinterpret_cast<FnFindObjectsInRange>(
        cariSimbol(handle, "_ZN6CWorld18FindObjectsInRangeERK7CVectorfbPssPP7CEntitybbbbb"));
    gFnGetBoundCentre = reinterpret_cast<FnGetBoundCentre>(cariSimbol(handle, "_ZNK7CEntity14GetBoundCentreER7CVector"));
    gFnGetColModel = reinterpret_cast<FnGetColModel>(cariSimbol(handle, "_ZN7CEntity11GetColModelEv"));
    gFnTouchIsDown = reinterpret_cast<FnTouchIsDown>(cariSimbol(handle, "_ZN15CTouchInterface11IsTouchDownEi"));
    gFnTouchGetPos = reinterpret_cast<FnTouchGetPos>(cariSimbol(handle, "_ZN15CTouchInterface16GetTouchPositionEi"));

    gFnRwStreamOpen = reinterpret_cast<FnRwStreamOpen>(
        cariSimbol(handle, "_Z12RwStreamOpen12RwStreamType18RwStreamAccessTypePKv"));

    // Prioritaskan mangling baku ABI (_Z13, panjang "RwStreamClose"=13), fallback ke _Z14 (v0.2)
    std::uintptr_t addrClose = cariSimbol(handle, "_Z13RwStreamCloseP8RwStreamPv");
    if (addrClose != 0)
    {
        gSymHitRwStreamClose = "_Z13RwStreamCloseP8RwStreamPv";
    }
    else
    {
        addrClose = cariSimbol(handle, "_Z14RwStreamCloseP8RwStreamPv");
        gSymHitRwStreamClose = (addrClose != 0) ? "_Z14RwStreamCloseP8RwStreamPv" : "none";
    }
    gFnRwStreamClose = reinterpret_cast<FnRwStreamClose>(addrClose);

    gFnRwStreamInit = reinterpret_cast<FnRwStreamInit>(
        cariSimbol(handle, "_Z19_rwStreamInitializeP8RwStreami12RwStreamType18RwStreamAccessTypePKv"));

    std::uintptr_t addrWrite = cariSimbol(handle, "_Z13RwStreamWriteP8RwStreamPKvj");
    if (addrWrite != 0)
    {
        gSymHitRwStreamWrite = "_Z13RwStreamWriteP8RwStreamPKvj";
    }
    else
    {
        addrWrite = cariSimbol(handle, "_Z13RwStreamWriteP8RwStreamPKvm");
        gSymHitRwStreamWrite = (addrWrite != 0) ? "_Z13RwStreamWriteP8RwStreamPKvm" : "none";
    }
    gFnRwStreamWrite = reinterpret_cast<FnRwStreamWrite>(addrWrite);

    gFnRpClumpStreamWrite = reinterpret_cast<FnRpClumpStreamWrite>(
        cariSimbol(handle, "_Z18RpClumpStreamWriteP7RpClumpP8RwStream"));
    gFnRpClumpForAllAtomics = reinterpret_cast<FnRpClumpForAllAtomics>(
        cariSimbol(handle, "_Z20RpClumpForAllAtomicsP7RpClumpPFP8RpAtomicS2_PvES3_"));
    gFnGetFrameNodeName = reinterpret_cast<FnGetFrameNodeName>(
        cariSimbol(handle, "_Z16GetFrameNodeNameP7RwFrame"));
    gFnRpAnimFrameGetName = reinterpret_cast<FnRpAnimFrameGetName>(
        cariSimbol(handle, "_Z23RpAnimBlendFrameGetNameP7RwFrame"));
    gFnGetPipelineID = reinterpret_cast<FnGetPipelineID>(
        cariSimbol(handle, "_Z13GetPipelineIDP8RpAtomic"));

    gZtvAutomobile = cariSimbol(handle, "_ZTV11CAutomobile");
    gZtvVehicle = cariSimbol(handle, "_ZTV8CVehicle");
    gZtvBike = cariSimbol(handle, "_ZTV5CBike");
    gZtvBmx = cariSimbol(handle, "_ZTV4CBmx");
    gZtvBoat = cariSimbol(handle, "_ZTV5CBoat");
    gZtvHeli = cariSimbol(handle, "_ZTV5CHeli");
    gZtvPlane = cariSimbol(handle, "_ZTV6CPlane");
    gZtvTrain = cariSimbol(handle, "_ZTV6CTrain");
    gZtvMonster = cariSimbol(handle, "_ZTV13CMonsterTruck");
    gZtvTrailer = cariSimbol(handle, "_ZTV8CTrailer");
    gZtvQuad = cariSimbol(handle, "_ZTV9CQuadBike");

    std::uintptr_t probeBase = gZtvAutomobile ? gZtvAutomobile : reinterpret_cast<std::uintptr_t>(gFnRpClumpStreamWrite);
    if (probeBase != 0)
    {
        Dl_info di{};
        if (dladdr(reinterpret_cast<void*>(stripTbiPtr(probeBase)), &di) != 0 && di.dli_fbase != nullptr)
            gLibGtasaBase.store(stripTbiPtr(reinterpret_cast<std::uintptr_t>(di.dli_fbase)), std::memory_order_release);
    }

    char baseLine[128];
    StackBuf bsb(baseLine, sizeof(baseLine));
    bsb.addStr("LIBGTASA_BASE=");
    bsb.addHex64(gLibGtasaBase.load(std::memory_order_acquire));
    tulisLogRawLine(bsb.buf, false, false);

    logOffsetSimbolRW("RpClumpStreamWrite", "_Z18RpClumpStreamWriteP7RpClumpP8RwStream",
                      reinterpret_cast<std::uintptr_t>(gFnRpClumpStreamWrite));
    logOffsetSimbolRW("RwStreamOpen", "_Z12RwStreamOpen12RwStreamType18RwStreamAccessTypePKv",
                      reinterpret_cast<std::uintptr_t>(gFnRwStreamOpen));
    logOffsetSimbolRW("RwStreamClose", gSymHitRwStreamClose,
                      reinterpret_cast<std::uintptr_t>(gFnRwStreamClose));
    logOffsetSimbolRW("_rwStreamInitialize", "_Z19_rwStreamInitializeP8RwStreami12RwStreamType18RwStreamAccessTypePKv",
                      reinterpret_cast<std::uintptr_t>(gFnRwStreamInit));
    logOffsetSimbolRW("RwStreamWrite", gSymHitRwStreamWrite,
                      reinterpret_cast<std::uintptr_t>(gFnRwStreamWrite));
    logOffsetSimbolRW("RpClumpForAllAtomics", "_Z20RpClumpForAllAtomicsP7RpClumpPFP8RpAtomicS2_PvES3_",
                      reinterpret_cast<std::uintptr_t>(gFnRpClumpForAllAtomics));
    logOffsetSimbolRW("GetFrameNodeName", "_Z16GetFrameNodeNameP7RwFrame",
                      reinterpret_cast<std::uintptr_t>(gFnGetFrameNodeName));
    logOffsetSimbolRW("RpAnimBlendFrameGetName", "_Z23RpAnimBlendFrameGetNameP7RwFrame",
                      reinterpret_cast<std::uintptr_t>(gFnRpAnimFrameGetName));
    logOffsetSimbolRW("GetPipelineID", "_Z13GetPipelineIDP8RpAtomic",
                      reinterpret_cast<std::uintptr_t>(gFnGetPipelineID));

    char buf[260];
    std::snprintf(buf, sizeof(buf),
                  "BASE_SYM ped=%d veh=%d coors=%d range=%d bc=%d col=%d touch=%d/%d",
                  gFnFindPlayerPed != nullptr, gFnFindPlayerVehicle != nullptr,
                  gFnFindPlayerCoors != nullptr, gFnFindObjectsInRange != nullptr,
                  gFnGetBoundCentre != nullptr, gFnGetColModel != nullptr,
                  gFnTouchIsDown != nullptr, gFnTouchGetPos != nullptr);
    tulisLog(buf);

    std::snprintf(buf, sizeof(buf),
                  "EXPORT_SYM clumpW=%d stOpen=%d stClose=%d stInit=%d stWrite=%d forAtom=%d nodeName=%d animName=%d pipeId=%d",
                  gFnRpClumpStreamWrite != nullptr, gFnRwStreamOpen != nullptr,
                  gFnRwStreamClose != nullptr, gFnRwStreamInit != nullptr,
                  gFnRwStreamWrite != nullptr, gFnRpClumpForAllAtomics != nullptr,
                  gFnGetFrameNodeName != nullptr, gFnRpAnimFrameGetName != nullptr,
                  gFnGetPipelineID != nullptr);
    tulisLog(buf);

    std::snprintf(buf, sizeof(buf),
                  "DIAG_CFG PreFlight=%d SkipForAll=%d DryRun=%d Backend=%d Fsync=%d MaxW=%d MaxSkip=%d Sumber=%d Raw=%d Inject=%d DumpOp=%d DumpAt=%d DumpOnly=%d Crash=%d Nat=%d Strm=%d AutoOp=%d DumpV9=%d",
                  gCfg.preFlightDump ? 1 : 0, gCfg.skipForAllAtomics ? 1 : 0,
                  gCfg.dryRunStream ? 1 : 0, gCfg.streamBackend,
                  gCfg.breadcrumbFsync ? 1 : 0, gCfg.maxWriteCalls, gCfg.maxSkipCalls,
                  gCfg.sumberClump, gCfg.simpanRaw ? 1 : 0, gCfg.injectNodeName ? 1 : 0,
                  gCfg.dumpOpcodes ? 1 : 0, gCfg.dumpAllAtomics ? 1 : 0, gCfg.dumpOnly ? 1 : 0,
                  gCfg.dumpCrashDetail ? 1 : 0, gCfg.dumpNativeDetail ? 1 : 0,
                  gCfg.dumpStreamStruct ? 1 : 0, gCfg.dumpAutoTargetOp ? 1 : 0,
                  gCfg.dumpV9 ? 1 : 0);
    tulisLogRawLine(buf, false, true);
}

// =======================================================
// 8. DETEKSI TARGET KENDARAAN & RESOLUSI MODELINFO
// =======================================================
static int klasifikasiKendaraan(void* ent)
{
    if (ent == nullptr) return VK_NONE;
    std::uintptr_t vptr = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(ent), &vptr, sizeof(vptr))) return VK_AUTO;
    auto cek = [vptr](std::uintptr_t ztv) -> bool {
        return (ztv != 0 && vptr > ztv && vptr <= ztv + 0x40);
    };
    if (cek(gZtvTrailer)) return VK_TRAILER;
    if (cek(gZtvMonster)) return VK_MONSTER;
    if (cek(gZtvQuad)) return VK_QUAD;
    if (cek(gZtvBmx)) return VK_BMX;
    if (cek(gZtvBike)) return VK_BIKE;
    if (cek(gZtvBoat)) return VK_BOAT;
    if (cek(gZtvHeli)) return VK_HELI;
    if (cek(gZtvPlane)) return VK_PLANE;
    if (cek(gZtvTrain)) return VK_TRAIN;
    if (cek(gZtvAutomobile) || cek(gZtvVehicle)) return VK_AUTO;
    return VK_NONE;
}

static bool apakahKoordValid(const CVector& p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
           std::fabs(p.x) < 12000.0f && std::fabs(p.y) < 12000.0f && std::fabs(p.z) < 6000.0f;
}

static bool bacaPosisiEntityAman(void* ent, CVector* outPos)
{
    if (ent == nullptr || outPos == nullptr) return false;
    std::uintptr_t addr = stripTbiPtr(reinterpret_cast<std::uintptr_t>(ent));

    std::uintptr_t matRaw = 0;
    if (bacaMemAman(addr + 0x18, &matRaw, sizeof(matRaw)))
    {
        std::uintptr_t cleanMat = stripTbiPtr(matRaw);
        if (cleanMat > 0x10000ULL && (cleanMat & 7u) == 0)
        {
            CVector matPos = {};
            if (bacaMemAman(cleanMat + 0x30, &matPos, sizeof(matPos)) && apakahKoordValid(matPos))
            {
                *outPos = matPos;
                return true;
            }
        }
    }
    if (gFnGetBoundCentre != nullptr)
    {
        CVector bc = {};
        gFnGetBoundCentre(ent, &bc);
        if (apakahKoordValid(bc))
        {
            *outPos = bc;
            return true;
        }
    }
    return false;
}

static void* cariTargetKendaraan(int* outMode, int* outKind, float* outDist)
{
    if (outMode != nullptr) *outMode = 0;
    if (outKind != nullptr) *outKind = VK_NONE;
    if (outDist != nullptr) *outDist = -1.0f;
    if (gFnFindPlayerPed == nullptr || gFnFindPlayerPed(0) == nullptr) return nullptr;

    void* inVeh = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
    if (inVeh != nullptr)
    {
        int k = klasifikasiKendaraan(inVeh);
        if (outMode != nullptr) *outMode = 1;
        if (outKind != nullptr) *outKind = (k != VK_NONE) ? k : VK_AUTO;
        if (outDist != nullptr) *outDist = 0.0f;
        return inVeh;
    }

    if (gFnFindPlayerCoors == nullptr || gFnFindObjectsInRange == nullptr) return nullptr;
    CVector cjPos = gFnFindPlayerCoors(0);
    if (!apakahKoordValid(cjPos)) return nullptr;

    void* list[16] = {};
    short jumlah = 0;
    gFnFindObjectsInRange(&cjPos, gCfg.jarakDeteksi, false, &jumlah, 16, list,
                          false, true, false, false, false);
    if (jumlah > 16) jumlah = 16;

    void* best = nullptr;
    int bestKind = VK_NONE;
    float bestDist = 1e30f;
    for (int i = 0; i < static_cast<int>(jumlah); ++i)
    {
        void* cand = list[i];
        if (cand == nullptr) continue;
        int k = klasifikasiKendaraan(cand);
        if (k == VK_NONE) continue;
        CVector vp = {};
        if (!bacaPosisiEntityAman(cand, &vp)) continue;
        float dx = vp.x - cjPos.x, dy = vp.y - cjPos.y, dz = vp.z - cjPos.z;
        float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d < bestDist)
        {
            bestDist = d;
            best = cand;
            bestKind = k;
        }
    }
    if (best != nullptr)
    {
        if (outMode != nullptr) *outMode = 2;
        if (outKind != nullptr) *outKind = bestKind;
        if (outDist != nullptr) *outDist = bestDist;
    }
    return best;
}

struct InfoTargetVeh
{
    std::uintptr_t entAddr = 0;
    std::uintptr_t colAddr = 0;
    std::uint16_t modelId = 0;
    std::uintptr_t modelInfoAddr = 0;
    std::uintptr_t instanceClump = 0;
    std::uintptr_t templateClump = 0;
    std::int16_t txdIndex = -1;
    std::string modelName;
    std::string gameName;
    std::uint8_t imgId = 255;
    std::uint32_t cdPosn = 0;
    std::uint32_t cdSize = 0;
    std::uint8_t streamState = 255;
};

static bool cekClumpValid(std::uintptr_t clumpRaw, std::uintptr_t* outClean,
                          std::uintptr_t* outRootFrame, bool* outHasAtomics,
                          unsigned char* outHdr32, std::uintptr_t* outAtomNext, std::uintptr_t* outAtomPrev,
                          std::uintptr_t* outRootFrameRaw = nullptr)
{
    if (outClean != nullptr) *outClean = 0;
    if (outRootFrame != nullptr) *outRootFrame = 0;
    if (outRootFrameRaw != nullptr) *outRootFrameRaw = 0;
    if (outHasAtomics != nullptr) *outHasAtomics = false;
    if (outAtomNext != nullptr) *outAtomNext = 0;
    if (outAtomPrev != nullptr) *outAtomPrev = 0;
    if (outHdr32 != nullptr) std::memset(outHdr32, 0, 0x20);

    std::uintptr_t clean = stripTbiPtr(clumpRaw);
    if (clean <= 0x10000ULL || (clean & 7u) != 0) return false;

    unsigned char hdr[0x20] = {};
    if (!bacaMemAman(clean, hdr, sizeof(hdr))) return false;
    if (outHdr32 != nullptr) std::memcpy(outHdr32, hdr, 0x20);

    std::uintptr_t parentRaw = 0, atomNext = 0, atomPrev = 0;
    std::memcpy(&parentRaw, hdr + 0x08, sizeof(parentRaw));
    std::memcpy(&atomNext, hdr + 0x10, sizeof(atomNext));
    std::memcpy(&atomPrev, hdr + 0x18, sizeof(atomPrev));
    std::uintptr_t parent = stripTbiPtr(parentRaw);
    atomNext = stripTbiPtr(atomNext);
    atomPrev = stripTbiPtr(atomPrev);

    if (outClean != nullptr) *outClean = clean;
    if (outRootFrame != nullptr) *outRootFrame = parent;
    if (outRootFrameRaw != nullptr) *outRootFrameRaw = parentRaw;
    if (outAtomNext != nullptr) *outAtomNext = atomNext;
    if (outAtomPrev != nullptr) *outAtomPrev = atomPrev;

    if (hdr[0] != 2) return false; // rwTYPE_CLUMP = 2

    bool hasAtom = (atomNext > 0x10000ULL && atomNext != clean + 0x10);
    if (outHasAtomics != nullptr) *outHasAtomics = hasAtom;
    return true;
}

static bool validasiKandidatModelInfo(std::uint16_t id, std::uintptr_t colAddr, std::uintptr_t* outMi,
                                      std::string* outModelName, std::string* outGameName,
                                      std::uintptr_t* outTplClump, std::int16_t* outTxd)
{
    if (gPtrModelInfoPtrs == 0 || id < 400u || id >= 30000u) return false;
    std::uintptr_t rawMi = 0;
    if (!bacaMemAman(gPtrModelInfoPtrs + static_cast<std::uintptr_t>(id) * sizeof(void*), &rawMi, sizeof(rawMi)))
        return false;
    std::uintptr_t mi = stripTbiPtr(rawMi);
    if (mi <= 0x10000ULL || (mi & 7u) != 0) return false;

    unsigned char mb[0x70] = {};
    if (!bacaMemAman(mi, mb, sizeof(mb))) return false;

    std::uintptr_t vt = 0, miCol = 0, miRwRaw = 0;
    std::memcpy(&vt, mb + 0x00, 8);
    std::memcpy(&miCol, mb + 0x30, 8);
    std::memcpy(&miRwRaw, mb + 0x40, 8);
    vt = stripTbiPtr(vt);
    miCol = stripTbiPtr(miCol);
    if (vt <= 0x10000ULL) return false;

    bool colCocok = (colAddr != 0 && miCol == colAddr);
    bool rwValid = cekClumpValid(miRwRaw, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    if (!colCocok && !rwValid) return false;

    std::string mname;
    for (std::size_t i = 0x0C; i < 0x20 && mb[i] != 0; ++i)
    {
        unsigned char c = mb[i];
        if (c >= 32 && c <= 126) mname.push_back(static_cast<char>(c));
        else { mname.clear(); break; }
    }
    std::string gname;
    for (std::size_t i = 0x62; i < 0x6A && mb[i] != 0; ++i)
    {
        unsigned char c = mb[i];
        if (c >= 32 && c <= 126) gname.push_back(static_cast<char>(c));
        else break;
    }
    std::int16_t txdIdx = -1;
    std::memcpy(&txdIdx, mb + 0x24, 2);

    if (outMi != nullptr) *outMi = mi;
    if (outModelName != nullptr) *outModelName = mname;
    if (outGameName != nullptr) *outGameName = gname;
    if (outTplClump != nullptr) *outTplClump = miRwRaw;
    if (outTxd != nullptr) *outTxd = txdIdx;
    return true;
}

static InfoTargetVeh kumpulkanInfoTarget(void* ent)
{
    InfoTargetVeh info;
    if (ent == nullptr) return info;

    info.entAddr = stripTbiPtr(reinterpret_cast<std::uintptr_t>(ent));
    if (gFnGetColModel != nullptr)
        info.colAddr = stripTbiPtr(reinterpret_cast<std::uintptr_t>(gFnGetColModel(ent)));

    std::uintptr_t rwRaw = 0;
    if (bacaMemAman(info.entAddr + 0x20, &rwRaw, sizeof(rwRaw)))
        info.instanceClump = rwRaw; // pertahankan tag TBI asli ARM64 (0xB4...)

    std::uint16_t idDirect = 0;
    bool ketemu = false;
    if (bacaMemAman(info.entAddr + 0x32, &idDirect, sizeof(idDirect)))
    {
        ketemu = validasiKandidatModelInfo(idDirect, info.colAddr, &info.modelInfoAddr,
                                           &info.modelName, &info.gameName, &info.templateClump, &info.txdIndex);
        if (ketemu) info.modelId = idDirect;
    }

    if (!ketemu)
    {
        unsigned char eb[0x60] = {};
        if (bacaMemAman(info.entAddr, eb, sizeof(eb)))
        {
            for (std::size_t off = 0x24; off + 2 <= 0x54; off += 2)
            {
                std::uint16_t cand = 0;
                std::memcpy(&cand, eb + off, 2);
                if (validasiKandidatModelInfo(cand, info.colAddr, &info.modelInfoAddr,
                                              &info.modelName, &info.gameName, &info.templateClump, &info.txdIndex))
                {
                    info.modelId = cand;
                    ketemu = true;
                    break;
                }
            }
        }
    }

    if (ketemu && gPtrStreamingInfoBase != 0)
    {
        unsigned char si[20] = {};
        if (bacaMemAman(gPtrStreamingInfoBase + static_cast<std::uintptr_t>(info.modelId) * 20u, si, 20))
        {
            info.imgId = si[7];
            std::memcpy(&info.cdPosn, si + 8, 4);
            std::memcpy(&info.cdSize, si + 12, 4);
            info.streamState = si[16];
        }
    }
    return info;
}

// =======================================================
// 9. SIGNAL-SAFE & ISOLASI STREAM (v0.8 — TBI-preserving + ucontext crash dump)
// =======================================================
struct MemStreamState
{
    unsigned char* data = nullptr;
    std::size_t cap = 0;
    std::size_t pos = 0;
    bool overflow = false;
    bool hitWriteLimit = false;
    bool hitSkipLimit = false;
    bool hitZeroWriteLimit = false;
    bool hitZeroSkipLimit = false;
    std::uint64_t writeCalls = 0;
    std::uint64_t skipCalls = 0;
    std::uint64_t readCalls = 0;
    std::uint64_t closeCalls = 0;
    std::uint64_t zeroWriteCalls = 0;
    std::uint64_t zeroSkipCalls = 0;
    std::uint32_t lastWriteLen = 0;
    std::uint32_t lastSkipOffset = 0;
    std::size_t lastWriteSnapLen = 0;
    unsigned char lastWriteBytes[16] = {};
};

static MemStreamState gMemSt{};

static void resetMemStreamState(unsigned char* data, std::size_t cap)
{
    gMemSt.data = data;
    gMemSt.cap = cap;
    gMemSt.pos = 0;
    gMemSt.overflow = false;
    gMemSt.hitWriteLimit = false;
    gMemSt.hitSkipLimit = false;
    gMemSt.hitZeroWriteLimit = false;
    gMemSt.hitZeroSkipLimit = false;
    gMemSt.writeCalls = 0;
    gMemSt.skipCalls = 0;
    gMemSt.readCalls = 0;
    gMemSt.closeCalls = 0;
    gMemSt.zeroWriteCalls = 0;
    gMemSt.zeroSkipCalls = 0;
    gMemSt.lastWriteLen = 0;
    gMemSt.lastSkipOffset = 0;
    gMemSt.lastWriteSnapLen = 0;
    std::memset(gMemSt.lastWriteBytes, 0, sizeof(gMemSt.lastWriteBytes));
}

static void logSnapshotMemStream(const char* tag)
{
    char line[384];
    StackBuf sb(line, sizeof(line));
    sb.addStr(tag);
    sb.addStr(" pos=");
    sb.addU64(gMemSt.pos);
    sb.addStr(" wCalls=");
    sb.addU64(gMemSt.writeCalls);
    sb.addStr(" sCalls=");
    sb.addU64(gMemSt.skipCalls);
    sb.addStr(" zW=");
    sb.addU64(gMemSt.zeroWriteCalls);
    sb.addStr(" zS=");
    sb.addU64(gMemSt.zeroSkipCalls);
    sb.addStr(" rCalls=");
    sb.addU64(gMemSt.readCalls);
    sb.addStr(" cCalls=");
    sb.addU64(gMemSt.closeCalls);
    sb.addStr(" lastWLen=");
    sb.addU64(gMemSt.lastWriteLen);
    if (gMemSt.lastWriteSnapLen > 0)
    {
        sb.addStr(" lastHex=");
        sb.addBytesHex(gMemSt.lastWriteBytes, gMemSt.lastWriteSnapLen, false);
    }
    tulisLogRawLine(sb.buf, false, true);
}

static std::int32_t memStreamClose(void* user)
{
    MemStreamState* st = static_cast<MemStreamState*>(user);
    if (st != nullptr) ++st->closeCalls;
    tulisLogRawLine("CB memStreamClose dipanggil", false, true);
    return 1;
}

static std::uint32_t memStreamRead(void* user, void*, std::uint32_t len)
{
    MemStreamState* st = static_cast<MemStreamState*>(user);
    if (st != nullptr) ++st->readCalls;
    char line[128];
    StackBuf sb(line, sizeof(line));
    sb.addStr("CB memStreamRead (tak terduga) len=");
    sb.addU64(len);
    tulisLogRawLine(sb.buf, false, true);
    return 0;
}

static std::int32_t memStreamWrite(void* user, const void* buf, std::uint32_t len)
{
    MemStreamState* st = static_cast<MemStreamState*>(user);
    if (st == nullptr || st->data == nullptr || buf == nullptr)
    {
        tulisLogRawLine("CB memStreamWrite NULL ARG", false, true);
        return 0;
    }

    ++st->writeCalls;
    std::uint64_t limW = static_cast<std::uint64_t>(gCfg.maxWriteCalls);
    if (st->writeCalls > limW)
    {
        st->hitWriteLimit = true;
        logSnapshotMemStream("CB memStreamWrite BATAS CALL TERCAPAI");
        return 0;
    }

    if (len == 0)
    {
        ++st->zeroWriteCalls;
        if (st->zeroWriteCalls <= 3 || st->zeroWriteCalls == 1000)
            logSnapshotMemStream("CB memStreamWrite len=0");
        if (st->zeroWriteCalls > 1000)
        {
            st->hitZeroWriteLimit = true;
            logSnapshotMemStream("CB memStreamWrite BATAS ZERO-LEN");
            return 0;
        }
        return 1;
    }

    if (static_cast<std::size_t>(len) > st->cap - st->pos)
    {
        st->overflow = true;
        char line[160];
        StackBuf sb(line, sizeof(line));
        sb.addStr("CB memStreamWrite OVERFLOW req=");
        sb.addU64(len);
        sb.addStr(" pos=");
        sb.addU64(st->pos);
        sb.addStr(" cap=");
        sb.addU64(st->cap);
        tulisLogRawLine(sb.buf, false, true);
        return 0;
    }

    std::memcpy(st->data + st->pos, buf, len);
    st->pos += len;
    st->lastWriteLen = len;
    st->lastWriteSnapLen = (len < sizeof(st->lastWriteBytes)) ? len : sizeof(st->lastWriteBytes);
    std::memcpy(st->lastWriteBytes, buf, st->lastWriteSnapLen);

    if (st->writeCalls <= 3 || (st->writeCalls % 1000u) == 0u)
    {
        char line[220];
        StackBuf sb(line, sizeof(line));
        sb.addStr("CB memStreamWrite #");
        sb.addU64(st->writeCalls);
        sb.addStr(" len=");
        sb.addU64(len);
        sb.addStr(" pos=");
        sb.addU64(st->pos);
        sb.addStr(" hex=");
        sb.addBytesHex(st->lastWriteBytes, st->lastWriteSnapLen, false);
        tulisLogRawLine(sb.buf, false, true);
    }
    return 1;
}

static std::int32_t memStreamSkip(void* user, std::uint32_t offset)
{
    MemStreamState* st = static_cast<MemStreamState*>(user);
    if (st == nullptr || st->data == nullptr)
    {
        tulisLogRawLine("CB memStreamSkip NULL ARG", false, true);
        return 0;
    }

    ++st->skipCalls;
    std::uint64_t limS = static_cast<std::uint64_t>(gCfg.maxSkipCalls);
    if (st->skipCalls > limS)
    {
        st->hitSkipLimit = true;
        logSnapshotMemStream("CB memStreamSkip BATAS CALL TERCAPAI");
        return 0;
    }

    if (offset == 0)
    {
        ++st->zeroSkipCalls;
        if (st->zeroSkipCalls <= 3 || st->zeroSkipCalls == 1000)
            logSnapshotMemStream("CB memStreamSkip offset=0");
        if (st->zeroSkipCalls > 1000)
        {
            st->hitZeroSkipLimit = true;
            logSnapshotMemStream("CB memStreamSkip BATAS ZERO-SKIP");
            return 0;
        }
        return 1;
    }

    if (static_cast<std::size_t>(offset) > st->cap - st->pos)
    {
        st->overflow = true;
        char line[160];
        StackBuf sb(line, sizeof(line));
        sb.addStr("CB memStreamSkip OVERFLOW req=");
        sb.addU64(offset);
        sb.addStr(" pos=");
        sb.addU64(st->pos);
        sb.addStr(" cap=");
        sb.addU64(st->cap);
        tulisLogRawLine(sb.buf, false, true);
        return 0;
    }

    std::memset(st->data + st->pos, 0, offset);
    st->pos += offset;
    st->lastSkipOffset = offset;

    if (st->skipCalls <= 3 || (st->skipCalls % 1000u) == 0u)
    {
        char line[160];
        StackBuf sb(line, sizeof(line));
        sb.addStr("CB memStreamSkip #");
        sb.addU64(st->skipCalls);
        sb.addStr(" off=");
        sb.addU64(offset);
        sb.addStr(" pos=");
        sb.addU64(st->pos);
        tulisLogRawLine(sb.buf, false, true);
    }
    return 1;
}

static sigjmp_buf sGuardEnv;
static volatile sig_atomic_t sGuardAktif = 0;
static volatile sig_atomic_t sGuardSigNum = 0;
static volatile std::uintptr_t sGuardFaultAddr = 0;
static const char* volatile sGuardStage = "none";
static pthread_t sGuardTid{};
static struct sigaction sOldSegv{};
static struct sigaction sOldBus{};

struct GuardCrashSnapshot
{
    volatile sig_atomic_t valid;
    int sig;
    int siCode;
    std::uintptr_t faultAddrRaw;
    std::uintptr_t faultAddrClean;
    pid_t tid;
    int hasUctx;
    std::uint64_t pc;
    std::uint64_t lr;
    std::uint64_t fp;
    std::uint64_t sp;
    std::uint64_t pstate;
    std::uint64_t regs[29];
    int btCount;
    std::uint64_t btAddrs[12];
    int pcInsValid;
    unsigned char pcIns[4];
    std::uint64_t insBase;
    std::size_t insLen;
    unsigned char insBytes[0x40];
    std::uint64_t lrInsBase;
    std::size_t lrInsLen;
    unsigned char lrInsBytes[0x20];
    std::uint64_t spBase;
    std::size_t spLen;
    unsigned char spBytes[0x80];
    std::uint64_t x0Base;
    std::size_t x0Len;
    unsigned char x0Bytes[0x40];
    std::uint64_t x1Base;
    std::size_t x1Len;
    unsigned char x1Bytes[0x40];
    std::uint64_t x8Base;
    std::size_t x8Len;
    unsigned char x8Bytes[0x40];
};

static GuardCrashSnapshot sCrashSnap{};

static void resetCrashSnap()
{
    sCrashSnap.valid = 0;
    sCrashSnap.sig = 0;
    sCrashSnap.siCode = 0;
    sCrashSnap.faultAddrRaw = 0;
    sCrashSnap.faultAddrClean = 0;
    sCrashSnap.tid = 0;
    sCrashSnap.hasUctx = 0;
    sCrashSnap.pc = 0;
    sCrashSnap.lr = 0;
    sCrashSnap.fp = 0;
    sCrashSnap.sp = 0;
    sCrashSnap.pstate = 0;
    for (int i = 0; i < 29; ++i) sCrashSnap.regs[i] = 0;
    sCrashSnap.btCount = 0;
    for (int i = 0; i < 12; ++i) sCrashSnap.btAddrs[i] = 0;
    sCrashSnap.pcInsValid = 0;
    for (int i = 0; i < 4; ++i) sCrashSnap.pcIns[i] = 0;
    sCrashSnap.insBase = 0;
    sCrashSnap.insLen = 0;
    sCrashSnap.lrInsBase = 0;
    sCrashSnap.lrInsLen = 0;
    sCrashSnap.spBase = 0;
    sCrashSnap.spLen = 0;
    sCrashSnap.x0Base = 0;
    sCrashSnap.x0Len = 0;
    sCrashSnap.x1Base = 0;
    sCrashSnap.x1Len = 0;
    sCrashSnap.x8Base = 0;
    sCrashSnap.x8Len = 0;
}

static std::size_t snapChunkAmanV8(std::uintptr_t rawAddr, unsigned char* dst, std::size_t maxLen)
{
    const std::uintptr_t clean = stripTbiPtr(rawAddr);
    if (clean <= 0x10000ULL || dst == nullptr || maxLen == 0) return 0;
    std::size_t got = 0;
    while (got < maxLen)
    {
        const std::size_t step = ((maxLen - got) < 16u) ? (maxLen - got) : 16u;
        if (!bacaMemAman(clean + got, dst + got, step)) break;
        got += step;
    }
    return got;
}

static void addHexOffU8V8(StackBuf& sb, std::size_t off)
{
    if (off < 0x10u)
    {
        sb.addChar('0');
        sb.addHex64(static_cast<std::uint64_t>(off), false);
    }
    else
    {
        sb.addHex64(static_cast<std::uint64_t>(off), false);
    }
}

static const char* namaBasenameV8(const char* path)
{
    if (path == nullptr) return "?";
    const char* last = path;
    for (const char* p = path; *p != '\0'; ++p)
    {
        if (*p == '/') last = p + 1;
    }
    return last;
}

static const char* namaSiCodeV8(int sig, int code)
{
    if (sig == SIGSEGV)
    {
        switch (code)
        {
            case SEGV_MAPERR: return "SEGV_MAPERR";
            case SEGV_ACCERR: return "SEGV_ACCERR";
#ifdef SEGV_BNDERR
            case SEGV_BNDERR: return "SEGV_BNDERR";
#endif
#ifdef SEGV_PKUERR
            case SEGV_PKUERR: return "SEGV_PKUERR";
#endif
            default: return "SEGV_OTHER";
        }
    }
    if (sig == SIGBUS)
    {
        switch (code)
        {
            case BUS_ADRALN: return "BUS_ADRALN";
            case BUS_ADRERR: return "BUS_ADRERR";
            case BUS_OBJERR: return "BUS_OBJERR";
            default: return "BUS_OTHER";
        }
    }
    return "OTHER";
}

static void addLibOffRangeV8(StackBuf& sb, std::uint64_t rawVal, std::uint64_t libBase)
{
    const std::uint64_t clean = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(rawVal)));
    if (libBase != 0 && clean >= libBase && (clean - libBase) < 0x4000000ULL)
    {
        sb.addStr("(+");
        sb.addHex64(clean - libBase);
        sb.addChar(')');
    }
}

static void addDlAnnotV8(StackBuf& sb, std::uint64_t rawAddr, std::uint64_t libBase)
{
    const std::uintptr_t clean = stripTbiPtr(static_cast<std::uintptr_t>(rawAddr));
    addLibOffRangeV8(sb, clean, libBase);
    if (clean <= 0x10000ULL) return;
    Dl_info dli{};
    if (dladdr(reinterpret_cast<const void*>(clean), &dli) != 0 && dli.dli_fname != nullptr)
    {
        sb.addChar('[');
        sb.addStr(namaBasenameV8(dli.dli_fname));
        if (dli.dli_sname != nullptr)
        {
            sb.addChar(':');
            sb.addStr(dli.dli_sname);
            const std::uintptr_t sbase = stripTbiPtr(reinterpret_cast<std::uintptr_t>(dli.dli_saddr));
            if (sbase != 0 && clean >= sbase)
            {
                sb.addChar('+');
                sb.addHex64(static_cast<std::uint64_t>(clean - sbase));
            }
        }
        else if (dli.dli_fbase != nullptr)
        {
            const std::uintptr_t fbase = stripTbiPtr(reinterpret_cast<std::uintptr_t>(dli.dli_fbase));
            if (clean >= fbase)
            {
                sb.addStr("+");
                sb.addHex64(static_cast<std::uint64_t>(clean - fbase));
            }
        }
        sb.addChar(']');
    }
}

static void guardSigHandler(int sig, siginfo_t* info, void* ctx)
{
    if (sGuardAktif && pthread_equal(pthread_self(), sGuardTid))
    {
        sGuardAktif = 0;
        sGuardSigNum = sig;
        sGuardFaultAddr = (info != nullptr) ? reinterpret_cast<std::uintptr_t>(info->si_addr) : 0;

        resetCrashSnap();
        sCrashSnap.valid = 1;
        sCrashSnap.sig = sig;
        sCrashSnap.siCode = (info != nullptr) ? info->si_code : 0;
        sCrashSnap.faultAddrRaw = sGuardFaultAddr;
        sCrashSnap.faultAddrClean = stripTbiPtr(sGuardFaultAddr);
        sCrashSnap.tid = static_cast<pid_t>(syscall(SYS_gettid));

#if defined(__aarch64__)
        if (ctx != nullptr)
        {
            ucontext_t* uc = reinterpret_cast<ucontext_t*>(ctx);
            sCrashSnap.hasUctx = 1;
            sCrashSnap.pc = static_cast<std::uint64_t>(uc->uc_mcontext.pc);
            sCrashSnap.lr = static_cast<std::uint64_t>(uc->uc_mcontext.regs[30]);
            sCrashSnap.fp = static_cast<std::uint64_t>(uc->uc_mcontext.regs[29]);
            sCrashSnap.sp = static_cast<std::uint64_t>(uc->uc_mcontext.sp);
            sCrashSnap.pstate = static_cast<std::uint64_t>(uc->uc_mcontext.pstate);
            for (int r = 0; r < 29; ++r)
                sCrashSnap.regs[r] = static_cast<std::uint64_t>(uc->uc_mcontext.regs[r]);

            const std::uintptr_t pcClean = stripTbiPtr(static_cast<std::uintptr_t>(sCrashSnap.pc));
            const std::uintptr_t lrClean = stripTbiPtr(static_cast<std::uintptr_t>(sCrashSnap.lr));
            const std::uintptr_t fpClean = stripTbiPtr(static_cast<std::uintptr_t>(sCrashSnap.fp));
            const std::uintptr_t spClean = stripTbiPtr(static_cast<std::uintptr_t>(sCrashSnap.sp));

            if (pcClean > 0x10000ULL && (pcClean & 3u) == 0)
            {
                if (bacaMemAman(pcClean, sCrashSnap.pcIns, 4))
                    sCrashSnap.pcInsValid = 1;
                const std::uintptr_t startPc = (pcClean > 0x10020ULL) ? (pcClean - 0x20ULL) : pcClean;
                sCrashSnap.insBase = static_cast<std::uint64_t>(startPc);
                sCrashSnap.insLen = snapChunkAmanV8(startPc, sCrashSnap.insBytes, sizeof(sCrashSnap.insBytes));
            }
            if (lrClean > 0x10010ULL)
            {
                const std::uintptr_t startLr = lrClean - 0x10ULL;
                sCrashSnap.lrInsBase = static_cast<std::uint64_t>(startLr);
                sCrashSnap.lrInsLen = snapChunkAmanV8(startLr, sCrashSnap.lrInsBytes, sizeof(sCrashSnap.lrInsBytes));
            }
            if (spClean > 0x10000ULL)
            {
                sCrashSnap.spBase = static_cast<std::uint64_t>(spClean);
                sCrashSnap.spLen = snapChunkAmanV8(spClean, sCrashSnap.spBytes, sizeof(sCrashSnap.spBytes));
            }
            sCrashSnap.x0Base = sCrashSnap.regs[0];
            sCrashSnap.x0Len = snapChunkAmanV8(static_cast<std::uintptr_t>(sCrashSnap.regs[0]), sCrashSnap.x0Bytes, sizeof(sCrashSnap.x0Bytes));
            sCrashSnap.x1Base = sCrashSnap.regs[1];
            sCrashSnap.x1Len = snapChunkAmanV8(static_cast<std::uintptr_t>(sCrashSnap.regs[1]), sCrashSnap.x1Bytes, sizeof(sCrashSnap.x1Bytes));
            sCrashSnap.x8Base = sCrashSnap.regs[8];
            sCrashSnap.x8Len = snapChunkAmanV8(static_cast<std::uintptr_t>(sCrashSnap.regs[8]), sCrashSnap.x8Bytes, sizeof(sCrashSnap.x8Bytes));

            std::uintptr_t curFp = fpClean;
            for (int i = 0; i < 12; ++i)
            {
                if (curFp <= 0x10000ULL || (curFp & 7u) != 0) break;
                std::uint64_t pair[2] = {};
                if (!bacaMemAman(curFp, pair, sizeof(pair))) break;
                const std::uintptr_t nextFp = stripTbiPtr(static_cast<std::uintptr_t>(pair[0]));
                const std::uint64_t retAddr = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(pair[1])));
                sCrashSnap.btAddrs[sCrashSnap.btCount++] = retAddr;
                if (nextFp <= curFp || (nextFp - curFp) > 0x100000ULL) break;
                curFp = nextFp;
            }
        }
#else
        (void)ctx;
#endif
        siglongjmp(sGuardEnv, 1);
    }

    const int savedErrno = errno;
    const struct sigaction& old = (sig == SIGBUS) ? sOldBus : sOldSegv;
    if ((old.sa_flags & SA_SIGINFO) != 0 && old.sa_sigaction != nullptr)
        old.sa_sigaction(sig, info, ctx);
    else if (old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN && old.sa_handler != nullptr)
        old.sa_handler(sig);
    else
    {
        sigaction(sig, &old, nullptr);
        raise(sig);
    }
    errno = savedErrno;
}

static void pasangGuardSinyal(const char* stage)
{
    sGuardSigNum = 0;
    sGuardFaultAddr = 0;
    resetCrashSnap();
    sGuardStage = (stage != nullptr) ? stage : "unknown";
    sGuardTid = pthread_self();

    struct sigaction sa{};
    sa.sa_sigaction = guardSigHandler;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &sOldSegv);
    sigaction(SIGBUS, &sa, &sOldBus);
    sGuardAktif = 1;
}

static void lepasGuardSinyal()
{
    sGuardAktif = 0;
    sigaction(SIGSEGV, &sOldSegv, nullptr);
    sigaction(SIGBUS, &sOldBus, nullptr);
}

static void tulisBytesSnapKeFdV8(int fd, const char* tag, std::uint64_t baseRaw,
                                 const unsigned char* data, std::size_t len)
{
    if (fd < 0 || data == nullptr || len == 0) return;
    const std::uintptr_t baseClean = stripTbiPtr(static_cast<std::uintptr_t>(baseRaw));
    char line[256];
    for (std::size_t off = 0; off < len; off += 16)
    {
        const std::size_t chunk = ((len - off) < 16u) ? (len - off) : 16u;
        StackBuf sb(line, sizeof(line));
        sb.addStr(tag);
        sb.addStr(" @");
        sb.addHex64(static_cast<std::uint64_t>(baseClean + off));
        sb.addStr(": ");
        sb.addBytesHex(data + off, chunk, true);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
}

static void tulisCodeWindowPostJumpV8(int fd, const char* tag, std::uint64_t rawCenter,
                                      std::size_t backBytes, std::size_t totalBytes, std::uint64_t libBase)
{
    std::uintptr_t center = stripTbiPtr(static_cast<std::uintptr_t>(rawCenter));
    if (fd < 0 || center <= 0x10000ULL + backBytes) return;
    std::uintptr_t start = (center - backBytes) & ~static_cast<std::uintptr_t>(3u);
    char line[256];
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr(tag);
        sb.addStr(" start=");
        sb.addHex64(static_cast<std::uint64_t>(start));
        addLibOffRangeV8(sb, static_cast<std::uint64_t>(start), libBase);
        sb.addStr(" len=");
        sb.addU64(totalBytes);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
    unsigned char tmp[16] = {};
    for (std::size_t off = 0; off < totalBytes; off += 16)
    {
        const std::size_t chunk = ((totalBytes - off) < 16u) ? (totalBytes - off) : 16u;
        if (!bacaMemAman(start + off, tmp, chunk))
        {
            static const char kFail[] = "  <READ_FAIL>\n";
            (void)tulisAllFd(fd, kFail, sizeof(kFail) - 1);
            break;
        }
        StackBuf sb(line, sizeof(line));
        sb.addStr("  +");
        addHexOffU8V8(sb, off);
        sb.addStr(" (");
        sb.addHex64(static_cast<std::uint64_t>(start + off));
        sb.addStr("): ");
        sb.addBytesHex(tmp, chunk, true);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
}

static void tulisCrashSnapshotKeFdV8(int fd, std::uint64_t libBase, bool includeFuncDump)
{
    if (fd < 0) return;
    char line[512];
    {
        StackBuf sb(line, sizeof(line));
        sb.addTimestampPrefix();
        sb.addStr("FAULT stage=");
        sb.addStr(sGuardStage);
        sb.addStr(" sig=");
        sb.addI64(static_cast<std::int64_t>(sCrashSnap.valid ? sCrashSnap.sig : sGuardSigNum));
        sb.addStr(" si_code=");
        sb.addI64(static_cast<std::int64_t>(sCrashSnap.siCode));
        sb.addChar('(');
        sb.addStr(namaSiCodeV8(sCrashSnap.valid ? sCrashSnap.sig : sGuardSigNum, sCrashSnap.siCode));
        sb.addStr(") faultAddrRaw=");
        sb.addHex64(sCrashSnap.valid ? sCrashSnap.faultAddrRaw : sGuardFaultAddr);
        sb.addStr(" faultAddr=");
        sb.addHex64(sCrashSnap.valid ? sCrashSnap.faultAddrClean : stripTbiPtr(sGuardFaultAddr));
        sb.addStr(" tid=");
        sb.addI64(static_cast<std::int64_t>(sCrashSnap.tid));
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    if (!gCfg.dumpCrashDetail || !sCrashSnap.valid || !sCrashSnap.hasUctx)
        return;

    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[CRASH_HDR] PC=");
        sb.addHex64(sCrashSnap.pc);
        addDlAnnotV8(sb, sCrashSnap.pc, libBase);
        sb.addStr(" LR=");
        sb.addHex64(sCrashSnap.lr);
        addDlAnnotV8(sb, sCrashSnap.lr, libBase);
        sb.addStr(" FP=");
        sb.addHex64(sCrashSnap.fp);
        sb.addStr(" SP=");
        sb.addHex64(sCrashSnap.sp);
        sb.addStr(" PSTATE=");
        sb.addHex64(sCrashSnap.pstate);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    for (int baseR = 0; baseR < 29; baseR += 4)
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[CRASH_REG] ");
        for (int r = baseR; r < baseR + 4 && r < 29; ++r)
        {
            sb.addChar('x');
            sb.addU64(static_cast<std::uint64_t>(r));
            sb.addChar('=');
            sb.addHex64(sCrashSnap.regs[r]);
            addLibOffRangeV8(sb, sCrashSnap.regs[r], libBase);
            sb.addChar(' ');
        }
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    if (sCrashSnap.pcInsValid)
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[CRASH_PC_INS] ");
        sb.addBytesHex(sCrashSnap.pcIns, 4, true);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
    tulisBytesSnapKeFdV8(fd, "[CRASH_INS]", sCrashSnap.insBase, sCrashSnap.insBytes, sCrashSnap.insLen);
    tulisBytesSnapKeFdV8(fd, "[CRASH_LR_INS]", sCrashSnap.lrInsBase, sCrashSnap.lrInsBytes, sCrashSnap.lrInsLen);
    tulisBytesSnapKeFdV8(fd, "[CRASH_SP]", sCrashSnap.spBase, sCrashSnap.spBytes, sCrashSnap.spLen);
    tulisBytesSnapKeFdV8(fd, "[CRASH_X0]", sCrashSnap.x0Base, sCrashSnap.x0Bytes, sCrashSnap.x0Len);
    tulisBytesSnapKeFdV8(fd, "[CRASH_X1]", sCrashSnap.x1Base, sCrashSnap.x1Bytes, sCrashSnap.x1Len);
    tulisBytesSnapKeFdV8(fd, "[CRASH_X8]", sCrashSnap.x8Base, sCrashSnap.x8Bytes, sCrashSnap.x8Len);

    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[CRASH_BT]");
        for (int i = 0; i < sCrashSnap.btCount; ++i)
        {
            sb.addStr(" #");
            sb.addI64(i);
            sb.addChar('=');
            sb.addHex64(sCrashSnap.btAddrs[i]);
            addDlAnnotV8(sb, sCrashSnap.btAddrs[i], libBase);
        }
        if (sCrashSnap.btCount == 0) sb.addStr(" (kosong)");
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    if (includeFuncDump)
    {
        const std::uintptr_t pcClean = stripTbiPtr(static_cast<std::uintptr_t>(sCrashSnap.pc));
        if (pcClean > 0x10040ULL)
            tulisCodeWindowPostJumpV8(fd, "[CRASH_FUNC_PC]", sCrashSnap.pc, 0x40u, 0xC0u, libBase);
        else
            tulisCodeWindowPostJumpV8(fd, "[CRASH_FUNC_LR]", sCrashSnap.lr, 0x40u, 0x80u, libBase);
    }
}

static void logFaultZeroMalloc()
{
    const std::uint64_t libBase = static_cast<std::uint64_t>(gLibGtasaBase.load(std::memory_order_acquire));

    if (gPathLogCStr[0] != '\0')
    {
        int fd = open(gPathLogCStr, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0664);
        if (fd >= 0)
        {
            tulisCrashSnapshotKeFdV8(fd, libBase, true);
            if (gCfg.breadcrumbFsync) (void)fsync(fd);
            close(fd);
        }
    }
    if (gPathReconCStr[0] != '\0')
    {
        int fd = open(gPathReconCStr, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0664);
        if (fd >= 0)
        {
            tulisCrashSnapshotKeFdV8(fd, libBase, true);
            if (gCfg.breadcrumbFsync) (void)fsync(fd);
            close(fd);
        }
    }
    logSnapshotMemStream("FAULT_STREAM_STATE");
}

// Walk manual atomicList (clump+0x10) dengan bacaMemAman + deteksi siklus pointer
struct AtomicWalkReport
{
    int count = 0;
    bool hasCycle = false;
    bool badRead = false;
    bool badPrevLink = false;
    bool truncated = false;
    std::uintptr_t rootLinkAddr = 0;
    std::uintptr_t headNext = 0;
    std::uintptr_t headPrev = 0;
    std::uintptr_t firstLink = 0;
    std::uintptr_t linkAddrs[512] = {};
    unsigned char firstCand58Type = 0xFF;
    unsigned char firstCand60Type = 0xFF;
};

static AtomicWalkReport inspectAtomicListManual(std::uintptr_t clumpClean, bool logKeRecon)
{
    AtomicWalkReport rep;
    if (clumpClean <= 0x10000ULL) return rep;

    rep.rootLinkAddr = clumpClean + 0x10;
    std::uintptr_t headRaw[2] = {};
    if (!bacaMemAman(rep.rootLinkAddr, headRaw, sizeof(headRaw)))
    {
        rep.badRead = true;
        tulisLogRawLine("ATOMIC_WALK gagal baca clump+0x10", false, true);
        return rep;
    }

    rep.headNext = stripTbiPtr(headRaw[0]);
    rep.headPrev = stripTbiPtr(headRaw[1]);

    if (logKeRecon)
    {
        char hdr[200];
        StackBuf sb(hdr, sizeof(hdr));
        sb.addStr("[ATOMIC_LIST_WALK] root=");
        sb.addHex64(rep.rootLinkAddr);
        sb.addStr(" headNext=");
        sb.addHex64(rep.headNext);
        sb.addStr(" headPrev=");
        sb.addHex64(rep.headPrev);
        tulisReconRawLine(sb.buf, false, true);
    }

    std::uintptr_t cur = rep.headNext;
    std::uintptr_t expectedPrev = rep.rootLinkAddr;

    while (cur != 0 && cur != rep.rootLinkAddr)
    {
        if (cur <= 0x10000ULL || (cur & 7u) != 0)
        {
            rep.badRead = true;
            break;
        }

        // Deteksi siklus pointer
        for (int i = 0; i < rep.count; ++i)
        {
            if (rep.linkAddrs[i] == cur)
            {
                rep.hasCycle = true;
                break;
            }
        }
        if (rep.hasCycle) break;

        if (rep.count >= 512)
        {
            rep.truncated = true;
            break;
        }

        std::uintptr_t nodeRaw[2] = {};
        if (!bacaMemAman(cur, nodeRaw, sizeof(nodeRaw)))
        {
            rep.badRead = true;
            break;
        }

        std::uintptr_t nNext = stripTbiPtr(nodeRaw[0]);
        std::uintptr_t nPrev = stripTbiPtr(nodeRaw[1]);
        bool prevOk = (nPrev == expectedPrev);
        if (!prevOk) rep.badPrevLink = true;

        unsigned char t58 = 0xFF, t60 = 0xFF;
        if (cur > 0x58) (void)bacaMemAman(cur - 0x58, &t58, 1);
        if (cur > 0x60) (void)bacaMemAman(cur - 0x60, &t60, 1);

        if (rep.count == 0)
        {
            rep.firstLink = cur;
            rep.firstCand58Type = t58;
            rep.firstCand60Type = t60;
        }

        if (logKeRecon && rep.count < 16)
        {
            char line[240];
            StackBuf sb(line, sizeof(line));
            sb.addStr("  node[");
            sb.addI64(rep.count);
            sb.addStr("]=");
            sb.addHex64(cur);
            sb.addStr(" next=");
            sb.addHex64(nNext);
            sb.addStr(" prev=");
            sb.addHex64(nPrev);
            sb.addStr(prevOk ? " prevOK=1" : " prevOK=0");
            sb.addStr(" t(-58)=");
            sb.addHexByte(t58);
            sb.addStr(" t(-60)=");
            sb.addHexByte(t60);
            tulisReconRawLine(sb.buf, false, false);
        }

        rep.linkAddrs[rep.count++] = cur;
        expectedPrev = cur;
        cur = nNext;
    }

    char sum[240];
    StackBuf sb(sum, sizeof(sum));
    sb.addStr("ATOMIC_WALK count=");
    sb.addI64(rep.count);
    sb.addStr(" cycle=");
    sb.addI64(rep.hasCycle ? 1 : 0);
    sb.addStr(" badRead=");
    sb.addI64(rep.badRead ? 1 : 0);
    sb.addStr(" badPrev=");
    sb.addI64(rep.badPrevLink ? 1 : 0);
    sb.addStr(" trunc=");
    sb.addI64(rep.truncated ? 1 : 0);
    sb.addStr(" t58=");
    sb.addHexByte(rep.firstCand58Type);
    sb.addStr(" t60=");
    sb.addHexByte(rep.firstCand60Type);
    tulisLogRawLine(sb.buf, false, true);
    if (logKeRecon) tulisReconRawLine(sb.buf, false, true);
    return rep;
}

struct AtomicCbState
{
    int count = 0;
    int hitCycle = 0;
    int hitLimit = 0;
    std::uintptr_t visited[512] = {};
};

static AtomicCbState gAtomicCbState{};

static void* cbHitungAtomic(void* atomic, void* data)
{
    AtomicCbState* st = static_cast<AtomicCbState*>(data);
    if (st == nullptr || atomic == nullptr) return nullptr;

    const std::uintptr_t cleanAt = stripTbiPtr(reinterpret_cast<std::uintptr_t>(atomic));
    for (int i = 0; i < st->count; ++i)
    {
        if (st->visited[i] == cleanAt)
        {
            st->hitCycle = 1;
            return nullptr; // hentikan loop siklik
        }
    }
    if (st->count >= 512)
    {
        st->hitLimit = 1;
        return nullptr; // perbaikan v0.2: kembalikan nullptr saat mencapai batas!
    }
    st->visited[st->count++] = cleanAt;
    return atomic; // kembalikan pointer bertag asli
}

static int hitungAtomicAman(std::uintptr_t clumpRaw, bool* outFault)
{
    if (outFault != nullptr) *outFault = false;
    if (gFnRpClumpForAllAtomics == nullptr || stripTbiPtr(clumpRaw) <= 0x10000ULL) return -1;

    gAtomicCbState.count = 0;
    gAtomicCbState.hitCycle = 0;
    gAtomicCbState.hitLimit = 0;

    {
        char bmsg[200];
        StackBuf sb(bmsg, sizeof(bmsg));
        sb.addStr("STEP BEFORE RpClumpForAllAtomics clumpRaw=");
        sb.addHex64(clumpRaw);
        sb.addStr(" clean=");
        sb.addHex64(stripTbiPtr(clumpRaw));
        tulisLogRawLine(sb.buf, false, true);
    }
    volatile bool faulted = false;
    pasangGuardSinyal("RpClumpForAllAtomics");
    if (sigsetjmp(sGuardEnv, 1) == 0)
    {
        gFnRpClumpForAllAtomics(reinterpret_cast<void*>(clumpRaw), cbHitungAtomic, &gAtomicCbState);
        lepasGuardSinyal();
    }
    else
    {
        lepasGuardSinyal();
        faulted = true;
        logFaultZeroMalloc();
    }

    if (faulted)
    {
        if (outFault != nullptr) *outFault = true;
        return -1;
    }

    char line[160];
    StackBuf sb(line, sizeof(line));
    sb.addStr("STEP AFTER RpClumpForAllAtomics count=");
    sb.addI64(gAtomicCbState.count);
    sb.addStr(" cycle=");
    sb.addI64(gAtomicCbState.hitCycle);
    sb.addStr(" limit=");
    sb.addI64(gAtomicCbState.hitLimit);
    tulisLogRawLine(sb.buf, false, true);

    return gAtomicCbState.count;
}

// Kumpulkan nama RwFrame dalam urutan BFS (cocok dengan _rwFrameListInitialize RW 3.6)
static bool kumpulkanNamaFrameBFS(std::uintptr_t rootFrameRaw,
                                  std::vector<std::string>* outNames,
                                  std::vector<std::int32_t>* outParents)
{
    if (outNames == nullptr || outParents == nullptr) return false;
    outNames->clear();
    outParents->clear();
    const std::uintptr_t rootFrameClean = stripTbiPtr(rootFrameRaw);
    if (rootFrameClean <= 0x10000ULL || (gFnGetFrameNodeName == nullptr && gFnRpAnimFrameGetName == nullptr))
        return false;

    unsigned char fbuf[0xC8] = {};
    if (!bacaMemAman(rootFrameClean, fbuf, sizeof(fbuf))) return false;
    if (fbuf[0] != 0) return false; // rwFRAME = 0
    std::uintptr_t rootCheck = 0;
    std::memcpy(&rootCheck, fbuf + 0xC0, 8);
    rootCheck = stripTbiPtr(rootCheck);
    if (rootCheck != rootFrameClean) return false;

    std::vector<std::uintptr_t> queueRaw;
    queueRaw.push_back(rootFrameRaw);
    outParents->push_back(-1);

    for (std::size_t i = 0; i < queueRaw.size() && queueRaw.size() < 512; ++i)
    {
        std::uintptr_t curClean = stripTbiPtr(queueRaw[i]);
        unsigned char cb[0xC8] = {};
        if (!bacaMemAman(curClean, cb, sizeof(cb)) || cb[0] != 0) return false;
        std::uintptr_t childRaw = 0, curRoot = 0;
        std::memcpy(&childRaw, cb + 0xB0, 8);
        std::memcpy(&curRoot, cb + 0xC0, 8);
        if (stripTbiPtr(curRoot) != rootFrameClean) return false;

        std::uintptr_t childClean = stripTbiPtr(childRaw);
        int sibGuard = 0;
        while (childClean > 0x10000ULL && sibGuard++ < 128 && queueRaw.size() < 512)
        {
            unsigned char sb[0xC8] = {};
            if (!bacaMemAman(childClean, sb, sizeof(sb)) || sb[0] != 0) return false;
            std::uintptr_t sRoot = 0, sNextRaw = 0;
            std::memcpy(&sRoot, sb + 0xC0, 8);
            std::memcpy(&sNextRaw, sb + 0xB8, 8);
            if (stripTbiPtr(sRoot) != rootFrameClean) return false;

            bool sudah = false;
            for (std::size_t q = 0; q < queueRaw.size(); ++q)
                if (stripTbiPtr(queueRaw[q]) == childClean) { sudah = true; break; }
            if (sudah) return false;

            queueRaw.push_back(childRaw);
            outParents->push_back(static_cast<std::int32_t>(i));
            childRaw = sNextRaw;
            childClean = stripTbiPtr(childRaw);
        }
    }

    outNames->reserve(queueRaw.size());
    for (std::size_t i = 0; i < queueRaw.size(); ++i)
    {
        const char* pName = nullptr;
        pasangGuardSinyal("FrameNodeName");
        if (sigsetjmp(sGuardEnv, 1) == 0)
        {
            if (gFnGetFrameNodeName != nullptr)
                pName = gFnGetFrameNodeName(reinterpret_cast<void*>(queueRaw[i]));
            if ((pName == nullptr || stripTbiPtr(reinterpret_cast<std::uintptr_t>(pName)) <= 0x10000ULL) &&
                gFnRpAnimFrameGetName != nullptr)
            {
                pName = gFnRpAnimFrameGetName(reinterpret_cast<void*>(queueRaw[i]));
            }
            lepasGuardSinyal();
        }
        else
        {
            lepasGuardSinyal();
            logFaultZeroMalloc();
            pName = nullptr;
        }
        std::string s;
        if (pName != nullptr)
            bacaCStrAman(reinterpret_cast<std::uintptr_t>(pName), &s, 48);
        std::string clean;
        for (std::size_t k = 0; k < s.size(); ++k)
        {
            unsigned char c = static_cast<unsigned char>(s[k]);
            if (c >= 32 && c <= 126) clean.push_back(static_cast<char>(c));
        }
        outNames->push_back(clean);
    }
    return !outNames->empty();
}

// =======================================================
// 9B. WATCHDOG SIGUSR2 & DUMPER DIAGNOSTIK v0.8 (ASYNC-SIGNAL-SAFE)
// =======================================================
static std::atomic<bool> gInClumpWrite{false};
static std::atomic<bool> gWatchdogSigInstalled{false};
static std::atomic<pid_t> gMainTid{0};
static std::atomic<std::uint64_t> gClumpWriteSeq{0};
static struct sigaction sOldSigusr2{};

static int bukaFdLogAmanV4()
{
    if (gPathLogCStr[0] == '\0') return -1;
    return open(gPathLogCStr, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0664);
}

static void addHexOffsetV4(StackBuf& sb, std::size_t off)
{
    if (off < 0x10u)
    {
        sb.addChar('0');
        sb.addHex64(static_cast<std::uint64_t>(off), false);
    }
    else
    {
        sb.addHex64(static_cast<std::uint64_t>(off), false);
    }
}

static void sigusr2WatchdogHandler(int sig, siginfo_t* info, void* uctx)
{
    const int savedErrno = errno;
    if (!gInClumpWrite.load(std::memory_order_acquire))
    {
        if ((sOldSigusr2.sa_flags & SA_SIGINFO) != 0 && sOldSigusr2.sa_sigaction != nullptr)
            sOldSigusr2.sa_sigaction(sig, info, uctx);
        else if (sOldSigusr2.sa_handler != SIG_DFL && sOldSigusr2.sa_handler != SIG_IGN && sOldSigusr2.sa_handler != nullptr)
            sOldSigusr2.sa_handler(sig);
        errno = savedErrno;
        return;
    }

#if defined(__aarch64__)
    if (uctx != nullptr)
    {
        ucontext_t* uc = reinterpret_cast<ucontext_t*>(uctx);
        const std::uint64_t libBase = static_cast<std::uint64_t>(gLibGtasaBase.load(std::memory_order_acquire));
        const std::uint64_t pc = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(uc->uc_mcontext.pc)));
        const std::uint64_t lr = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(uc->uc_mcontext.regs[30])));
        const std::uint64_t fp = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(uc->uc_mcontext.regs[29])));
        const std::uint64_t sp = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(uc->uc_mcontext.sp)));
        const std::uint64_t pstate = static_cast<std::uint64_t>(uc->uc_mcontext.pstate);

        int fd = bukaFdLogAmanV4();
        if (fd >= 0)
        {
            char out[512];
            auto addLibOffIfInRange = [&](StackBuf& b, std::uint64_t val) {
                if (libBase != 0 && val >= libBase && (val - libBase) < 0x2000000ULL)
                {
                    b.addStr("(+");
                    b.addHex64(val - libBase);
                    b.addChar(')');
                }
            };

            {
                StackBuf sb(out, sizeof(out));
                sb.addTimestampPrefix();
                sb.addStr("[WATCHDOG] seq=");
                sb.addU64(gClumpWriteSeq.load(std::memory_order_relaxed));
                sb.addStr(" PC=");
                sb.addHex64(pc);
                addLibOffIfInRange(sb, pc);
                sb.addStr(" LR=");
                sb.addHex64(lr);
                addLibOffIfInRange(sb, lr);
                sb.addStr(" FP=");
                sb.addHex64(fp);
                sb.addStr(" SP=");
                sb.addHex64(sp);
                sb.addStr(" PSTATE=");
                sb.addHex64(pstate);
                sb.addChar('\n');
                (void)tulisAllFd(fd, sb.buf, sb.len);
            }

            // Dump seluruh register x0..x28 (4 register per baris)
            for (int baseR = 0; baseR < 29; baseR += 4)
            {
                StackBuf sb(out, sizeof(out));
                sb.addStr("[WD_REG] ");
                for (int r = baseR; r < baseR + 4 && r < 29; ++r)
                {
                    const std::uint64_t val = static_cast<std::uint64_t>(uc->uc_mcontext.regs[r]);
                    sb.addChar('x');
                    sb.addU64(static_cast<std::uint64_t>(r));
                    sb.addChar('=');
                    sb.addHex64(val);
                    if (r >= 8) addLibOffIfInRange(sb, val);
                    sb.addChar(' ');
                }
                sb.addChar('\n');
                (void)tulisAllFd(fd, sb.buf, sb.len);
            }

            // Helper dump memori aman dari register (x0, SP, sekitar PC)
            auto dumpMemWd = [&](const char* tag, std::uint64_t addr, std::size_t len) {
                std::uintptr_t clean = stripTbiPtr(static_cast<std::uintptr_t>(addr));
                if (clean <= 0x10000ULL) return;
                unsigned char tmp[16] = {};
                for (std::size_t off = 0; off < len; off += 16)
                {
                    std::size_t chunk = (len - off < 16) ? (len - off) : 16;
                    if (!bacaMemAman(clean + off, tmp, chunk))
                    {
                        StackBuf sb(out, sizeof(out));
                        sb.addStr(tag);
                        sb.addStr(" +");
                        addHexOffsetV4(sb, off);
                        sb.addStr(": <READ_FAIL>\n");
                        (void)tulisAllFd(fd, sb.buf, sb.len);
                        break;
                    }
                    StackBuf sb(out, sizeof(out));
                    sb.addStr(tag);
                    sb.addStr(" @");
                    sb.addHex64(clean + off);
                    sb.addStr(": ");
                    sb.addBytesHex(tmp, chunk, true);
                    sb.addChar('\n');
                    (void)tulisAllFd(fd, sb.buf, sb.len);
                }
            };

            if (pc > 0x10010ULL)
                dumpMemWd("[WD_INS]", pc - 0x10ULL, 0x30u);
            dumpMemWd("[WD_X0 ]", static_cast<std::uint64_t>(uc->uc_mcontext.regs[0]), 0x40u);
            dumpMemWd("[WD_SP ]", sp, 0x60u);

            {
                StackBuf sb(out, sizeof(out));
                sb.addStr("[WATCHDOG_BT]");
                std::uint64_t curFp = fp;
                for (int i = 0; i < 8; ++i)
                {
                    if (curFp <= 0x10000ULL || (curFp & 7u) != 0) break;
                    std::uint64_t framePair[2] = {};
                    if (!bacaMemAman(static_cast<std::uintptr_t>(curFp), framePair, sizeof(framePair)))
                    {
                        sb.addStr(" <FP_READ_FAIL>");
                        break;
                    }
                    const std::uint64_t nextFp = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(framePair[0])));
                    const std::uint64_t retAddr = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(framePair[1])));
                    sb.addChar(' ');
                    sb.addHex64(retAddr);
                    addLibOffIfInRange(sb, retAddr);
                    if (nextFp <= curFp || (nextFp - curFp) > 0x100000ULL) break;
                    curFp = nextFp;
                }
                sb.addChar('\n');
                (void)tulisAllFd(fd, sb.buf, sb.len);
            }

            (void)fsync(fd);
            close(fd);
        }
    }
#else
    (void)uctx;
#endif
    errno = savedErrno;
}

static void pasangWatchdogSigusr2()
{
    if (gWatchdogSigInstalled.load(std::memory_order_acquire)) return;
    struct sigaction sa{};
    sa.sa_sigaction = sigusr2WatchdogHandler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGUSR2, &sa, &sOldSigusr2) == 0)
    {
        gWatchdogSigInstalled.store(true, std::memory_order_release);
        tulisLogRawLine("WATCHDOG SIGUSR2 handler terpasang.", false, true);
    }
    else
    {
        tulisLogRawLine("WATCHDOG GAGAL memasang handler SIGUSR2.", false, true);
    }
}

static void* watchdogThreadFn(void* arg)
{
    const std::uint64_t mySeq = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(arg));
    // Tunggu 1500 ms dalam potongan 100 ms agar thread segera keluar jika export selesai cepat
    for (int step = 0; step < 15; ++step)
    {
        usleep(100 * 1000);
        if (!gInClumpWrite.load(std::memory_order_acquire) ||
            gClumpWriteSeq.load(std::memory_order_acquire) != mySeq)
        {
            return nullptr;
        }
    }

    for (int i = 0; i < 3; ++i)
    {
        if (!gInClumpWrite.load(std::memory_order_acquire) ||
            gClumpWriteSeq.load(std::memory_order_acquire) != mySeq)
        {
            break;
        }
        const pid_t tid = gMainTid.load(std::memory_order_acquire);
        if (tid > 0)
            (void)syscall(SYS_tgkill, getpid(), tid, SIGUSR2);
        usleep(200 * 1000);
    }
    return nullptr;
}

static void dumpHexAmanV4(const char* label, std::uintptr_t addr, std::size_t len)
{
    const std::uintptr_t clean = stripTbiPtr(addr);
    if (label == nullptr || len == 0) return;

    int fd = bukaFdLogAmanV4();
    if (fd < 0) return;

    char line[160];
    if (clean <= 0x10000ULL)
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[DUMP] ");
        sb.addStr(label);
        sb.addStr(" @ ");
        sb.addHex64(clean);
        sb.addStr(" (NULL/INVALID)\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
        if (gCfg.breadcrumbFsync) (void)fsync(fd);
        close(fd);
        return;
    }

    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[DUMP] ");
        sb.addStr(label);
        sb.addStr(" @ ");
        sb.addHex64(clean);
        sb.addStr(" (");
        sb.addU64(len);
        sb.addStr(" byte):\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    unsigned char tmp[16] = {};
    for (std::size_t off = 0; off < len; off += 16)
    {
        const std::size_t chunk = (len - off < 16) ? (len - off) : 16;
        if (!bacaMemAman(clean + off, tmp, chunk))
        {
            static const char kFail[] = "  <READ_FAIL>\n";
            (void)tulisAllFd(fd, kFail, sizeof(kFail) - 1);
            break;
        }
        StackBuf sb(line, sizeof(line));
        sb.addStr("  +");
        addHexOffsetV4(sb, off);
        sb.addStr(": ");
        sb.addBytesHex(tmp, chunk, true);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
    if (gCfg.breadcrumbFsync) (void)fsync(fd);
    close(fd);
}

static void dumpSatuPtrGeomV4(std::uintptr_t geomAddr, std::size_t fieldOff, const char* label)
{
    std::uintptr_t ptrVal = 0;
    if (!bacaMemAman(geomAddr + fieldOff, &ptrVal, sizeof(ptrVal)))
    {
        char line[128];
        StackBuf sb(line, sizeof(line));
        sb.addStr("[DUMP] ");
        sb.addStr(label);
        sb.addStr(" -> <READ_FAIL>");
        tulisLogRawLine(sb.buf, false, true);
        return;
    }
    dumpHexAmanV4(label, ptrVal, 0x80);
}

static void dumpNativeGeomV4(std::uintptr_t clumpAddr)
{
    const std::uintptr_t cleanClump = stripTbiPtr(clumpAddr);
    if (cleanClump <= 0x10000ULL) return;

    const std::uintptr_t rootLink = cleanClump + 0x10u;
    std::uintptr_t firstNode = 0;
    if (!bacaMemAman(rootLink, &firstNode, sizeof(firstNode))) return;
    firstNode = stripTbiPtr(firstNode);
    if (firstNode <= 0x60ULL || firstNode == rootLink || (firstNode & 7u) != 0) return;

    // Sudah terkonfirmasi di Tes A-E: RpAtomic = link - 0x60 (t(-60)=01)
    const std::uintptr_t atomicAddr = firstNode - 0x60u;
    std::uintptr_t geomAddr = 0;
    if (!bacaMemAman(atomicAddr + 0x30u, &geomAddr, sizeof(geomAddr))) return;
    geomAddr = stripTbiPtr(geomAddr);
    if (geomAddr <= 0x10000ULL || (geomAddr & 7u) != 0) return;

    {
        char hdr[180];
        StackBuf sb(hdr, sizeof(hdr));
        sb.addStr("[DUMP] NativeGeom atomic=");
        sb.addHex64(atomicAddr);
        sb.addStr(" geom=");
        sb.addHex64(geomAddr);
        tulisLogRawLine(sb.buf, false, true);
    }

    dumpSatuPtrGeomV4(geomAddr, 0x28u, "RpGeometry.matList.materials(+0x28)");
    dumpSatuPtrGeomV4(geomAddr, 0x88u, "RpGeometry.morphTarget(+0x88)");
    dumpSatuPtrGeomV4(geomAddr, 0x90u, "RpGeometry.mesh(+0x90)");
    dumpSatuPtrGeomV4(geomAddr, 0x98u, "RpGeometry.repEntry(+0x98)");
}
static void dumpHexKePathV8(const char* path, const char* label, std::uintptr_t addr, std::size_t len)
{
    if (path == nullptr || path[0] == '\0' || label == nullptr || len == 0) return;
    const std::uintptr_t clean = stripTbiPtr(addr);
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0664);
    if (fd < 0) return;

    char line[200];
    if (clean <= 0x10000ULL)
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[DUMP] ");
        sb.addStr(label);
        sb.addStr(" @ ");
        sb.addHex64(clean);
        sb.addStr(" (NULL/INVALID)\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
        if (gCfg.breadcrumbFsync) (void)fsync(fd);
        close(fd);
        return;
    }

    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[DUMP] ");
        sb.addStr(label);
        sb.addStr(" @ ");
        sb.addHex64(clean);
        sb.addStr(" (");
        sb.addU64(len);
        sb.addStr(" byte):\n");
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    unsigned char tmp[16] = {};
    for (std::size_t off = 0; off < len; off += 16)
    {
        const std::size_t chunk = ((len - off) < 16u) ? (len - off) : 16u;
        if (!bacaMemAman(clean + off, tmp, chunk))
        {
            static const char kFail[] = "  <READ_FAIL>\n";
            (void)tulisAllFd(fd, kFail, sizeof(kFail) - 1);
            break;
        }
        StackBuf sb(line, sizeof(line));
        sb.addStr("  +");
        addHexOffsetV4(sb, off);
        sb.addStr(": ");
        sb.addBytesHex(tmp, chunk, true);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
    if (gCfg.breadcrumbFsync) (void)fsync(fd);
    close(fd);
}

static bool decodeBlTargetA64V8(std::uintptr_t insAddr, std::uint32_t ins, std::uintptr_t* outTarget)
{
    if ((ins & 0xFC000000u) != 0x94000000u || outTarget == nullptr) return false;
    std::int64_t simm = static_cast<std::int64_t>(ins & 0x03FFFFFFu);
    if ((simm & 0x02000000LL) != 0) simm -= 0x04000000LL;
    *outTarget = static_cast<std::uintptr_t>(static_cast<std::int64_t>(insAddr) + (simm * 4LL));
    return true;
}

static void logBlTargetsKeReconV8(const char* srcLabel, std::uintptr_t baseAddr, std::size_t len, std::uint64_t libBase)
{
    if (gPathReconCStr[0] == '\0' || baseAddr <= 0x10000ULL || len < 4) return;
    int fd = open(gPathReconCStr, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0664);
    if (fd < 0) return;

    char line[320];
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("[BL_MAP] ");
        sb.addStr(srcLabel);
        sb.addStr(" @ ");
        sb.addHex64(static_cast<std::uint64_t>(baseAddr));
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    for (std::size_t off = 0; off + 4 <= len; off += 4)
    {
        std::uint32_t ins = 0;
        if (!bacaMemAman(baseAddr + off, &ins, 4)) break;
        std::uintptr_t dst = 0;
        if (!decodeBlTargetA64V8(baseAddr + off, ins, &dst)) continue;
        StackBuf sb(line, sizeof(line));
        sb.addStr("  +0x");
        sb.addHex64(static_cast<std::uint64_t>(off), false);
        sb.addStr(" -> ");
        sb.addHex64(static_cast<std::uint64_t>(dst));
        addDlAnnotV8(sb, static_cast<std::uint64_t>(dst), libBase);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }
    if (gCfg.breadcrumbFsync) (void)fsync(fd);
    close(fd);
}

static void dumpOpcodesV8()
{
    static bool sSudahDumpOpcodesV8 = false;
    if (sSudahDumpOpcodesV8) return;

    const std::uintptr_t libBase = gLibGtasaBase.load(std::memory_order_acquire);
    const std::uintptr_t cw = stripTbiPtr(reinterpret_cast<std::uintptr_t>(gFnRpClumpStreamWrite));
    if (libBase == 0 || cw != libBase + 0x2BB23Cu)
    {
        tulisLogRawLine("DUMP_OPCODES DILEWATI: offset RpClumpStreamWrite != +0x2BB23C", false, true);
        return;
    }

    sSudahDumpOpcodesV8 = true;
    dumpHexAmanV4("OPCODE RpClumpStreamWrite+0x00", libBase + 0x2BB23Cu, 0x180u);
    dumpHexAmanV4("OPCODE RpClumpStreamWrite+0x180", libBase + 0x2BB3BCu, 0x100u);
    dumpHexAmanV4("OPCODE func_2BADA4", libBase + 0x2BADA4u, 0x1B8u);
    dumpHexAmanV4("OPCODE func_2BAF5C", libBase + 0x2BAF5Cu, 0x120u);

    if (gCfg.dumpAutoTargetOp)
    {
        logBlTargetsKeReconV8("RpClumpStreamWrite+0x00", libBase + 0x2BB23Cu, 0x180u, libBase);
        logBlTargetsKeReconV8("func_2BADA4", libBase + 0x2BADA4u, 0x1B8u, libBase);

        // Decode dinamis target BL di func_2BADA4+0x70 (RpGeometryStreamGetSize)
        std::uint32_t ins70 = 0;
        std::uintptr_t geomSizeFn = 0;
        if (bacaMemAman(libBase + 0x2BADA4u + 0x70u, &ins70, 4) &&
            decodeBlTargetA64V8(libBase + 0x2BADA4u + 0x70u, ins70, &geomSizeFn))
        {
            char lbl[96];
            StackBuf sb(lbl, sizeof(lbl));
            sb.addStr("OPCODE func_2BADA4+0x70_BL(RpGeometryStreamGetSize)");
            dumpHexAmanV4(sb.buf, geomSizeFn, 0x100u);
        }
    }
}

static void dumpStreamStructV8(void* stream, const RwStreamCustom* custom)
{
    if (!gCfg.dumpStreamStruct || stream == nullptr) return;
    const std::uintptr_t rawS = reinterpret_cast<std::uintptr_t>(stream);
    char line[360];
    StackBuf sb(line, sizeof(line));
    sb.addStr("[STREAM_CUSTOM] ptr=");
    sb.addHex64(reinterpret_cast<std::uintptr_t>(custom));
    if (custom != nullptr)
    {
        sb.addStr(" close=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(custom->sfnclose));
        sb.addStr(" read=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(custom->sfnread));
        sb.addStr(" write=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(custom->sfnwrite));
        sb.addStr(" skip=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(custom->sfnskip));
        sb.addStr(" data=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(custom->data));
    }
    sb.addStr(" rawAlign=");
    sb.addU64(static_cast<std::uint64_t>(rawS & 7u));
    tulisLogRawLine(sb.buf, false, true);
    dumpHexAmanV4("RwStream(after_open)", rawS, 0x60u);
}

static void dumpNativeDetailV8(std::uintptr_t clumpClean)
{
    if (!gCfg.dumpNativeDetail || gPathReconCStr[0] == '\0' || clumpClean <= 0x10000ULL) return;
    const std::uintptr_t rootLink = clumpClean + 0x10u;
    std::uintptr_t firstNode = 0;
    if (!bacaMemAman(rootLink, &firstNode, sizeof(firstNode))) return;
    firstNode = stripTbiPtr(firstNode);
    if (firstNode <= 0x60ULL || firstNode == rootLink || (firstNode & 7u) != 0) return;

    const std::uintptr_t atomicAddr = firstNode - 0x60u;
    std::uintptr_t geomAddr = 0;
    if (!bacaMemAman(atomicAddr + 0x30u, &geomAddr, sizeof(geomAddr))) return;
    geomAddr = stripTbiPtr(geomAddr);
    if (geomAddr <= 0x10000ULL || (geomAddr & 7u) != 0) return;

    dumpHexKePathV8(gPathReconCStr, "DETAIL_RpAtomic[0](+ext)", atomicAddr, 0x100u);
    dumpHexKePathV8(gPathReconCStr, "DETAIL_RpGeometry[0](+ext)", geomAddr, 0x100u);

    std::uintptr_t matArr = 0, meshHdr = 0, repEntry = 0;
    if (bacaMemAman(geomAddr + 0x28u, &matArr, 8))
    {
        matArr = stripTbiPtr(matArr);
        if (matArr > 0x10000ULL && (matArr & 7u) == 0)
        {
            dumpHexKePathV8(gPathReconCStr, "DETAIL_matList.materials[0..7]", matArr, 0x40u);
            std::uintptr_t mat0 = 0;
            if (bacaMemAman(matArr, &mat0, 8))
            {
                mat0 = stripTbiPtr(mat0);
                if (mat0 > 0x10000ULL && (mat0 & 7u) == 0)
                {
                    dumpHexKePathV8(gPathReconCStr, "DETAIL_RpMaterial[0]", mat0, 0x80u);
                    std::uintptr_t candTex = 0;
                    if (bacaMemAman(mat0, &candTex, 8))
                    {
                        candTex = stripTbiPtr(candTex);
                        if (candTex > 0x10000ULL && (candTex & 7u) == 0)
                            dumpHexKePathV8(gPathReconCStr, "DETAIL_cand_RwTexture(mat0+0x00)", candTex, 0x80u);
                    }
                }
            }
        }
    }

    if (bacaMemAman(geomAddr + 0x90u, &meshHdr, 8))
    {
        meshHdr = stripTbiPtr(meshHdr);
        if (meshHdr > 0x10000ULL && (meshHdr & 7u) == 0)
            dumpHexKePathV8(gPathReconCStr, "DETAIL_RpMeshHeader[0]", meshHdr, 0x100u);
    }

    if (bacaMemAman(geomAddr + 0x98u, &repEntry, 8))
    {
        repEntry = stripTbiPtr(repEntry);
        if (repEntry > 0x10000ULL && (repEntry & 7u) == 0)
        {
            dumpHexKePathV8(gPathReconCStr, "DETAIL_repEntry[0]", repEntry, 0x100u);
            std::uintptr_t repFn28 = 0;
            const std::uint64_t libBase = static_cast<std::uint64_t>(gLibGtasaBase.load(std::memory_order_acquire));
            if (bacaMemAman(repEntry + 0x28u, &repFn28, 8))
            {
                repFn28 = stripTbiPtr(repFn28);
                if (libBase != 0 && repFn28 >= libBase && (repFn28 - libBase) < 0x4000000ULL)
                {
                    char line[256];
                    StackBuf sb(line, sizeof(line));
                    sb.addStr("[DETAIL_repEntry_fn28] ");
                    sb.addHex64(static_cast<std::uint64_t>(repFn28));
                    addDlAnnotV8(sb, static_cast<std::uint64_t>(repFn28), libBase);
                    tulisReconRawLine(sb.buf, false, true);
                    dumpHexKePathV8(gPathReconCStr, "DETAIL_repEntry_fn28_code", repFn28, 0x40u);
                }
            }
        }
    }
}

static void dumpSemuaAtomicDanGeomV6(std::uintptr_t clumpClean)
{
    if (clumpClean <= 0x10000ULL || gPathReconCStr[0] == '\0') return;
    int fd = open(gPathReconCStr, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0664);
    if (fd < 0) return;

    const std::uintptr_t rootLink = clumpClean + 0x10u;
    std::uintptr_t cur = 0;
    char line[384];
    {
        StackBuf sb(line, sizeof(line));
        sb.addStr("\n[ALL_ATOMICS] clump=");
        sb.addHex64(clumpClean);
        sb.addStr(" rootLink=");
        sb.addHex64(rootLink);
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);
    }

    if (!bacaMemAman(rootLink, &cur, sizeof(cur)))
    {
        close(fd);
        return;
    }
    cur = stripTbiPtr(cur);

    std::uintptr_t visited[512] = {};
    std::uintptr_t uniqGeoms[512] = {};
    int count = 0, uniqGeomCount = 0;
    int badOwner = 0, nullGeom = 0, nativeGeom = 0;
    std::uint32_t maxRef = 0, maxMorph = 0;
    bool hitCycle = false;

    while (cur != 0 && cur != rootLink && count < 512)
    {
        if (cur <= 0x60ULL || (cur & 7u) != 0) break;
        for (int i = 0; i < count; ++i)
            if (visited[i] == cur) { hitCycle = true; break; }
        if (hitCycle) break;
        visited[count] = cur;

        const std::uintptr_t at = cur - 0x60u;
        unsigned char ab[0x78] = {};
        if (!bacaMemAman(at, ab, sizeof(ab)))
        {
            StackBuf sb(line, sizeof(line));
            sb.addStr("  A["); sb.addI64(count); sb.addStr("] READ_FAIL\n");
            (void)tulisAllFd(fd, sb.buf, sb.len);
            break;
        }

        std::uintptr_t frame = 0, geom = 0, owner = 0, nNext = 0, nPrev = 0;
        std::memcpy(&frame, ab + 0x08, 8); frame = stripTbiPtr(frame);
        std::memcpy(&geom, ab + 0x30, 8); geom = stripTbiPtr(geom);
        std::memcpy(&owner, ab + 0x58, 8); owner = stripTbiPtr(owner);
        std::memcpy(&nNext, ab + 0x60, 8); nNext = stripTbiPtr(nNext);
        std::memcpy(&nPrev, ab + 0x68, 8); nPrev = stripTbiPtr(nPrev);
        if (owner != clumpClean) ++badOwner;

        StackBuf sb(line, sizeof(line));
        sb.addStr("  A["); sb.addI64(count); sb.addStr("] at="); sb.addHex64(at);
        sb.addStr(" t="); sb.addHexByte(ab[0]); sb.addStr(" fl="); sb.addHexByte(ab[2]);
        sb.addStr(" fr="); sb.addHex64(frame);
        sb.addStr(" g="); sb.addHex64(geom);
        if (owner != clumpClean) { sb.addStr(" OWN_BAD="); sb.addHex64(owner); }

        if (geom <= 0x10000ULL || (geom & 7u) != 0)
        {
            ++nullGeom;
            sb.addStr(" (BAD_GEOM)");
        }
        else
        {
            bool seenG = false;
            for (int g = 0; g < uniqGeomCount; ++g)
                if (uniqGeoms[g] == geom) { seenG = true; break; }
            if (!seenG && uniqGeomCount < 512)
                uniqGeoms[uniqGeomCount++] = geom;

            unsigned char gb[0xA0] = {};
            if (bacaMemAman(geom, gb, sizeof(gb)))
            {
                std::uint32_t gFlags = 0, nTri = 0, nVert = 0, nMorph = 0, nMats = 0;
                std::uint16_t refCnt = 0;
                std::uintptr_t morph = 0, mesh = 0, rep = 0;
                std::memcpy(&gFlags, gb + 0x10, 4);
                std::memcpy(&refCnt, gb + 0x16, 2);
                std::memcpy(&nTri, gb + 0x18, 4);
                std::memcpy(&nVert, gb + 0x1C, 4);
                std::memcpy(&nMorph, gb + 0x20, 4);
                std::memcpy(&nMats, gb + 0x30, 4);
                std::memcpy(&morph, gb + 0x88, 8); morph = stripTbiPtr(morph);
                std::memcpy(&mesh, gb + 0x90, 8); mesh = stripTbiPtr(mesh);
                std::memcpy(&rep, gb + 0x98, 8); rep = stripTbiPtr(rep);

                if (!seenG && (gFlags & 0x01000000u) != 0) ++nativeGeom;
                if (refCnt > maxRef) maxRef = refCnt;
                if (nMorph > maxMorph) maxMorph = nMorph;

                sb.addStr(" gf="); sb.addHex64(gFlags);
                sb.addStr(" ref="); sb.addU64(refCnt);
                sb.addStr(" tri="); sb.addU64(nTri);
                sb.addStr(" v="); sb.addU64(nVert);
                sb.addStr(" m="); sb.addU64(nMorph);
                sb.addStr(" mat="); sb.addU64(nMats);
                sb.addStr(" mrp="); sb.addHex64(morph);
                sb.addStr(" msh="); sb.addHex64(mesh);
                sb.addStr(" rep="); sb.addHex64(rep);
            }
            else
            {
                sb.addStr(" (GEOM_READ_FAIL)");
            }
        }
        sb.addChar('\n');
        (void)tulisAllFd(fd, sb.buf, sb.len);

        ++count;
        cur = nNext;
    }

    StackBuf sum(line, sizeof(line));
    sum.addStr("ALL_ATOMICS total="); sum.addI64(count);
    sum.addStr(" uniqGeom="); sum.addI64(uniqGeomCount);
    sum.addStr(" nativeGeom="); sum.addI64(nativeGeom);
    sum.addStr(" badOwner="); sum.addI64(badOwner);
    sum.addStr(" nullGeom="); sum.addI64(nullGeom);
    sum.addStr(" maxRef="); sum.addU64(maxRef);
    sum.addStr(" maxMorph="); sum.addU64(maxMorph);
    sum.addStr(" cycle="); sum.addI64(hitCycle ? 1 : 0);
    sum.addChar('\n');
    (void)tulisAllFd(fd, sum.buf, sum.len);
    if (gCfg.breadcrumbFsync) (void)fsync(fd);
    close(fd);
    tulisLogRawLine(sum.buf, false, true);
}

// =======================================================
// 9C. DIAGNOSTIK v0.9 (VB/IB/ATTR/MAT/FRAME NAMES)
// =======================================================
struct V9AtomEntry
{
    std::uintptr_t at;
    std::uintptr_t frame;
    std::uintptr_t geom;
    std::uint32_t gFlags;
    std::uint32_t nTri;
    std::uint32_t nVert;
    std::uint32_t nMats;
    std::uintptr_t rep;
};

static V9AtomEntry sV9Atoms[512] = {};
static std::uintptr_t sV9QueueRaw[512] = {};
static std::int32_t sV9Parents[512] = {};
static std::uintptr_t sV9DumpedClumps[16] = {};
static int sV9DumpedClumpCount = 0;
static std::uintptr_t sV9DumpedGeoms[64] = {};
static int sV9DumpedGeomCount = 0;

static bool sudahAdaPtrV9(const std::uintptr_t* arr, int count, std::uintptr_t clean)
{
    for (int i = 0; i < count; ++i)
    {
        if (arr[i] == clean) return true;
    }
    return false;
}

static bool isHeapTagB4V9(std::uint64_t raw, std::uintptr_t* outClean)
{
    if (((raw >> 56) & 0xFFULL) != 0xB4ULL) return false;
    const std::uintptr_t clean = stripTbiPtr(static_cast<std::uintptr_t>(raw));
    if (clean < 0x10000000ULL || clean >= 0x8000000000ULL || (clean & 3u) != 0u) return false;
    if (outClean != nullptr) *outClean = clean;
    return true;
}

static void appendCleanAsciiV9(StackBuf& sb, const unsigned char* buf, std::size_t maxLen)
{
    for (std::size_t i = 0; i < maxLen && buf[i] != 0; ++i)
    {
        unsigned char c = buf[i];
        sb.addChar((c >= 32 && c <= 126) ? static_cast<char>(c) : '.');
    }
}

static void dumpHeapSubPtrsV9(const char* tag, std::uintptr_t baseClean, std::size_t scanLen,
                              const std::uintptr_t* excl, int exclCount, int maxDumps)
{
    if (baseClean <= 0x10000ULL || gPathReconCStr[0] == '\0') return;
    if (scanLen > 0x60u) scanLen = 0x60u;
    unsigned char buf[0x60] = {};
    if (!bacaMemAman(baseClean, buf, scanLen)) return;

    std::uintptr_t seen[4] = {};
    int seenCount = 0;
    int dumped = 0;

    for (std::size_t off = 0; off + 8u <= scanLen && dumped < maxDumps; off += 4u)
    {
        std::uint64_t raw = 0;
        std::memcpy(&raw, buf + off, 8);
        std::uintptr_t subClean = 0;
        if (!isHeapTagB4V9(raw, &subClean)) continue;
        if (subClean == baseClean) continue;
        if (sudahAdaPtrV9(excl, exclCount, subClean)) continue;
        if (sudahAdaPtrV9(seen, seenCount, subClean)) continue;

        unsigned char probe[16] = {};
        if (!bacaMemAman(subClean, probe, sizeof(probe))) continue;

        if (seenCount < 4) seen[seenCount++] = subClean;
        char lbl[96];
        StackBuf sb(lbl, sizeof(lbl));
        sb.addStr("V9_SUB_");
        sb.addStr(tag);
        sb.addStr("+0x");
        sb.addHex64(static_cast<std::uint64_t>(off), false);
        dumpHexKePathV8(gPathReconCStr, sb.buf, subClean, 0x100u);
        ++dumped;
    }
}

static void tulisMatSummaryV9(const char* tag, std::uintptr_t matArr, std::uint32_t nMats, bool dumpFirstTwo)
{
    if (matArr <= 0x10000ULL || (matArr & 7u) != 0u || nMats == 0u) return;
    const std::uint32_t limit = (nMats > 16u) ? 16u : nMats;

    char hdr[160];
    StackBuf hsb(hdr, sizeof(hdr));
    hsb.addStr("[V9_MATS] ");
    hsb.addStr(tag);
    hsb.addStr(" matArr=");
    hsb.addHex64(matArr);
    hsb.addStr(" nMats=");
    hsb.addU64(nMats);
    tulisReconRawLine(hsb.buf, false, false);

    for (std::uint32_t i = 0; i < limit; ++i)
    {
        std::uint64_t matRaw = 0;
        if (!bacaMemAman(matArr + static_cast<std::uintptr_t>(i) * 8u, &matRaw, 8)) break;
        const std::uintptr_t matClean = stripTbiPtr(static_cast<std::uintptr_t>(matRaw));
        if (matClean <= 0x10000ULL || (matClean & 7u) != 0u)
        {
            char line[96];
            StackBuf sb(line, sizeof(line));
            sb.addStr(" M[");
            sb.addU64(i);
            sb.addStr("] NULL/BAD=");
            sb.addHex64(matClean);
            tulisReconRawLine(sb.buf, false, false);
            continue;
        }

        unsigned char mb[0x80] = {};
        if (!bacaMemAman(matClean, mb, sizeof(mb))) continue;

        std::uint64_t texRaw = 0;
        std::uint16_t refCnt = 0;
        std::memcpy(&texRaw, mb + 0x00, 8);
        std::memcpy(&refCnt, mb + 0x24, 2);
        const std::uintptr_t texClean = stripTbiPtr(static_cast<std::uintptr_t>(texRaw));

        bool extNz = false;
        for (std::size_t k = 0x28u; k < sizeof(mb); ++k)
        {
            if (mb[k] != 0u) { extNz = true; break; }
        }

        char line[360];
        StackBuf sb(line, sizeof(line));
        sb.addStr(" M[");
        sb.addU64(i);
        sb.addStr("] mat=");
        sb.addHex64(matClean);
        sb.addStr(" col=");
        sb.addBytesHex(mb + 0x08, 4, false);
        sb.addStr(" surf=");
        sb.addBytesHex(mb + 0x18, 12, false);
        sb.addStr(" ref=");
        sb.addU64(refCnt);
        sb.addStr(" extNZ=");
        sb.addU64(extNz ? 1u : 0u);
        sb.addStr(" tex=");
        sb.addHex64(texClean);

        if (texClean > 0x10000ULL && (texClean & 7u) == 0u)
        {
            unsigned char tb[0x60] = {};
            if (bacaMemAman(texClean, tb, sizeof(tb)))
            {
                sb.addStr(" n=\"");
                appendCleanAsciiV9(sb, tb + 0x20, 32);
                sb.addStr("\" m=\"");
                appendCleanAsciiV9(sb, tb + 0x40, 32);
                sb.addChar('"');
            }
        }
        tulisReconRawLine(sb.buf, false, false);

        if ((dumpFirstTwo && i < 2u) || extNz)
        {
            char mlbl[64];
            StackBuf msb(mlbl, sizeof(mlbl));
            msb.addStr("V9_MAT_");
            msb.addStr(tag);
            msb.addChar('_');
            msb.addU64(i);
            dumpHexKePathV8(gPathReconCStr, msb.buf, matClean, 0x80u);

            if (dumpFirstTwo && i == 1u && texClean > 0x10000ULL && (texClean & 7u) == 0u)
            {
                char tlbl[64];
                StackBuf tsb(tlbl, sizeof(tlbl));
                tsb.addStr("V9_TEX_");
                tsb.addStr(tag);
                tsb.addStr("_1");
                dumpHexKePathV8(gPathReconCStr, tsb.buf, texClean, 0x80u);
            }
            if (extNz) dumpFirstTwo = false;
        }
    }
}

static void dumpOneGeomV9(const char* tag, std::uintptr_t geomClean, std::size_t vbLen, bool isPrimary)
{
    if (geomClean <= 0x10000ULL || (geomClean & 7u) != 0u) return;
    if (sudahAdaPtrV9(sV9DumpedGeoms, sV9DumpedGeomCount, geomClean)) return;
    if (sV9DumpedGeomCount < 64) sV9DumpedGeoms[sV9DumpedGeomCount++] = geomClean;

    unsigned char gb[0xB0] = {};
    if (!bacaMemAman(geomClean, gb, sizeof(gb))) return;

    std::uint32_t gFlags = 0, nTri = 0, nVert = 0, nMats = 0;
    std::uint64_t matArrRaw = 0, mrpRaw = 0, mshRaw = 0, repRaw = 0, extA0Raw = 0;
    std::memcpy(&gFlags, gb + 0x10, 4);
    std::memcpy(&nTri, gb + 0x18, 4);
    std::memcpy(&nVert, gb + 0x1C, 4);
    std::memcpy(&matArrRaw, gb + 0x28, 8);
    std::memcpy(&nMats, gb + 0x30, 4);
    std::memcpy(&mrpRaw, gb + 0x88, 8);
    std::memcpy(&mshRaw, gb + 0x90, 8);
    std::memcpy(&repRaw, gb + 0x98, 8);
    std::memcpy(&extA0Raw, gb + 0xA0, 8);

    const std::uintptr_t matArr = stripTbiPtr(static_cast<std::uintptr_t>(matArrRaw));
    const std::uintptr_t mrp = stripTbiPtr(static_cast<std::uintptr_t>(mrpRaw));
    const std::uintptr_t msh = stripTbiPtr(static_cast<std::uintptr_t>(mshRaw));
    const std::uintptr_t rep = stripTbiPtr(static_cast<std::uintptr_t>(repRaw));
    const std::uintptr_t extA0 = stripTbiPtr(static_cast<std::uintptr_t>(extA0Raw));

    char hdr[320];
    StackBuf hsb(hdr, sizeof(hdr));
    hsb.addStr("\n[V9_GEOM_DUMP] ");
    hsb.addStr(tag);
    hsb.addStr(" g=");
    hsb.addHex64(geomClean);
    hsb.addStr(" gf=");
    hsb.addHex64(gFlags);
    hsb.addStr(" tri=");
    hsb.addU64(nTri);
    hsb.addStr(" v=");
    hsb.addU64(nVert);
    hsb.addStr(" mat=");
    hsb.addU64(nMats);
    hsb.addStr(" rep=");
    hsb.addHex64(rep);
    tulisReconRawLine(hsb.buf, false, true);

    char lbl[96];
    {
        StackBuf sb(lbl, sizeof(lbl));
        sb.addStr("V9_GEOM_");
        sb.addStr(tag);
        dumpHexKePathV8(gPathReconCStr, sb.buf, geomClean, 0xB0u);
    }

    if (extA0 > 0x10000ULL && (extA0 & 7u) == 0u)
    {
        StackBuf sb(lbl, sizeof(lbl));
        sb.addStr("V9_EXTA0_");
        sb.addStr(tag);
        dumpHexKePathV8(gPathReconCStr, sb.buf, extA0, 0x80u);
    }

    std::uintptr_t vbPtr = 0, ibPtr = 0, msh10 = 0;
    if (msh > 0x10000ULL && (msh & 7u) == 0u)
    {
        std::uint64_t m10Raw = 0;
        if (bacaMemAman(msh + 0x10u, &m10Raw, 8))
            msh10 = stripTbiPtr(static_cast<std::uintptr_t>(m10Raw));

        if (!isPrimary)
        {
            StackBuf sb(lbl, sizeof(lbl));
            sb.addStr("V9_MSH_");
            sb.addStr(tag);
            dumpHexKePathV8(gPathReconCStr, sb.buf, msh, (nMats > 4u) ? 0x100u : 0x80u);
        }
    }

    if (mrp > 0x10000ULL && (mrp & 7u) == 0u)
    {
        StackBuf sb(lbl, sizeof(lbl));
        sb.addStr("V9_MRP_");
        sb.addStr(tag);
        dumpHexKePathV8(gPathReconCStr, sb.buf, mrp, 0x100u);

        unsigned char mb[0x40] = {};
        if (bacaMemAman(mrp, mb, sizeof(mb)))
        {
            std::uint32_t mSz = 0, mCnt = 0, mStr = 0, mFlg = 0;
            std::uint64_t vbRaw = 0, ibRaw = 0;
            std::memcpy(&mSz, mb + 0x20, 4);
            std::memcpy(&mCnt, mb + 0x24, 4);
            std::memcpy(&mStr, mb + 0x28, 4);
            std::memcpy(&mFlg, mb + 0x2C, 4);
            std::memcpy(&vbRaw, mb + 0x30, 8);
            std::memcpy(&ibRaw, mb + 0x38, 8);
            vbPtr = stripTbiPtr(static_cast<std::uintptr_t>(vbRaw));
            ibPtr = stripTbiPtr(static_cast<std::uintptr_t>(ibRaw));

            char mline[240];
            StackBuf msb(mline, sizeof(mline));
            msb.addStr("[V9_MRP_HDR] ");
            msb.addStr(tag);
            msb.addStr(" sz=");
            msb.addU64(mSz);
            msb.addStr(" cnt=");
            msb.addU64(mCnt);
            msb.addStr(" str=");
            msb.addU64(mStr);
            msb.addStr(" flg=");
            msb.addU64(mFlg);
            msb.addStr(" vb=");
            msb.addHex64(vbPtr);
            msb.addStr(" ib=");
            msb.addHex64(ibPtr);
            msb.addStr(" msh10=");
            msb.addHex64(msh10);
            tulisReconRawLine(msb.buf, false, false);

            const std::uintptr_t excl[8] = { geomClean, mrp, msh, rep, matArr, vbPtr, ibPtr, extA0 };

            if (vbPtr > 0x10000ULL && (vbPtr & 3u) == 0u)
            {
                StackBuf vsb(lbl, sizeof(lbl));
                vsb.addStr("V9_VB_");
                vsb.addStr(tag);
                dumpHexKePathV8(gPathReconCStr, vsb.buf, vbPtr, vbLen);

                std::uint64_t vbFirst8 = 0;
                if (bacaMemAman(vbPtr, &vbFirst8, 8) && isHeapTagB4V9(vbFirst8, nullptr))
                {
                    char stag[32];
                    StackBuf ssb(stag, sizeof(stag));
                    ssb.addStr("VB_");
                    ssb.addStr(tag);
                    dumpHeapSubPtrsV9(ssb.buf, vbPtr, 0x40u, excl, 8, 2);
                }
            }

            if (ibPtr > 0x10000ULL && (ibPtr & 3u) == 0u)
            {
                StackBuf isb(lbl, sizeof(lbl));
                isb.addStr("V9_IB_");
                isb.addStr(tag);
                dumpHexKePathV8(gPathReconCStr, isb.buf, ibPtr, 0x100u);

                char stag[32];
                StackBuf ssb(stag, sizeof(stag));
                ssb.addStr("IB_");
                ssb.addStr(tag);
                dumpHeapSubPtrsV9(ssb.buf, ibPtr, 0x60u, excl, 8, 3);
            }
        }
    }

    if (msh10 > 0x10000ULL && msh10 != ibPtr && (msh10 & 3u) == 0u)
    {
        StackBuf sb(lbl, sizeof(lbl));
        sb.addStr("V9_MSH10_");
        sb.addStr(tag);
        dumpHexKePathV8(gPathReconCStr, sb.buf, msh10, 0x100u);
    }

    tulisMatSummaryV9(tag, matArr, nMats, isPrimary);
}

static void dumpFrameNamesV9(std::uintptr_t clumpClean, int atomCount)
{
    std::uint64_t rootRaw64 = 0;
    if (!bacaMemAman(clumpClean + 0x08u, &rootRaw64, 8)) return;
    const std::uintptr_t rootRaw = static_cast<std::uintptr_t>(rootRaw64);
    const std::uintptr_t rootClean = stripTbiPtr(rootRaw);
    if (rootClean <= 0x10000ULL || (rootClean & 7u) != 0u) return;

    unsigned char fbuf[0xC8] = {};
    if (!bacaMemAman(rootClean, fbuf, sizeof(fbuf)) || fbuf[0] != 0u)
    {
        tulisReconRawLine("[V9_FRAME_NAMES] rootFrame tidak valid.", false, false);
        return;
    }
    std::uint64_t rootCheck64 = 0;
    std::memcpy(&rootCheck64, fbuf + 0xC0, 8);
    if (stripTbiPtr(static_cast<std::uintptr_t>(rootCheck64)) != rootClean)
    {
        tulisReconRawLine("[V9_FRAME_NAMES] rootCheck mismatch.", false, false);
        return;
    }

    int qCount = 0;
    sV9QueueRaw[qCount] = rootRaw;
    sV9Parents[qCount] = -1;
    ++qCount;

    for (int i = 0; i < qCount && qCount < 512; ++i)
    {
        const std::uintptr_t curClean = stripTbiPtr(sV9QueueRaw[i]);
        unsigned char cb[0xC8] = {};
        if (!bacaMemAman(curClean, cb, sizeof(cb)) || cb[0] != 0u) break;

        std::uint64_t childRaw64 = 0, curRoot64 = 0;
        std::memcpy(&childRaw64, cb + 0xB0, 8);
        std::memcpy(&curRoot64, cb + 0xC0, 8);
        if (stripTbiPtr(static_cast<std::uintptr_t>(curRoot64)) != rootClean) break;

        std::uintptr_t childRaw = static_cast<std::uintptr_t>(childRaw64);
        std::uintptr_t childClean = stripTbiPtr(childRaw);
        int sibGuard = 0;
        while (childClean > 0x10000ULL && (childClean & 7u) == 0u && sibGuard++ < 128 && qCount < 512)
        {
            unsigned char sb[0xC8] = {};
            if (!bacaMemAman(childClean, sb, sizeof(sb)) || sb[0] != 0u) break;
            std::uint64_t sRoot64 = 0, sNext64 = 0;
            std::memcpy(&sRoot64, sb + 0xC0, 8);
            std::memcpy(&sNext64, sb + 0xB8, 8);
            if (stripTbiPtr(static_cast<std::uintptr_t>(sRoot64)) != rootClean) break;

            bool dup = false;
            for (int q = 0; q < qCount; ++q)
            {
                if (stripTbiPtr(sV9QueueRaw[q]) == childClean) { dup = true; break; }
            }
            if (dup) break;

            sV9QueueRaw[qCount] = childRaw;
            sV9Parents[qCount] = static_cast<std::int32_t>(i);
            ++qCount;
            childRaw = static_cast<std::uintptr_t>(sNext64);
            childClean = stripTbiPtr(childRaw);
        }
    }

    {
        char hdr[160];
        StackBuf sb(hdr, sizeof(hdr));
        sb.addStr("\n[V9_FRAME_NAMES] clump=");
        sb.addHex64(clumpClean);
        sb.addStr(" root=");
        sb.addHex64(rootClean);
        sb.addStr(" count=");
        sb.addI64(qCount);
        tulisReconRawLine(sb.buf, false, true);
    }

    for (int i = 0; i < qCount; ++i)
    {
        const std::uintptr_t frRaw = sV9QueueRaw[i];
        const std::uintptr_t frClean = stripTbiPtr(frRaw);
        const char* volatile pNode = nullptr;
        const char* volatile pAnim = nullptr;

        if (gFnGetFrameNodeName != nullptr)
        {
            pasangGuardSinyal("V9_NodeName");
            if (sigsetjmp(sGuardEnv, 1) == 0)
            {
                pNode = gFnGetFrameNodeName(reinterpret_cast<void*>(frRaw));
                lepasGuardSinyal();
            }
            else
            {
                lepasGuardSinyal();
                logFaultZeroMalloc();
                pNode = nullptr;
            }
        }

        if (gFnRpAnimFrameGetName != nullptr)
        {
            pasangGuardSinyal("V9_AnimName");
            if (sigsetjmp(sGuardEnv, 1) == 0)
            {
                pAnim = gFnRpAnimFrameGetName(reinterpret_cast<void*>(frRaw));
                lepasGuardSinyal();
            }
            else
            {
                lepasGuardSinyal();
                logFaultZeroMalloc();
                pAnim = nullptr;
            }
        }

        std::string sNode, sAnim;
        std::uintptr_t nodePtrClean = stripTbiPtr(reinterpret_cast<std::uintptr_t>(const_cast<char*>(pNode)));
        std::uintptr_t animPtrClean = stripTbiPtr(reinterpret_cast<std::uintptr_t>(const_cast<char*>(pAnim)));
        if (nodePtrClean > 0x10000ULL) bacaCStrAman(nodePtrClean, &sNode, 48);
        if (animPtrClean > 0x10000ULL) bacaCStrAman(animPtrClean, &sAnim, 48);

        char line[420];
        StackBuf sb(line, sizeof(line));
        sb.addStr(" F[");
        sb.addI64(i);
        sb.addStr("] par=");
        sb.addI64(sV9Parents[i]);
        sb.addStr(" fr=");
        sb.addHex64(frClean);
        sb.addStr(" node=\"");
        for (std::size_t k = 0; k < sNode.size(); ++k)
        {
            unsigned char c = static_cast<unsigned char>(sNode[k]);
            sb.addChar((c >= 32 && c <= 126) ? static_cast<char>(c) : '.');
        }
        sb.addChar('"');
        if (nodePtrClean >= frClean && nodePtrClean < frClean + 0x400u)
        {
            sb.addStr("(+");
            sb.addHex64(static_cast<std::uint64_t>(nodePtrClean - frClean));
            sb.addChar(')');
        }
        if (!sAnim.empty() && sAnim != sNode)
        {
            sb.addStr(" anim=\"");
            for (std::size_t k = 0; k < sAnim.size(); ++k)
            {
                unsigned char c = static_cast<unsigned char>(sAnim[k]);
                sb.addChar((c >= 32 && c <= 126) ? static_cast<char>(c) : '.');
            }
            sb.addChar('"');
        }

        sb.addStr(" at=[");
        int hitAt = 0;
        for (int a = 0; a < atomCount; ++a)
        {
            if (sV9Atoms[a].frame == frClean)
            {
                if (hitAt > 0) sb.addChar(',');
                sb.addI64(a);
                ++hitAt;
            }
        }
        if (hitAt == 0) sb.addChar('-');
        sb.addChar(']');
        tulisReconRawLine(sb.buf, false, false);
    }

    if (qCount > 1)
        dumpHexKePathV8(gPathReconCStr, "V9_RwFrame[1]", sV9QueueRaw[1], 0x100u);
    if (qCount > 2)
        dumpHexKePathV8(gPathReconCStr, "V9_RwFrame[2]", sV9QueueRaw[2], 0x100u);
}

static void dumpNativeV9(std::uintptr_t clumpClean)
{
    if (clumpClean <= 0x10000ULL || gPathReconCStr[0] == '\0') return;
    if (sudahAdaPtrV9(sV9DumpedClumps, sV9DumpedClumpCount, clumpClean))
    {
        tulisLogRawLine("V9_DUMP dilewati (clump sudah didump di sesi ini).", false, false);
        return;
    }
    if (sV9DumpedClumpCount < 16) sV9DumpedClumps[sV9DumpedClumpCount++] = clumpClean;

    const std::uintptr_t rootLink = clumpClean + 0x10u;
    std::uint64_t curRaw = 0;
    if (!bacaMemAman(rootLink, &curRaw, 8)) return;
    std::uintptr_t cur = stripTbiPtr(static_cast<std::uintptr_t>(curRaw));

    int count = 0;
    std::uintptr_t visited[512] = {};
    while (cur != 0 && cur != rootLink && count < 512)
    {
        if (cur <= 0x60ULL || (cur & 7u) != 0u) break;
        if (sudahAdaPtrV9(visited, count, cur)) break;
        visited[count] = cur;

        const std::uintptr_t at = cur - 0x60u;
        unsigned char ab[0x70] = {};
        if (!bacaMemAman(at, ab, sizeof(ab))) break;

        std::uint64_t frRaw = 0, gRaw = 0, nNextRaw = 0;
        std::memcpy(&frRaw, ab + 0x08, 8);
        std::memcpy(&gRaw, ab + 0x30, 8);
        std::memcpy(&nNextRaw, ab + 0x60, 8);

        V9AtomEntry& e = sV9Atoms[count];
        e.at = at;
        e.frame = stripTbiPtr(static_cast<std::uintptr_t>(frRaw));
        e.geom = stripTbiPtr(static_cast<std::uintptr_t>(gRaw));
        e.gFlags = 0;
        e.nTri = 0;
        e.nVert = 0;
        e.nMats = 0;
        e.rep = 0;

        if (e.geom > 0x10000ULL && (e.geom & 7u) == 0u)
        {
            unsigned char gb[0xA0] = {};
            if (bacaMemAman(e.geom, gb, sizeof(gb)))
            {
                std::uint64_t repRaw = 0;
                std::memcpy(&e.gFlags, gb + 0x10, 4);
                std::memcpy(&e.nTri, gb + 0x18, 4);
                std::memcpy(&e.nVert, gb + 0x1C, 4);
                std::memcpy(&e.nMats, gb + 0x30, 4);
                std::memcpy(&repRaw, gb + 0x98, 8);
                e.rep = stripTbiPtr(static_cast<std::uintptr_t>(repRaw));
            }
        }
        ++count;
        cur = stripTbiPtr(static_cast<std::uintptr_t>(nNextRaw));
    }

    char tblHdr[160];
    StackBuf thsb(tblHdr, sizeof(tblHdr));
    thsb.addStr("\n=== [V9_DIAG] clump=");
    thsb.addHex64(clumpClean);
    thsb.addStr(" atomics=");
    thsb.addI64(count);
    thsb.addStr(" ===");
    tulisReconRawLine(thsb.buf, false, true);

    tulisReconRawLine("[V9_GEOM_TABLE]", false, false);
    for (int i = 0; i < count; ++i)
    {
        const V9AtomEntry& e = sV9Atoms[i];
        std::uint32_t mSz = 0, mCnt = 0, mStr = 0, mFlg = 0;
        std::uintptr_t mrp = 0, vbPtr = 0, ibPtr = 0, msh = 0, msh10 = 0;
        if (e.geom > 0x10000ULL && (e.geom & 7u) == 0u)
        {
            std::uint64_t mrpRaw = 0, mshRaw = 0;
            if (bacaMemAman(e.geom + 0x88u, &mrpRaw, 8))
            {
                mrp = stripTbiPtr(static_cast<std::uintptr_t>(mrpRaw));
                if (mrp > 0x10000ULL && (mrp & 7u) == 0u)
                {
                    unsigned char mb[0x40] = {};
                    if (bacaMemAman(mrp, mb, sizeof(mb)))
                    {
                        std::uint64_t vbRaw = 0, ibRaw = 0;
                        std::memcpy(&mSz, mb + 0x20, 4);
                        std::memcpy(&mCnt, mb + 0x24, 4);
                        std::memcpy(&mStr, mb + 0x28, 4);
                        std::memcpy(&mFlg, mb + 0x2C, 4);
                        std::memcpy(&vbRaw, mb + 0x30, 8);
                        std::memcpy(&ibRaw, mb + 0x38, 8);
                        vbPtr = stripTbiPtr(static_cast<std::uintptr_t>(vbRaw));
                        ibPtr = stripTbiPtr(static_cast<std::uintptr_t>(ibRaw));
                    }
                }
            }
            if (bacaMemAman(e.geom + 0x90u, &mshRaw, 8))
            {
                msh = stripTbiPtr(static_cast<std::uintptr_t>(mshRaw));
                if (msh > 0x10000ULL && (msh & 7u) == 0u)
                {
                    std::uint64_t m10Raw = 0;
                    if (bacaMemAman(msh + 0x10u, &m10Raw, 8))
                        msh10 = stripTbiPtr(static_cast<std::uintptr_t>(m10Raw));
                }
            }
        }

        volatile std::uint32_t pipeId = 0xFFFFFFFFu;
        if (i < 4 && gFnGetPipelineID != nullptr)
        {
            pasangGuardSinyal("V9_PipeId");
            if (sigsetjmp(sGuardEnv, 1) == 0)
            {
                pipeId = gFnGetPipelineID(reinterpret_cast<void*>(e.at));
                lepasGuardSinyal();
            }
            else
            {
                lepasGuardSinyal();
                logFaultZeroMalloc();
            }
        }

        char line[384];
        StackBuf sb(line, sizeof(line));
        sb.addStr(" G[");
        sb.addI64(i);
        sb.addStr("] gf=");
        sb.addHex64(e.gFlags);
        sb.addStr(" t=");
        sb.addU64(e.nTri);
        sb.addStr(" v=");
        sb.addU64(e.nVert);
        sb.addStr(" m=");
        sb.addU64(e.nMats);
        sb.addStr(" rep=");
        sb.addI64(e.rep != 0 ? 1 : 0);
        sb.addStr(" mrpSz=");
        sb.addU64(mSz);
        sb.addStr(" cnt=");
        sb.addU64(mCnt);
        sb.addStr(" str=");
        sb.addU64(mStr);
        sb.addStr(" flg=");
        sb.addU64(mFlg);
        sb.addStr(" vb=");
        sb.addHex64(vbPtr);
        sb.addStr(" ib=");
        sb.addHex64(ibPtr);
        if (msh10 != ibPtr)
        {
            sb.addStr(" m10=");
            sb.addHex64(msh10);
        }
        if (i < 4)
        {
            sb.addStr(" pipe=");
            sb.addHex64(pipeId);
        }
        tulisReconRawLine(sb.buf, false, false);
    }

    int idxPrimary = (count > 0) ? 0 : -1;
    int idxRep0 = -1;
    int idxFlag800 = -1;
    int idxNonStrip = -1;

    for (int i = 0; i < count; ++i)
    {
        const V9AtomEntry& e = sV9Atoms[i];
        if (e.geom <= 0x10000ULL) continue;
        if (idxRep0 < 0 && e.rep == 0 && i != idxPrimary)
            idxRep0 = i;
        if (idxFlag800 < 0 && (e.gFlags & 0x00000800u) != 0u && i != idxPrimary && i != idxRep0)
            idxFlag800 = i;
        if (idxNonStrip < 0 && (e.gFlags & 0x00000001u) == 0u && i != idxPrimary && i != idxRep0 && i != idxFlag800)
            idxNonStrip = i;
    }

    if (idxPrimary >= 0) dumpOneGeomV9("PRIMARY", sV9Atoms[idxPrimary].geom, 0x180u, true);
    if (idxRep0 >= 0) dumpOneGeomV9("REP0", sV9Atoms[idxRep0].geom, 0x100u, false);
    if (idxFlag800 >= 0) dumpOneGeomV9("F800", sV9Atoms[idxFlag800].geom, 0x100u, false);
    if (idxNonStrip >= 0) dumpOneGeomV9("TRILIST", sV9Atoms[idxNonStrip].geom, 0x100u, false);

    dumpFrameNamesV9(clumpClean, count);

    char done[160];
    StackBuf dsb(done, sizeof(done));
    dsb.addStr("V9_DUMP selesai clump=");
    dsb.addHex64(clumpClean);
    dsb.addStr(" p=");
    dsb.addI64(idxPrimary);
    dsb.addStr(" r0=");
    dsb.addI64(idxRep0);
    dsb.addStr(" f800=");
    dsb.addI64(idxFlag800);
    dsb.addStr(" tl=");
    dsb.addI64(idxNonStrip);
    tulisLogRawLine(dsb.buf, false, true);
    tulisReconRawLine("=== [V9_END] ===\n", false, true);
}
               
static bool jalankanClumpStreamWriteAman(std::uintptr_t clumpRaw,
                                         std::uintptr_t clumpClean,
                                         const std::string& rawFilePath,
                                         std::vector<std::uint8_t>* outRaw,
                                         bool* outDryRunOk,
                                         std::string* outErr)
{
    if (outDryRunOk != nullptr) *outDryRunOk = false;
    if (outRaw == nullptr) return false;
    outRaw->clear();

    if (!gCfg.dryRunStream && gFnRpClumpStreamWrite == nullptr)
    {
        if (outErr != nullptr) *outErr = "RpClumpStreamWrite tidak ditemukan.";
        return false;
    }

    int backend = gCfg.streamBackend;
    if (backend == 1)
    {
        if (gFnRwStreamOpen == nullptr)
        {
            if (outErr != nullptr) *outErr = "StreamBackend=1 butuh RwStreamOpen.";
            return false;
        }
    }
    else if (backend == 2)
    {
        if (gFnRwStreamInit == nullptr)
        {
            if (outErr != nullptr) *outErr = "StreamBackend=2 butuh _rwStreamInitialize.";
            return false;
        }
    }
    else
    {
        if (gFnRwStreamOpen == nullptr && gFnRwStreamInit == nullptr)
        {
            if (outErr != nullptr) *outErr = "RwStreamOpen/_rwStreamInitialize tidak ditemukan.";
            return false;
        }
    }

    constexpr std::size_t kMaxRawBytes = 32u * 1024u * 1024u;
    void* mapped = nullptr;
    if (backend != 1)
    {
        mapped = mmap(nullptr, kMaxRawBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapped == MAP_FAILED)
        {
            tulisLogRawLine("STREAM mmap GAGAL", false, true);
            if (outErr != nullptr) *outErr = "mmap buffer gagal.";
            return false;
        }
        resetMemStreamState(static_cast<unsigned char*>(mapped), kMaxRawBytes);
    }
    else
    {
        resetMemStreamState(nullptr, 0);
    }

    RwStreamCustom custom{};
    custom.sfnclose = memStreamClose;
    custom.sfnread = memStreamRead;
    custom.sfnwrite = memStreamWrite;
    custom.sfnskip = memStreamSkip;
    custom.data = &gMemSt;

    alignas(16) unsigned char localStreamBuf[512] = {};
    char rawPathCStr[512] = {};
    salinCStrAman(rawPathCStr, sizeof(rawPathCStr), rawFilePath.c_str());

    void* volatile stream = nullptr;
    volatile bool ownedByRw = false;
    volatile bool openFaulted = false;
    const char* openModeStr = "none";

    {
        char openMsg[220];
        StackBuf sb(openMsg, sizeof(openMsg));
        sb.addStr("STEP BEFORE STREAM_OPEN backend=");
        sb.addI64(backend);
        sb.addStr(" dryRun=");
        sb.addI64(gCfg.dryRunStream ? 1 : 0);
        if (backend == 1)
        {
            sb.addStr(" file=");
            sb.addStr(rawPathCStr);
        }
        tulisLogRawLine(sb.buf, false, true);
    }

    pasangGuardSinyal("STREAM_OPEN");
    if (sigsetjmp(sGuardEnv, 1) == 0)
    {
        if (backend == 1)
        {
            openModeStr = "RwStreamOpen(rwSTREAMFILENAME)";
            stream = gFnRwStreamOpen(rwSTREAMFILENAME, rwSTREAMWRITE, rawPathCStr);
            ownedByRw = (stream != nullptr);
        }
        else if (backend == 2)
        {
            openModeStr = "_rwStreamInitialize(stack512)";
            stream = gFnRwStreamInit(localStreamBuf, 0, rwSTREAMCUSTOM, rwSTREAMWRITE, &custom);
            ownedByRw = false;
        }
        else
        {
            if (gFnRwStreamOpen != nullptr && gFnRwStreamClose != nullptr)
            {
                openModeStr = "RwStreamOpen(rwSTREAMCUSTOM)";
                stream = gFnRwStreamOpen(rwSTREAMCUSTOM, rwSTREAMWRITE, &custom);
                ownedByRw = (stream != nullptr);
            }
            else if (gFnRwStreamInit != nullptr)
            {
                openModeStr = "_rwStreamInitialize(fallback512)";
                stream = gFnRwStreamInit(localStreamBuf, 0, rwSTREAMCUSTOM, rwSTREAMWRITE, &custom);
                ownedByRw = false;
            }
            else
            {
                openModeStr = "RwStreamOpen(custom_no_close)";
                stream = gFnRwStreamOpen(rwSTREAMCUSTOM, rwSTREAMWRITE, &custom);
                ownedByRw = false;
            }
        }
        lepasGuardSinyal();
    }
    else
    {
        lepasGuardSinyal();
        openFaulted = true;
        logFaultZeroMalloc();
    }

    {
        char afterOpen[240];
        StackBuf sb(afterOpen, sizeof(afterOpen));
        sb.addStr("STEP AFTER STREAM_OPEN via=");
        sb.addStr(openModeStr);
        sb.addStr(" streamRaw=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(stream));
        sb.addStr(" ownedByRw=");
        sb.addI64(ownedByRw ? 1 : 0);
        sb.addStr(" fault=");
        sb.addI64(openFaulted ? 1 : 0);
        tulisLogRawLine(sb.buf, false, true);
    }

    if (openFaulted || stream == nullptr)
    {
        if (mapped != nullptr) munmap(mapped, kMaxRawBytes);
        if (outErr != nullptr)
            *outErr = openFaulted ? "SIGSEGV/SIGBUS saat STREAM_OPEN (v0.8)." : "STREAM_OPEN mengembalikan NULL (v0.8).";
        return false;
    } 
        dumpStreamStructV8(stream, (backend != 1) ? &custom : nullptr);


    // Mode DryRunStream=1: uji buka -> tulis 4 byte dummy -> tutup tanpa RpClumpStreamWrite
    if (gCfg.dryRunStream)
    {
        static const unsigned char kDummy4[4] = { 'D', 'F', 'F', 'T' };
        void* volatile dryRet = nullptr;
        volatile bool dryFault = false;
        volatile bool dipakaiRwWrite = false;

        tulisLogRawLine("STEP BEFORE DRYRUN_WRITE", false, true);
        pasangGuardSinyal("DRYRUN_WRITE");
        if (sigsetjmp(sGuardEnv, 1) == 0)
        {
            if (gFnRwStreamWrite != nullptr)
            {
                dipakaiRwWrite = true;
                dryRet = gFnRwStreamWrite(stream, kDummy4, 4);
            }
            else if (backend != 1)
            {
                dryRet = (memStreamWrite(&gMemSt, kDummy4, 4) != 0) ? stream : nullptr;
            }
            lepasGuardSinyal();
        }
        else
        {
            lepasGuardSinyal();
            dryFault = true;
            logFaultZeroMalloc();
        }

        {
            char dmsg[220];
            StackBuf sb(dmsg, sizeof(dmsg));
            sb.addStr("STEP AFTER DRYRUN_WRITE rwWrite=");
            sb.addI64(dipakaiRwWrite ? 1 : 0);
            sb.addStr(" retRaw=");
            sb.addHex64(reinterpret_cast<std::uintptr_t>(dryRet));
            sb.addStr(" fault=");
            sb.addI64(dryFault ? 1 : 0);
            sb.addStr(" memPos=");
            sb.addU64(gMemSt.pos);
            tulisLogRawLine(sb.buf, false, true);
        }

        if (ownedByRw && gFnRwStreamClose != nullptr)
        {
            tulisLogRawLine("STEP BEFORE RwStreamClose (DRYRUN)", false, true);
            volatile std::int32_t closeRet = -1;
            volatile bool closeFault = false;
            pasangGuardSinyal("DRYRUN_CLOSE");
            if (sigsetjmp(sGuardEnv, 1) == 0)
            {
                closeRet = gFnRwStreamClose(stream, nullptr);
                lepasGuardSinyal();
            }
            else
            {
                lepasGuardSinyal();
                closeFault = true;
                logFaultZeroMalloc();
            }
            char cmsg[128];
            StackBuf sb(cmsg, sizeof(cmsg));
            sb.addStr("STEP AFTER RwStreamClose (DRYRUN) ret=");
            sb.addI64(closeRet);
            sb.addStr(" fault=");
            sb.addI64(closeFault ? 1 : 0);
            tulisLogRawLine(sb.buf, false, true);
        }

        if (mapped != nullptr) munmap(mapped, kMaxRawBytes);
        if (dryFault)
        {
            if (outErr != nullptr) *outErr = "SIGSEGV/SIGBUS saat DRYRUN_WRITE.";
            return false;
        }
        if (outDryRunOk != nullptr) *outDryRunOk = true;
        return true;
    }
    // Pre-flight dump v0.8 (sebelum watchdog diaktifkan agar I/O tidak memakan batas 1500 ms)
    if (gCfg.preFlightDump)
    {
        if (gCfg.dumpOpcodes)
            dumpOpcodesV8();
        else if (gFnRpClumpStreamWrite != nullptr)
            dumpHexAmanV4("OPCODE RpClumpStreamWrite", reinterpret_cast<std::uintptr_t>(gFnRpClumpStreamWrite), 0x180);
        dumpNativeGeomV4(clumpClean);
        dumpNativeDetailV8(clumpClean);
        if (gCfg.dumpAllAtomics)
            dumpSemuaAtomicDanGeomV6(clumpClean);
        if (gCfg.dumpV9)
            dumpNativeV9(clumpClean);
    }    

    if (gCfg.dumpOnly)
    {
        tulisLogRawLine("DUMP_ONLY=1: melewati pemanggilan RpClumpStreamWrite.", false, true);
        if (ownedByRw && gFnRwStreamClose != nullptr)
        {
            pasangGuardSinyal("DUMP_ONLY_CLOSE");
            if (sigsetjmp(sGuardEnv, 1) == 0)
            {
                (void)gFnRwStreamClose(stream, nullptr);
                lepasGuardSinyal();
            }
            else
            {
                lepasGuardSinyal();
                logFaultZeroMalloc();
            }
        }
        if (mapped != nullptr) munmap(mapped, kMaxRawBytes);
        if (outErr != nullptr) *outErr = "DumpOnly=1 (diagnostik selesai tanpa freeze).";
        return false;
    }

    // Pemanggilan sebenarnya: RpClumpStreamWrite
    const bool wdReady = gWatchdogSigInstalled.load(std::memory_order_acquire);
    const pid_t mainTid = static_cast<pid_t>(syscall(SYS_gettid));
    const std::uint64_t wdSeq = gClumpWriteSeq.fetch_add(1u, std::memory_order_acq_rel) + 1u;

    if (clumpClean == 0 && clumpRaw != 0)
        clumpClean = stripTbiPtr(clumpRaw);

    {
        char bmsg[280];
        StackBuf sb(bmsg, sizeof(bmsg));
        sb.addStr("STEP BEFORE RpClumpStreamWrite clumpRaw=");
        sb.addHex64(clumpRaw);
        sb.addStr(" clean=");
        sb.addHex64(clumpClean);
        sb.addStr(" streamRaw=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(stream));
        sb.addStr(" wdReady=");
        sb.addI64(wdReady ? 1 : 0);
        sb.addStr(" tid=");
        sb.addI64(static_cast<std::int64_t>(mainTid));
        sb.addStr(" seq=");
        sb.addU64(wdSeq);
        tulisLogRawLine(sb.buf, false, true);
    }

    if (wdReady)
    {
        gMainTid.store(mainTid, std::memory_order_release);
        gInClumpWrite.store(true, std::memory_order_release);
        pthread_t wdThread{};
        if (pthread_create(&wdThread, nullptr, watchdogThreadFn,
                           reinterpret_cast<void*>(static_cast<std::uintptr_t>(wdSeq))) == 0)
        {
            pthread_detach(wdThread);
        }
        else
        {
            gInClumpWrite.store(false, std::memory_order_release);
            tulisLogRawLine("WATCHDOG pthread_create GAGAL", false, true);
        }
    }

    void* volatile writeRet = nullptr;
    volatile bool writeFaulted = false;
    volatile int savedWriteSig = 0;
    volatile int savedWriteSiCode = 0;
    volatile std::uintptr_t savedWriteFaultRaw = 0;
    volatile std::uint64_t savedWritePc = 0;
    volatile std::uint64_t savedWriteLr = 0;

    pasangGuardSinyal("RpClumpStreamWrite");
    if (sigsetjmp(sGuardEnv, 1) == 0)
    {
        writeRet = gFnRpClumpStreamWrite(reinterpret_cast<void*>(clumpRaw), stream);
        lepasGuardSinyal();
        gInClumpWrite.store(false, std::memory_order_release);
    }
    else
    {
        lepasGuardSinyal();
        gInClumpWrite.store(false, std::memory_order_release);
        writeFaulted = true;
        savedWriteSig = sCrashSnap.valid ? sCrashSnap.sig : sGuardSigNum;
        savedWriteSiCode = sCrashSnap.valid ? sCrashSnap.siCode : 0;
        savedWriteFaultRaw = sCrashSnap.valid ? sCrashSnap.faultAddrRaw : sGuardFaultAddr;
        savedWritePc = sCrashSnap.pc;
        savedWriteLr = sCrashSnap.lr;
        logFaultZeroMalloc();
    }

    {
        char amsg[200];
        StackBuf sb(amsg, sizeof(amsg));
        sb.addStr("STEP AFTER RpClumpStreamWrite retRaw=");
        sb.addHex64(reinterpret_cast<std::uintptr_t>(writeRet));
        sb.addStr(" fault=");
        sb.addI64(writeFaulted ? 1 : 0);
        tulisLogRawLine(sb.buf, false, true);
        if (backend != 1) logSnapshotMemStream("STREAM_AFTER_CLUMP_WRITE");
    }

    if (ownedByRw && gFnRwStreamClose != nullptr)
    {
        tulisLogRawLine("STEP BEFORE RwStreamClose", false, true);
        volatile std::int32_t closeRet = -1;
        volatile bool closeFaulted = false;
        pasangGuardSinyal("RwStreamClose");
        if (sigsetjmp(sGuardEnv, 1) == 0)
        {
            closeRet = gFnRwStreamClose(stream, nullptr);
            lepasGuardSinyal();
        }
        else
        {
            lepasGuardSinyal();
            closeFaulted = true;
            logFaultZeroMalloc();
        }
        char cmsg[140];
        StackBuf sb(cmsg, sizeof(cmsg));
        sb.addStr("STEP AFTER RwStreamClose ret=");
        sb.addI64(closeRet);
        sb.addStr(" fault=");
        sb.addI64(closeFaulted ? 1 : 0);
        tulisLogRawLine(sb.buf, false, true);
    }

    if (writeFaulted)
    {
        const std::uint64_t libBase = static_cast<std::uint64_t>(gLibGtasaBase.load(std::memory_order_acquire));
        const std::uint64_t pcClean = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(savedWritePc)));
        const std::uint64_t lrClean = static_cast<std::uint64_t>(stripTbiPtr(static_cast<std::uintptr_t>(savedWriteLr)));
        const std::uint64_t pcOff = (libBase != 0 && pcClean >= libBase && (pcClean - libBase) < 0x4000000ULL) ? (pcClean - libBase) : 0u;
        const std::uint64_t lrOff = (libBase != 0 && lrClean >= libBase && (lrClean - libBase) < 0x4000000ULL) ? (lrClean - libBase) : 0u;
        char tmp[240];
        std::snprintf(tmp, sizeof(tmp),
                      "SIG=%d(%s) saat RpClumpStreamWrite (pc=+0x%llX lr=+0x%llX fault=0x%llX tertulis=%zuB wCalls=%llu)",
                      static_cast<int>(savedWriteSig),
                      namaSiCodeV8(static_cast<int>(savedWriteSig), static_cast<int>(savedWriteSiCode)),
                      static_cast<unsigned long long>(pcOff),
                      static_cast<unsigned long long>(lrOff),
                      static_cast<unsigned long long>(stripTbiPtr(savedWriteFaultRaw)),
                      gMemSt.pos,
                      static_cast<unsigned long long>(gMemSt.writeCalls));
        if (outErr != nullptr) *outErr = tmp;
        if (mapped != nullptr) munmap(mapped, kMaxRawBytes);
        return false;
    }

    if (backend == 1)
    {
        if (writeRet == nullptr)
        {
            if (outErr != nullptr) *outErr = "RpClumpStreamWrite (rwSTREAMFILENAME) gagal (ret=NULL).";
            return false;
        }
        std::string readErr;
        if (!bacaFileBiner(rawPathCStr, kMaxRawBytes, outRaw, &readErr) || outRaw->size() < 12)
        {
            char tmp[160];
            std::snprintf(tmp, sizeof(tmp), "Baca balik raw file gagal (sz=%zuB, err=%s).",
                          outRaw->size(), readErr.c_str());
            if (outErr != nullptr) *outErr = tmp;
            return false;
        }
        if (!gCfg.simpanRaw)
            unlink(rawPathCStr);
        return true;
    }

    if (gMemSt.hitWriteLimit || gMemSt.hitSkipLimit || gMemSt.hitZeroWriteLimit || gMemSt.hitZeroSkipLimit)
    {
        char tmp[180];
        std::snprintf(tmp, sizeof(tmp), "Loop stream diputus (w=%llu s=%llu zW=%llu zS=%llu pos=%zuB).",
                      static_cast<unsigned long long>(gMemSt.writeCalls),
                      static_cast<unsigned long long>(gMemSt.skipCalls),
                      static_cast<unsigned long long>(gMemSt.zeroWriteCalls),
                      static_cast<unsigned long long>(gMemSt.zeroSkipCalls),
                      gMemSt.pos);
        if (outErr != nullptr) *outErr = tmp;
        munmap(mapped, kMaxRawBytes);
        return false;
    }

    if (gMemSt.overflow)
    {
        if (outErr != nullptr) *outErr = "Ukuran DFF melebihi batas buffer 32 MB.";
        munmap(mapped, kMaxRawBytes);
        return false;
    }

    if (writeRet == nullptr || gMemSt.pos < 12)
    {
        char tmp[160];
        std::snprintf(tmp, sizeof(tmp), "RpClumpStreamWrite gagal (ret=%p, tertulis=%zuB, wCalls=%llu).",
                      static_cast<void*>(writeRet), gMemSt.pos,
                      static_cast<unsigned long long>(gMemSt.writeCalls));
        if (outErr != nullptr) *outErr = tmp;
        munmap(mapped, kMaxRawBytes);
        return false;
    }

    outRaw->assign(gMemSt.data, gMemSt.data + gMemSt.pos);
    munmap(mapped, kMaxRawBytes);
    return true;
}

// =======================================================
// 10. RENDERWARE DFF SANITIZER & UNLOCKER (RW 3.6 / 0x1803FFFF)
// =======================================================
static constexpr std::uint32_t kRwVerGtasaPc     = 0x1803FFFFu;
static constexpr std::uint32_t RWID_STRUCT       = 0x0001u;
static constexpr std::uint32_t RWID_STRING       = 0x0002u;
static constexpr std::uint32_t RWID_EXTENSION    = 0x0003u;
static constexpr std::uint32_t RWID_CAMERA       = 0x0005u;
static constexpr std::uint32_t RWID_TEXTURE      = 0x0006u;
static constexpr std::uint32_t RWID_MATERIAL     = 0x0007u;
static constexpr std::uint32_t RWID_MATLIST      = 0x0008u;
static constexpr std::uint32_t RWID_FRAMELIST    = 0x000Eu;
static constexpr std::uint32_t RWID_GEOMETRY     = 0x000Fu;
static constexpr std::uint32_t RWID_CLUMP        = 0x0010u;
static constexpr std::uint32_t RWID_LIGHT        = 0x0012u;
static constexpr std::uint32_t RWID_ATOMIC       = 0x0014u;
static constexpr std::uint32_t RWID_GEOMLIST     = 0x001Au;
static constexpr std::uint32_t RWID_RIGHTTORENDER = 0x001Fu;
static constexpr std::uint32_t RWID_SKIN         = 0x0116u;
static constexpr std::uint32_t RWID_HANIM        = 0x011Eu;
static constexpr std::uint32_t RWID_USERDATA     = 0x011Fu;
static constexpr std::uint32_t RWID_MATFX        = 0x0120u;
static constexpr std::uint32_t RWID_ANISOT       = 0x0127u;
static constexpr std::uint32_t RWID_NORMALMAP    = 0x0134u;
static constexpr std::uint32_t RWID_UVANIM       = 0x0135u;
static constexpr std::uint32_t RWID_BINMESH      = 0x050Eu;
static constexpr std::uint32_t RWID_NATIVEDATA   = 0x0510u;
static constexpr std::uint32_t RWID_RS_PIPE      = 0x0253F2F3u;
static constexpr std::uint32_t RWID_RS_BREAK     = 0x0253F2F5u;
static constexpr std::uint32_t RWID_RS_SPEC      = 0x0253F2F6u;
static constexpr std::uint32_t RWID_RS_2DFX      = 0x0253F2F8u;
static constexpr std::uint32_t RWID_RS_EXTRAVC   = 0x0253F2F9u;
static constexpr std::uint32_t RWID_RS_COL       = 0x0253F2FAu;
static constexpr std::uint32_t RWID_RS_REFL      = 0x0253F2FCu;
static constexpr std::uint32_t RWID_RS_MESHEXT   = 0x0253F2FDu;
static constexpr std::uint32_t RWID_RS_NODENAME  = 0x0253F2FEu;

enum ExtCtx { EXT_CLUMP, EXT_FRAME, EXT_GEOM, EXT_MAT, EXT_TEX, EXT_ATOMIC, EXT_OTHER };

struct GeomInfoStat
{
    std::uint32_t format = 0;
    std::uint32_t numTris = 0;
    std::uint32_t numVerts = 0;
    std::uint32_t numMorphs = 0;
    std::uint32_t numUVs = 0;
    bool isNative = false;
    bool hasBinMesh = false;
    bool wasStrip = false;
    std::uint32_t binMeshCount = 0;
    std::uint32_t clampedIndices = 0;
    std::uint32_t degenRemoved = 0;
};

struct SanitizeStats
{
    std::uint32_t numFrames = 0;
    std::uint32_t nodeNamesKept = 0;
    std::uint32_t nodeNamesInjected = 0;
    std::uint32_t numAtomics = 0;
    std::uint32_t numMaterials = 0;
    std::uint32_t nativeGeomCount = 0;
    std::uint32_t binMeshConverted = 0;
    std::uint32_t degenTrisRemoved = 0;
    std::uint32_t strippedExtChunks = 0;
    std::uint32_t fixedNanFloats = 0;
    std::uint32_t clampedTriIndices = 0;
    std::uint32_t versionRestamped = 0;
    std::vector<GeomInfoStat> geoms;
    std::vector<std::string> frameNames;
    std::vector<std::string> texNames;
    std::vector<std::string> strippedLog;
    std::vector<std::string> warnings;
};

static inline std::uint32_t rdU32(const std::uint8_t* p) { std::uint32_t v = 0; std::memcpy(&v, p, 4); return v; }
static inline std::int32_t  rdI32(const std::uint8_t* p) { std::int32_t  v = 0; std::memcpy(&v, p, 4); return v; }
static inline std::uint16_t rdU16(const std::uint8_t* p) { std::uint16_t v = 0; std::memcpy(&v, p, 2); return v; }
static inline float         rdF32(const std::uint8_t* p) { float         v = 0; std::memcpy(&v, p, 4); return v; }

static inline void wrU32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(&v);
    out.insert(out.end(), p, p + 4);
}
static inline void putU32(std::uint8_t* p, std::uint32_t v) { std::memcpy(p, &v, 4); }
static inline void putU16(std::uint8_t* p, std::uint16_t v) { std::memcpy(p, &v, 2); }
static inline void putF32(std::uint8_t* p, float v)         { std::memcpy(p, &v, 4); }

static inline void emitChunk(std::vector<std::uint8_t>& out, std::uint32_t type,
                             std::uint32_t origVer, const std::uint8_t* payload,
                             std::size_t len, SanitizeStats& st)
{
    std::uint32_t ver = gCfg.stampRwVersion ? kRwVerGtasaPc : origVer;
    if (gCfg.stampRwVersion && origVer != kRwVerGtasaPc) ++st.versionRestamped;
    wrU32(out, type);
    wrU32(out, static_cast<std::uint32_t>(len));
    wrU32(out, ver);
    if (len > 0 && payload != nullptr)
        out.insert(out.end(), payload, payload + len);
}

static inline void emitChunkVec(std::vector<std::uint8_t>& out, std::uint32_t type,
                                std::uint32_t origVer, const std::vector<std::uint8_t>& payload,
                                SanitizeStats& st)
{
    emitChunk(out, type, origVer, payload.empty() ? nullptr : payload.data(), payload.size(), st);
}

static std::string bersihkanAsciiStringChunk(const std::uint8_t* data, std::size_t len, std::vector<std::uint8_t>* outPadded)
{
    std::string s;
    for (std::size_t i = 0; i < len && data[i] != 0; ++i)
    {
        unsigned char c = data[i];
        if (c >= 32 && c <= 126) s.push_back(static_cast<char>(c));
    }
    if (outPadded != nullptr)
    {
        std::size_t padded = (s.size() + 1u + 3u) & ~static_cast<std::size_t>(3u);
        outPadded->assign(padded, 0);
        if (!s.empty()) std::memcpy(outPadded->data(), s.data(), s.size());
    }
    return s;
}

static bool apakahExtDiizinkan(ExtCtx ctx, std::uint32_t type, std::size_t len, bool geomIsNative)
{
    switch (type)
    {
        case RWID_RS_NODENAME:   return (ctx == EXT_FRAME && len <= 256);
        case RWID_HANIM:         return (ctx == EXT_FRAME || ctx == EXT_ATOMIC);
        case RWID_RS_COL:        return (ctx == EXT_CLUMP || ctx == EXT_FRAME);
        case RWID_BINMESH:       return (ctx == EXT_GEOM && len >= 12);
        case RWID_NATIVEDATA:    return (ctx == EXT_GEOM && geomIsNative);
        case RWID_SKIN:          return (ctx == EXT_GEOM);
        case RWID_RS_EXTRAVC:    return (ctx == EXT_GEOM && len >= 4);
        case RWID_RS_MESHEXT:    return (ctx == EXT_GEOM);
        case RWID_RS_BREAK:      return (ctx == EXT_GEOM);
        case RWID_RS_2DFX:       return (ctx == EXT_GEOM || ctx == EXT_CLUMP);
        case RWID_MATFX:         return (ctx == EXT_MAT || ctx == EXT_ATOMIC);
        case RWID_UVANIM:        return (ctx == EXT_MAT);
        case RWID_RS_SPEC:       return (ctx == EXT_MAT && len == 28);
        case RWID_RS_REFL:       return (ctx == EXT_MAT && len == 24);
        case RWID_ANISOT:        return (ctx == EXT_TEX && len == 4);
        case RWID_NORMALMAP:     return (ctx == EXT_MAT);
        case RWID_USERDATA:      return (ctx == EXT_GEOM || ctx == EXT_FRAME || ctx == EXT_MAT);
        case RWID_RIGHTTORENDER: return (ctx == EXT_ATOMIC && len == 8);
        case RWID_RS_PIPE:       return (ctx == EXT_ATOMIC && len == 4);
        default:                 return false;
    }
}

static bool konversiBinMesh(const std::uint8_t* data, std::size_t len,
                            std::uint32_t numVerts, std::vector<std::uint8_t>* out,
                            GeomInfoStat* gs, SanitizeStats& st)
{
    if (len < 12 || out == nullptr) return false;
    std::uint32_t flags = rdU32(data + 0);
    std::uint32_t numMeshes = rdU32(data + 4);
    if (numMeshes > 4096u) return false;

    bool isStrip = (flags == 1u);
    if (gs != nullptr)
    {
        gs->hasBinMesh = true;
        gs->wasStrip = isStrip;
        gs->binMeshCount = numMeshes;
    }

    struct MeshOut { std::uint32_t matIdx; std::vector<std::uint32_t> idx; };
    std::vector<MeshOut> meshes;
    meshes.reserve(numMeshes);

    std::size_t off = 12;
    std::uint32_t totalOut = 0;
    for (std::uint32_t m = 0; m < numMeshes; ++m)
    {
        if (off + 8 > len) return false;
        std::uint32_t nIdx = rdU32(data + off);
        std::uint32_t matIdx = rdU32(data + off + 4);
        off += 8;
        if (nIdx > (len - off) / 4u) return false;

        std::vector<std::uint32_t> src(nIdx);
        for (std::uint32_t k = 0; k < nIdx; ++k)
        {
            std::uint32_t vi = rdU32(data + off + k * 4u);
            if (numVerts > 0 && vi >= numVerts) vi = 0;
            src[k] = vi;
        }
        off += static_cast<std::size_t>(nIdx) * 4u;

        MeshOut mo;
        mo.matIdx = matIdx;

        if (isStrip && gCfg.binMeshTriList)
        {
            if (nIdx >= 3)
            {
                mo.idx.reserve((nIdx - 2) * 3);
                for (std::uint32_t k = 0; k + 2 < nIdx; ++k)
                {
                    std::uint32_t a = src[k], b = src[k + 1], c = src[k + 2];
                    if (a == b || b == c || a == c)
                    {
                        ++st.degenTrisRemoved;
                        if (gs != nullptr) ++gs->degenRemoved;
                        continue;
                    }
                    if ((k & 1u) == 0u) { mo.idx.push_back(a); mo.idx.push_back(b); mo.idx.push_back(c); }
                    else                { mo.idx.push_back(a); mo.idx.push_back(c); mo.idx.push_back(b); }
                }
            }
        }
        else if (!isStrip && gCfg.binMeshTriList)
        {
            std::uint32_t triCount = nIdx / 3u;
            mo.idx.reserve(triCount * 3u);
            for (std::uint32_t t = 0; t < triCount; ++t)
            {
                std::uint32_t a = src[t * 3u], b = src[t * 3u + 1u], c = src[t * 3u + 2u];
                if (a == b || b == c || a == c)
                {
                    ++st.degenTrisRemoved;
                    if (gs != nullptr) ++gs->degenRemoved;
                    continue;
                }
                mo.idx.push_back(a); mo.idx.push_back(b); mo.idx.push_back(c);
            }
        }
        else
        {
            mo.idx = src;
        }
        totalOut += static_cast<std::uint32_t>(mo.idx.size());
        meshes.push_back(mo);
    }

    if (isStrip && gCfg.binMeshTriList) ++st.binMeshConverted;

    std::uint32_t outFlags = gCfg.binMeshTriList ? 0u : flags;
    out->clear();
    out->reserve(12u + meshes.size() * 8u + totalOut * 4u);
    wrU32(*out, outFlags);
    wrU32(*out, static_cast<std::uint32_t>(meshes.size()));
    wrU32(*out, totalOut);
    for (std::size_t m = 0; m < meshes.size(); ++m)
    {
        wrU32(*out, static_cast<std::uint32_t>(meshes[m].idx.size()));
        wrU32(*out, meshes[m].matIdx);
        for (std::size_t k = 0; k < meshes[m].idx.size(); ++k)
            wrU32(*out, meshes[m].idx[k]);
    }
    return true;
}

static std::vector<std::uint8_t> sanitizeExtension(const std::uint8_t* data, std::size_t len,
                                                   ExtCtx ctx, bool geomIsNative, std::uint32_t numVerts,
                                                   GeomInfoStat* gs, bool* outSawNodeName,
                                                   std::string* outNodeName, SanitizeStats& st)
{
    if (outSawNodeName != nullptr) *outSawNodeName = false;
    std::vector<std::uint8_t> out;
    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off)
        {
            char w[128];
            std::snprintf(w, sizeof(w), "Sub-chunk EXT terpotong: id=0x%08X len=%u", cType, cLen);
            st.warnings.push_back(w);
            break;
        }
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (gCfg.stripJunkExt && !apakahExtDiizinkan(ctx, cType, cLen, geomIsNative))
        {
            ++st.strippedExtChunks;
            if (st.strippedLog.size() < 40)
            {
                char msg[96];
                std::snprintf(msg, sizeof(msg), "0x%08X (%uB, ctx=%d)", cType, cLen, static_cast<int>(ctx));
                st.strippedLog.push_back(msg);
            }
            continue;
        }

        if (cType == RWID_RS_NODENAME)
        {
            std::string nm;
            for (std::size_t i = 0; i < cLen && sub[i] != 0; ++i)
            {
                unsigned char c = sub[i];
                if (c >= 32 && c <= 126) nm.push_back(static_cast<char>(c));
            }
            if (outSawNodeName != nullptr) *outSawNodeName = true;
            if (outNodeName != nullptr) *outNodeName = nm;
            ++st.nodeNamesKept;
            emitChunk(out, cType, cVer, reinterpret_cast<const std::uint8_t*>(nm.c_str()), nm.size(), st);
        }
        else if (cType == RWID_BINMESH)
        {
            std::vector<std::uint8_t> conv;
            if (konversiBinMesh(sub, cLen, numVerts, &conv, gs, st))
                emitChunkVec(out, cType, cVer, conv, st);
            else
                emitChunk(out, cType, cVer, sub, cLen, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    return out;
}

static std::vector<std::uint8_t> sanitizeTexture(const std::uint8_t* data, std::size_t len, SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    std::size_t off = 0;
    int strIdx = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_STRING)
        {
            std::vector<std::uint8_t> padded;
            std::string nm = bersihkanAsciiStringChunk(sub, cLen, &padded);
            if (strIdx == 0 && !nm.empty() && st.texNames.size() < 128)
            {
                bool dup = false;
                for (std::size_t i = 0; i < st.texNames.size(); ++i)
                    if (st.texNames[i] == nm) { dup = true; break; }
                if (!dup) st.texNames.push_back(nm);
            }
            ++strIdx;
            emitChunkVec(out, cType, cVer, padded, st);
        }
        else if (cType == RWID_EXTENSION)
        {
            std::vector<std::uint8_t> ext = sanitizeExtension(sub, cLen, EXT_TEX, false, 0, nullptr, nullptr, nullptr, st);
            emitChunkVec(out, cType, cVer, ext, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    return out;
}

static std::vector<std::uint8_t> sanitizeMaterial(const std::uint8_t* data, std::size_t len, SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    std::size_t structChunkPos = static_cast<std::size_t>(-1);
    std::uint32_t structLen = 0;
    bool hasTex = false;

    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_STRUCT)
        {
            structChunkPos = out.size();
            structLen = cLen;
            std::vector<std::uint8_t> sb(sub, sub + cLen);
            if (sb.size() == 28)
            {
                for (std::size_t fo : { 16u, 20u, 24u })
                {
                    float f = rdF32(sb.data() + fo);
                    if (!std::isfinite(f))
                    {
                        putF32(sb.data() + fo, 1.0f);
                        ++st.fixedNanFloats;
                    }
                }
            }
            emitChunkVec(out, cType, cVer, sb, st);
        }
        else if (cType == RWID_TEXTURE)
        {
            hasTex = true;
            std::vector<std::uint8_t> tx = sanitizeTexture(sub, cLen, st);
            emitChunkVec(out, cType, cVer, tx, st);
        }
        else if (cType == RWID_EXTENSION)
        {
            std::vector<std::uint8_t> ext = sanitizeExtension(sub, cLen, EXT_MAT, false, 0, nullptr, nullptr, nullptr, st);
            emitChunkVec(out, cType, cVer, ext, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    if (structChunkPos != static_cast<std::size_t>(-1) && structLen == 28)
        putU32(out.data() + structChunkPos + 12 + 12, hasTex ? 1u : 0u);
    return out;
}

static std::vector<std::uint8_t> sanitizeMaterialList(const std::uint8_t* data, std::size_t len, SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_MATERIAL)
        {
            ++st.numMaterials;
            std::vector<std::uint8_t> m = sanitizeMaterial(sub, cLen, st);
            emitChunkVec(out, cType, cVer, m, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    return out;
}

static std::vector<std::uint8_t> sanitizeGeometry(const std::uint8_t* data, std::size_t len, SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    GeomInfoStat gs{};
    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_STRUCT && cLen >= 16)
        {
            std::vector<std::uint8_t> sb(sub, sub + cLen);
            std::uint32_t fmt = rdU32(sb.data() + 0);
            std::uint32_t nTri = rdU32(sb.data() + 4);
            std::uint32_t nVert = rdU32(sb.data() + 8);
            std::uint32_t nMorph = rdU32(sb.data() + 12);
            std::uint32_t nUV = (fmt >> 16) & 0xFFu;
            if (nUV == 0)
            {
                if ((fmt & 0x80u) != 0) nUV = 2;
                else if ((fmt & 0x04u) != 0) nUV = 1;
            }
            bool isNative = (fmt & 0x01000000u) != 0;
            gs.format = fmt;
            gs.numTris = nTri;
            gs.numVerts = nVert;
            gs.numMorphs = nMorph;
            gs.numUVs = nUV;
            gs.isNative = isNative;
            if (isNative)
            {
                ++st.nativeGeomCount;
                st.warnings.push_back("Geometry memiliki flag rpGEOMETRYNATIVE (0x01000000).");
            }
            else
            {
                std::uint64_t pos = 16;
                bool ok = true;
                if ((fmt & 0x08u) != 0) pos += static_cast<std::uint64_t>(nVert) * 4u;
                pos += static_cast<std::uint64_t>(nUV) * static_cast<std::uint64_t>(nVert) * 8u;
                if (pos + static_cast<std::uint64_t>(nTri) * 8u <= sb.size())
                {
                    for (std::uint32_t t = 0; t < nTri; ++t)
                    {
                        std::uint8_t* tp = sb.data() + pos + static_cast<std::size_t>(t) * 8u;
                        for (int vi : { 0, 2, 6 })
                        {
                            std::uint16_t idx = rdU16(tp + vi);
                            if (nVert > 0 && idx >= nVert)
                            {
                                putU16(tp + vi, 0);
                                ++gs.clampedIndices;
                                ++st.clampedTriIndices;
                            }
                        }
                    }
                    pos += static_cast<std::uint64_t>(nTri) * 8u;
                }
                else
                {
                    ok = false;
                }
                if (ok)
                {
                    for (std::uint32_t m = 0; m < nMorph; ++m)
                    {
                        if (pos + 24 > sb.size()) { ok = false; break; }
                        for (int s = 0; s < 4; ++s)
                        {
                            float fv = rdF32(sb.data() + pos + s * 4);
                            if (!std::isfinite(fv)) { putF32(sb.data() + pos + s * 4, 0.0f); ++st.fixedNanFloats; }
                        }
                        std::uint32_t hasV = rdU32(sb.data() + pos + 16);
                        std::uint32_t hasN = rdU32(sb.data() + pos + 20);
                        pos += 24;
                        if (hasV)
                        {
                            std::uint64_t bytes = static_cast<std::uint64_t>(nVert) * 12u;
                            if (pos + bytes > sb.size()) { ok = false; break; }
                            for (std::uint32_t v = 0; v < nVert * 3u; ++v)
                            {
                                float fv = rdF32(sb.data() + pos + v * 4u);
                                if (!std::isfinite(fv)) { putF32(sb.data() + pos + v * 4u, 0.0f); ++st.fixedNanFloats; }
                            }
                            pos += bytes;
                        }
                        if (hasN)
                        {
                            std::uint64_t bytes = static_cast<std::uint64_t>(nVert) * 12u;
                            if (pos + bytes > sb.size()) { ok = false; break; }
                            for (std::uint32_t v = 0; v < nVert * 3u; ++v)
                            {
                                float fv = rdF32(sb.data() + pos + v * 4u);
                                if (!std::isfinite(fv)) { putF32(sb.data() + pos + v * 4u, 0.0f); ++st.fixedNanFloats; }
                            }
                            pos += bytes;
                        }
                    }
                }
                if (ok && pos == sb.size() && gCfg.binMeshTriList && (fmt & 0x01u) != 0)
                    putU32(sb.data() + 0, fmt & ~0x01u);
            }
            emitChunkVec(out, cType, cVer, sb, st);
        }
        else if (cType == RWID_MATLIST)
        {
            std::vector<std::uint8_t> ml = sanitizeMaterialList(sub, cLen, st);
            emitChunkVec(out, cType, cVer, ml, st);
        }
        else if (cType == RWID_EXTENSION)
        {
            std::vector<std::uint8_t> ext = sanitizeExtension(
                sub, cLen, EXT_GEOM, gs.isNative, gs.numVerts, &gs, nullptr, nullptr, st);
            emitChunkVec(out, cType, cVer, ext, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    st.geoms.push_back(gs);
    return out;
}

static std::vector<std::uint8_t> sanitizeFrameList(const std::uint8_t* data, std::size_t len,
                                                   const std::vector<std::string>& fallbackNames,
                                                   const std::vector<std::int32_t>& fallbackParents,
                                                   SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    std::vector<std::int32_t> fileParents;
    std::uint32_t numFrames = 0;

    std::vector<std::vector<std::uint8_t>> extList;
    std::vector<std::uint32_t> extVerList;
    bool anyNodeName = false;

    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_STRUCT && cLen >= 4)
        {
            std::vector<std::uint8_t> sb(sub, sub + cLen);
            numFrames = rdU32(sb.data());
            st.numFrames = numFrames;
            if (sb.size() >= 4u + static_cast<std::size_t>(numFrames) * 56u)
            {
                fileParents.resize(numFrames, -1);
                for (std::uint32_t i = 0; i < numFrames; ++i)
                {
                    std::uint8_t* fp = sb.data() + 4u + static_cast<std::size_t>(i) * 56u;
                    for (int k = 0; k < 12; ++k)
                    {
                        float fv = rdF32(fp + k * 4);
                        if (!std::isfinite(fv)) { putF32(fp + k * 4, 0.0f); ++st.fixedNanFloats; }
                    }
                    std::int32_t par = rdI32(fp + 48);
                    if (par < -1 || par >= static_cast<std::int32_t>(numFrames))
                        par = -1;
                    fileParents[i] = par;
                }
            }
            emitChunkVec(out, cType, cVer, sb, st);
        }
        else if (cType == RWID_EXTENSION)
        {
            bool sawNn = false;
            std::string nm;
            std::vector<std::uint8_t> ext = sanitizeExtension(
                sub, cLen, EXT_FRAME, false, 0, nullptr, &sawNn, &nm, st);
            if (sawNn) anyNodeName = true;
            st.frameNames.push_back(nm);
            extList.push_back(ext);
            extVerList.push_back(cVer);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }

    bool bisaInjek = gCfg.injectNodeName && !anyNodeName && numFrames > 0 &&
                     extList.size() == numFrames &&
                     fallbackNames.size() == numFrames &&
                     fallbackParents.size() == numFrames &&
                     fileParents == fallbackParents;

    for (std::size_t i = 0; i < extList.size(); ++i)
    {
        if (bisaInjek && !fallbackNames[i].empty())
        {
            emitChunk(extList[i], RWID_RS_NODENAME, kRwVerGtasaPc,
                      reinterpret_cast<const std::uint8_t*>(fallbackNames[i].c_str()),
                      fallbackNames[i].size(), st);
            if (i < st.frameNames.size()) st.frameNames[i] = fallbackNames[i];
            ++st.nodeNamesInjected;
        }
        emitChunkVec(out, RWID_EXTENSION, extVerList[i], extList[i], st);
    }
    return out;
}

static std::vector<std::uint8_t> sanitizeGeometryList(const std::uint8_t* data, std::size_t len, SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_GEOMETRY)
        {
            std::vector<std::uint8_t> g = sanitizeGeometry(sub, cLen, st);
            emitChunkVec(out, cType, cVer, g, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    return out;
}

static std::vector<std::uint8_t> sanitizeAtomic(const std::uint8_t* data, std::size_t len, SanitizeStats& st)
{
    std::vector<std::uint8_t> out;
    std::size_t off = 0;
    while (off + 12 <= len)
    {
        std::uint32_t cType = rdU32(data + off);
        std::uint32_t cLen = rdU32(data + off + 4);
        std::uint32_t cVer = rdU32(data + off + 8);
        off += 12;
        if (cLen > len - off) break;
        const std::uint8_t* sub = data + off;
        off += cLen;

        if (cType == RWID_EXTENSION)
        {
            std::vector<std::uint8_t> ext = sanitizeExtension(
                sub, cLen, EXT_ATOMIC, false, 0, nullptr, nullptr, nullptr, st);
            emitChunkVec(out, cType, cVer, ext, st);
        }
        else
        {
            emitChunk(out, cType, cVer, sub, cLen, st);
        }
    }
    return out;
}

static bool sanitizeDffBuffer(const std::vector<std::uint8_t>& raw,
                              const std::vector<std::string>& fallbackNames,
                              const std::vector<std::int32_t>& fallbackParents,
                              std::vector<std::uint8_t>* outClean,
                              SanitizeStats* outStats)
{
    if (outClean == nullptr || outStats == nullptr || raw.size() < 12) return false;
    outClean->clear();
    *outStats = SanitizeStats{};

    std::uint32_t topType = rdU32(raw.data());
    std::uint32_t topLen = rdU32(raw.data() + 4);
    std::uint32_t topVer = rdU32(raw.data() + 8);
    if (topType != RWID_CLUMP || topLen > raw.size() - 12)
    {
        outStats->warnings.push_back("Header top-level bukan RWID_CLUMP (0x10) yang valid.");
        return false;
    }

    const std::uint8_t* clumpData = raw.data() + 12;
    std::vector<std::uint8_t> clumpBody;
    std::size_t off = 0;
    while (off + 12 <= topLen)
    {
        std::uint32_t cType = rdU32(clumpData + off);
        std::uint32_t cLen = rdU32(clumpData + off + 4);
        std::uint32_t cVer = rdU32(clumpData + off + 8);
        off += 12;
        if (cLen > topLen - off)
        {
            outStats->warnings.push_back("Chunk di dalam RpClump terpotong.");
            break;
        }
        const std::uint8_t* sub = clumpData + off;
        off += cLen;

        if (cType == RWID_FRAMELIST)
        {
            std::vector<std::uint8_t> fl = sanitizeFrameList(sub, cLen, fallbackNames, fallbackParents, *outStats);
            emitChunkVec(clumpBody, cType, cVer, fl, *outStats);
        }
        else if (cType == RWID_GEOMLIST)
        {
            std::vector<std::uint8_t> gl = sanitizeGeometryList(sub, cLen, *outStats);
            emitChunkVec(clumpBody, cType, cVer, gl, *outStats);
        }
        else if (cType == RWID_ATOMIC)
        {
            ++outStats->numAtomics;
            std::vector<std::uint8_t> at = sanitizeAtomic(sub, cLen, *outStats);
            emitChunkVec(clumpBody, cType, cVer, at, *outStats);
        }
        else if (cType == RWID_EXTENSION)
        {
            std::vector<std::uint8_t> ext = sanitizeExtension(
                sub, cLen, EXT_CLUMP, false, 0, nullptr, nullptr, nullptr, *outStats);
            emitChunkVec(clumpBody, cType, cVer, ext, *outStats);
        }
        else
        {
            emitChunk(clumpBody, cType, cVer, sub, cLen, *outStats);
        }
    }

    emitChunkVec(*outClean, RWID_CLUMP, topVer, clumpBody, *outStats);
    return true;
}

// =======================================================
// 11. PROSES UNLOCK, PRE-FLIGHT DUMP ZERO-MALLOC & LAPORAN
// =======================================================
static void tulisDumpStrukturZeroMalloc(const InfoTargetVeh& info, std::uintptr_t clumpClean,
                                        std::uintptr_t rootFrame, std::uintptr_t firstAtomLink,
                                        const char* tag, const char* label, const char* alasan)
{
    char head[320];
    StackBuf sb(head, sizeof(head));
    sb.addStr("\n--- [");
    sb.addStr(tag);
    sb.addStr(" ");
    sb.addStr(label);
    sb.addStr("] id=");
    sb.addU64(info.modelId);
    sb.addStr(" name=");
    sb.addStr(info.modelName.empty() ? "?" : info.modelName.c_str());
    sb.addStr(" alasan=");
    sb.addStr(alasan);
    sb.addStr(" ---");
    tulisReconRawLine(sb.buf, false, true);

    hexDumpZeroMalloc(gPathReconCStr, "CEntity", info.entAddr, 0x80);
    if (info.modelInfoAddr != 0)
        hexDumpZeroMalloc(gPathReconCStr, "CVehicleModelInfo", info.modelInfoAddr, 0x80);
    if (info.templateClump != 0)
        hexDumpZeroMalloc(gPathReconCStr, "RpClump(TEMPLATE)", info.templateClump, 0x80);
    if (info.instanceClump != 0)
        hexDumpZeroMalloc(gPathReconCStr, "RpClump(INSTANCE)", info.instanceClump, 0x80);
    if (rootFrame != 0)
        hexDumpZeroMalloc(gPathReconCStr, "RwFrame(rootFrame)", rootFrame, 0xD0);

    std::uintptr_t link = stripTbiPtr(firstAtomLink);
    if (link == 0 && clumpClean != 0)
    {
        std::uintptr_t rawNext = 0;
        if (bacaMemAman(clumpClean + 0x10, &rawNext, 8))
        {
            std::uintptr_t cn = stripTbiPtr(rawNext);
            if (cn > 0x10000ULL && cn != clumpClean + 0x10)
                link = cn;
        }
    }

    if (link > 0x60)
    {
        // Dump area yang mencakup kandidat offset ARM64 (-0x60 maupun -0x58)
        std::uintptr_t cand60 = link - 0x60;
        std::uintptr_t cand58 = link - 0x58;
        hexDumpZeroMalloc(gPathReconCStr, "RpAtomic(cand next-0x60)", cand60, 0x80);
        hexDumpZeroMalloc(gPathReconCStr, "RpAtomic(cand next-0x58)", cand58, 0x80);

        std::uintptr_t gPtr28 = 0, gPtr30 = 0;
        if (bacaMemAman(cand58 + 0x28, &gPtr28, 8))
        {
            std::uintptr_t cg = stripTbiPtr(gPtr28);
            if (cg > 0x10000ULL && (cg & 7u) == 0)
                hexDumpZeroMalloc(gPathReconCStr, "RpGeometry(cand58+0x28)", cg, 0xA0);
        }
        if (bacaMemAman(cand60 + 0x30, &gPtr30, 8))
        {
            std::uintptr_t cg = stripTbiPtr(gPtr30);
            if (cg > 0x10000ULL && (cg & 7u) == 0 && cg != stripTbiPtr(gPtr28))
                hexDumpZeroMalloc(gPathReconCStr, "RpGeometry(cand60+0x30)", cg, 0xA0);
        }
    }
}

static bool eksporSatuClump(const InfoTargetVeh& info, std::uintptr_t clumpRaw,
                            const std::string& tagSuf, const std::string& labelSuf,
                            bool* outDryRunOk, std::string* outSavedDff)
{
    if (outDryRunOk != nullptr) *outDryRunOk = false;

    {
        char enter[200];
        StackBuf sb(enter, sizeof(enter));
        sb.addStr("STEP ENTER eksporSatuClump label=");
        sb.addStr(labelSuf.c_str());
        sb.addStr(" clumpRaw=");
        sb.addHex64(clumpRaw);
        sb.addStr(" clean=");
        sb.addHex64(stripTbiPtr(clumpRaw));
        tulisLogRawLine(sb.buf, false, true);
    }

    tulisLogRawLine("STEP BEFORE cekClumpValid", false, true);
    std::uintptr_t clumpClean = 0, rootFrame = 0, rootFrameRaw = 0, atomNext = 0, atomPrev = 0;
    bool hasAtomics = false;
    unsigned char hdr32[0x20] = {};
    bool valid = cekClumpValid(clumpRaw, &clumpClean, &rootFrame, &hasAtomics, hdr32, &atomNext, &atomPrev, &rootFrameRaw);
    {
        char after[320];
        StackBuf sb(after, sizeof(after));
        sb.addStr("STEP AFTER cekClumpValid ok=");
        sb.addI64(valid ? 1 : 0);
        sb.addStr(" hasAtom=");
        sb.addI64(hasAtomics ? 1 : 0);
        sb.addStr(" root=");
        sb.addHex64(rootFrame);
        sb.addStr(" atomNext=");
        sb.addHex64(atomNext);
        sb.addStr(" atomPrev=");
        sb.addHex64(atomPrev);
        sb.addStr(" hdr=");
        sb.addBytesHex(hdr32, 0x20, false);
        tulisLogRawLine(sb.buf, false, true);
    }

    if (!valid || !hasAtomics)
    {
        tulisLogRawLine("EXPORT DILEWATI: RpClump NULL / tidak valid / atomicList kosong.", false, true);
        return false;
    }

    // 1. Walk manual atomicList + deteksi siklus (100% aman, tidak memanggil kode game)
    tulisLogRawLine("STEP BEFORE inspectAtomicListManual", false, true);
    AtomicWalkReport walkRep = inspectAtomicListManual(clumpClean, gCfg.preFlightDump);

    // 2. Pre-flight hex dump ke DffUnlock_recon.txt SEBELUM pemanggilan fungsi RW apapun
    if (gCfg.preFlightDump)
    {
        tulisLogRawLine("STEP BEFORE PreFlightDump", false, true);
        tulisDumpStrukturZeroMalloc(info, clumpClean, rootFrame, walkRep.firstLink,
                                    "PREFLIGHT", labelSuf.c_str(), "sebelum_RW");
        tulisLogRawLine("STEP AFTER PreFlightDump", false, true);
    }

    // 3. Validasi atomicList (opsional lewati RpClumpForAllAtomics via SkipForAllAtomics=1)
    int atomicCountPre = walkRep.count;
    if (walkRep.hasCycle)
    {
        tulisLogRawLine("EXPORT BATAL: siklus pointer terdeteksi di atomicList (manual walk).", false, true);
        return false;
    }

    if (gCfg.skipForAllAtomics)
    {
        tulisLogRawLine("SKIP RpClumpForAllAtomics (SkipForAllAtomics=1)", false, true);
        if (atomicCountPre == 0 && !gCfg.dryRunStream)
        {
            tulisLogRawLine("EXPORT BATAL: 0 atomic dari manual walk.", false, true);
            return false;
        }
    }
    else
    {
        bool atomicFault = false;
        int cbCount = hitungAtomicAman(clumpRaw, &atomicFault);
        if (atomicFault || (cbCount <= 0 && !gCfg.dryRunStream))
        {
            std::string alasan = atomicFault ? "SIGSEGV/SIGBUS saat RpClumpForAllAtomics" : "0 atomic di RpClump";
            tulisDumpStrukturZeroMalloc(info, clumpClean, rootFrame, walkRep.firstLink,
                                        "DIAG", labelSuf.c_str(), alasan.c_str());
            tulisLogRawLine(("EXPORT BATAL: " + alasan).c_str(), false, true);
            return false;
        }
        atomicCountPre = cbCount;
    }

    // 4. Nama frame BFS (hanya bila InjectNodeName=1)
    std::vector<std::string> fbNames;
    std::vector<std::int32_t> fbParents;
    if (gCfg.injectNodeName && rootFrame != 0)
    {
        tulisLogRawLine("STEP BEFORE kumpulkanNamaFrameBFS", false, true);
        kumpulkanNamaFrameBFS(rootFrameRaw, &fbNames, &fbParents);
        tulisLogRawLine("STEP AFTER kumpulkanNamaFrameBFS", false, true);
    }

    // 5. Jalankan stream write (atau dry-run stream)
    std::string baseName = bersihkanNamaFile(info.modelName, info.modelId) + tagSuf;
    std::string rawPath = buatPathUnik(gPathOutDir, baseName + "_raw", ".dff");

    std::vector<std::uint8_t> rawBuf;
    std::string writeErr;
    bool dryOk = false;
    if (!jalankanClumpStreamWriteAman(clumpRaw, clumpClean, rawPath, &rawBuf, &dryOk, &writeErr))
    {
        tulisDumpStrukturZeroMalloc(info, clumpClean, rootFrame, walkRep.firstLink,
                                    "DIAG", labelSuf.c_str(), writeErr.c_str());
        tulisLogRawLine(("EXPORT GAGAL (" + labelSuf + "): " + writeErr).c_str(), false, true);
        return false;
    }

    if (gCfg.dryRunStream && dryOk)
    {
        if (outDryRunOk != nullptr) *outDryRunOk = true;
        tulisLogRawLine("DRYRUN STREAM SELESAI OK (tanpa RpClumpStreamWrite).", false, true);
        return true;
    }

    // Bila backend bukan rwSTREAMFILENAME (backend 0/2) dan SimpanRaw=1, tulis file _raw.dff sekarang
    if (gCfg.simpanRaw && gCfg.streamBackend != 1)
    {
        tulisLogRawLine("STEP BEFORE simpan _raw.dff", false, true);
        std::string err;
        bool okRaw = tulisFileBiner(rawPath, rawBuf.data(), rawBuf.size(), &err);
        tulisLogRawLine(okRaw ? "STEP AFTER simpan _raw.dff OK" : "STEP AFTER simpan _raw.dff GAGAL", false, true);
    }

    // 6. Sanitize DFF buffer
    {
        char smsg[128];
        StackBuf sb(smsg, sizeof(smsg));
        sb.addStr("STEP BEFORE sanitizeDffBuffer rawBytes=");
        sb.addU64(rawBuf.size());
        tulisLogRawLine(sb.buf, false, true);
    }
    std::vector<std::uint8_t> cleanBuf;
    SanitizeStats st;
    bool sanOk = sanitizeDffBuffer(rawBuf, fbNames, fbParents, &cleanBuf, &st);
    const std::vector<std::uint8_t>& finalBuf = sanOk ? cleanBuf : rawBuf;
    {
        char amsg[160];
        StackBuf sb(amsg, sizeof(amsg));
        sb.addStr("STEP AFTER sanitizeDffBuffer ok=");
        sb.addI64(sanOk ? 1 : 0);
        sb.addStr(" cleanBytes=");
        sb.addU64(finalBuf.size());
        tulisLogRawLine(sb.buf, false, true);
    }

    // 7. Simpan DFF hasil akhir
    std::string dffPath = buatPathUnik(gPathOutDir, baseName, ".dff");
    std::string saveErr;
    tulisLogRawLine("STEP BEFORE tulisFileBiner", false, true);
    bool saveOk = tulisFileBiner(dffPath, finalBuf.data(), finalBuf.size(), &saveErr);
    tulisLogRawLine(saveOk ? "STEP AFTER tulisFileBiner OK" : "STEP AFTER tulisFileBiner GAGAL", false, true);
    if (!saveOk)
    {
        tulisLogRawLine(("GAGAL SIMPAN DFF: " + saveErr).c_str(), false, true);
        return false;
    }

    if (st.nativeGeomCount > 0)
    {
        tulisDumpStrukturZeroMalloc(info, clumpClean, rootFrame, walkRep.firstLink,
                                    "DIAG", labelSuf.c_str(), "rpGEOMETRYNATIVE terdeteksi");
    }

    std::string repPath = dffPath.substr(0, dffPath.size() - 4) + "_unlock_report.txt";
    FILE* rf = std::fopen(repPath.c_str(), "w");
    if (rf != nullptr)
    {
        std::fprintf(rf, "=== DFF UNLOCK v0.8 REPORT ===\n");
        std::fprintf(rf, "Model ID     : %u (%s / %s)\n",
                     static_cast<unsigned>(info.modelId),
                     info.modelName.empty() ? "-" : info.modelName.c_str(),
                     info.gameName.empty() ? "-" : info.gameName.c_str());
        std::fprintf(rf, "TXD Index    : %d\n", static_cast<int>(info.txdIndex));
        std::fprintf(rf, "Stream Info  : img=%u pos=%u sz=%u state=%u\n",
                     static_cast<unsigned>(info.imgId), info.cdPosn, info.cdSize,
                     static_cast<unsigned>(info.streamState));
        std::fprintf(rf, "Sumber Clump : %s raw=0x%llX clean=0x%llX (preAtomics=%d, backend=%d)\n",
                     labelSuf.c_str(),
                     static_cast<unsigned long long>(clumpRaw),
                     static_cast<unsigned long long>(clumpClean),
                     atomicCountPre, gCfg.streamBackend);
        std::fprintf(rf, "Output DFF   : %s\n", dffPath.c_str());
        std::fprintf(rf, "Ukuran       : raw=%zu byte -> clean=%zu byte\n", rawBuf.size(), finalBuf.size());
        std::fprintf(rf, "Sanitizer    : %s | stampVer=%u | binMeshStrip->List=%u | degenRemoved=%u\n",
                     sanOk ? "OK" : "FALLBACK_RAW",
                     st.versionRestamped, st.binMeshConverted, st.degenTrisRemoved);
        std::fprintf(rf, "Struktur     : frames=%u (nodeKept=%u, nodeInjected=%u) | atomics=%u | geoms=%zu | mats=%u\n",
                     st.numFrames, st.nodeNamesKept, st.nodeNamesInjected,
                     st.numAtomics, st.geoms.size(), st.numMaterials);
        std::fprintf(rf, "Perbaikan    : strippedExt=%u | fixedNaN=%u | clampedTriIdx=%u | nativeGeom=%u\n",
                     st.strippedExtChunks, st.fixedNanFloats, st.clampedTriIndices, st.nativeGeomCount);

        std::fprintf(rf, "\n[GEOMETRIES]\n");
        for (std::size_t i = 0; i < st.geoms.size(); ++i)
        {
            const GeomInfoStat& g = st.geoms[i];
            std::fprintf(rf, "  G%zu: fmt=0x%08X tris=%u verts=%u morph=%u uv=%u native=%d binMesh=%d(strip=%d,meshes=%u) degen=%u clamp=%u\n",
                         i, g.format, g.numTris, g.numVerts, g.numMorphs, g.numUVs,
                         g.isNative ? 1 : 0, g.hasBinMesh ? 1 : 0, g.wasStrip ? 1 : 0,
                         g.binMeshCount, g.degenRemoved, g.clampedIndices);
        }

        if (!st.frameNames.empty())
        {
            std::fprintf(rf, "\n[FRAMES]\n");
            for (std::size_t i = 0; i < st.frameNames.size(); ++i)
                std::fprintf(rf, "  F%zu: %s\n", i, st.frameNames[i].empty() ? "(kosong)" : st.frameNames[i].c_str());
        }
        if (!st.texNames.empty())
        {
            std::fprintf(rf, "\n[TEXTURES]\n");
            for (std::size_t i = 0; i < st.texNames.size(); ++i)
                std::fprintf(rf, "  - %s\n", st.texNames[i].c_str());
        }
        if (!st.strippedLog.empty())
        {
            std::fprintf(rf, "\n[STRIPPED_EXT]\n");
            for (std::size_t i = 0; i < st.strippedLog.size(); ++i)
                std::fprintf(rf, "  - %s\n", st.strippedLog[i].c_str());
        }
        if (!st.warnings.empty())
        {
            std::fprintf(rf, "\n[WARNINGS]\n");
            for (std::size_t i = 0; i < st.warnings.size(); ++i)
                std::fprintf(rf, "  ! %s\n", st.warnings[i].c_str());
        }
        std::fclose(rf);
    }

    char logBuf[300];
    std::snprintf(logBuf, sizeof(logBuf),
                  "EXPORT OK [%s] id=%u raw=%zuB clean=%zuB geoms=%zu stripConv=%u junk=%u native=%u -> %s",
                  labelSuf.c_str(), static_cast<unsigned>(info.modelId),
                  rawBuf.size(), finalBuf.size(), st.geoms.size(),
                  st.binMeshConverted, st.strippedExtChunks, st.nativeGeomCount, dffPath.c_str());
    tulisLogRawLine(logBuf, false, true);

    if (outSavedDff != nullptr) *outSavedDff = dffPath;
    return true;
}

static void prosesUnlockKendaraan(void* ent, int mode, int kind)
{
    ++gExportCounter;
    if (ent == nullptr)
    {
        tulisLogRawLine("EXPORT BATAL: tidak ada target kendaraan.", false, true);
        antreToast(false, "Tidak ada kendaraan di dekat/dipakai.");
        return;
    }

    InfoTargetVeh info = kumpulkanInfoTarget(ent);
    char startBuf[260];
    std::snprintf(startBuf, sizeof(startBuf),
                  "MULAI EXPORT #%d mode=%d kind=%s id=%u name=%s ent=0x%llX tpl=0x%llX inst=0x%llX",
                  gExportCounter, mode, namaJenisKendaraan(kind),
                  static_cast<unsigned>(info.modelId),
                  info.modelName.empty() ? "?" : info.modelName.c_str(),
                  static_cast<unsigned long long>(info.entAddr),
                  static_cast<unsigned long long>(info.templateClump),
                  static_cast<unsigned long long>(info.instanceClump));
    tulisLogRawLine(startBuf, false, true);

    int berhasil = 0;
    bool dryRunAnyOk = false;
    std::string lastPath;

    if (gCfg.sumberClump == 2)
    {
        bool d1 = false, d2 = false;
        if (eksporSatuClump(info, info.templateClump, "_tpl", "TEMPLATE", &d1, &lastPath)) ++berhasil;
        if (eksporSatuClump(info, info.instanceClump, "_inst", "INSTANCE", &d2, &lastPath)) ++berhasil;
        dryRunAnyOk = (d1 || d2);
    }
    else if (gCfg.sumberClump == 1)
    {
        if (eksporSatuClump(info, info.instanceClump, "", "INSTANCE", &dryRunAnyOk, &lastPath)) ++berhasil;
        else if (eksporSatuClump(info, info.templateClump, "_tpl", "TEMPLATE", &dryRunAnyOk, &lastPath)) ++berhasil;
    }
    else
    {
        if (eksporSatuClump(info, info.templateClump, "", "TEMPLATE", &dryRunAnyOk, &lastPath)) ++berhasil;
        else if (eksporSatuClump(info, info.instanceClump, "_inst", "INSTANCE", &dryRunAnyOk, &lastPath)) ++berhasil;
    }

    if (gCfg.dryRunStream)
    {
        antreToast(true, dryRunAnyOk ? "DryRun Stream OK! Cek DffUnlock_log." : "DryRun gagal! Cek log & recon.");
    }
    else if (berhasil > 0)
    {
        std::size_t slash = lastPath.find_last_of('/');
        std::string fname = (slash != std::string::npos) ? lastPath.substr(slash + 1) : lastPath;
        antreToast(true, "DFF OK (%d): %s", berhasil, fname.c_str());
    }
    else
    {
        antreToast(true, "Export gagal! Cek DffUnlock_log & recon.");
    }
}

// =======================================================
// 12. PEMBUATAN & POLLING TOMBOL KONTEKSTUAL "UNLOCK"
// =======================================================
static jint bacaStaticIntAtau(JNIEnv* env, jclass cls, const char* nama, jint fallback)
{
    if (cls == nullptr) return fallback;
    jfieldID fid = env->GetStaticFieldID(cls, nama, "I");
    if (env->ExceptionCheck() || fid == nullptr)
    {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return fallback;
    }
    jint val = env->GetStaticIntField(cls, fid);
    if (env->ExceptionCheck())
    {
        env->ExceptionClear();
        return fallback;
    }
    return val;
}

static void setBackgroundTombol(JNIEnv* env, jobject btn, uint32_t isi, uint32_t garis,
                                int tebalPx, int sudutPx)
{
    if (env == nullptr || btn == nullptr || gMidSetBackground == nullptr) return;
    jclass clsGD = env->FindClass("android/graphics/drawable/GradientDrawable");
    if (cekErrorJNI(env, "FindClass GD") || clsGD == nullptr) return;

    jmethodID midCtor = env->GetMethodID(clsGD, "<init>", "()V");
    jmethodID midShape = env->GetMethodID(clsGD, "setShape", "(I)V");
    jmethodID midColor = env->GetMethodID(clsGD, "setColor", "(I)V");
    jmethodID midStroke = env->GetMethodID(clsGD, "setStroke", "(II)V");
    jmethodID midRadius = env->GetMethodID(clsGD, "setCornerRadius", "(F)V");

    if (!cekErrorJNI(env, "GetMethodID GD") && midCtor && midShape && midColor && midStroke && midRadius)
    {
        jobject gd = env->NewObject(clsGD, midCtor);
        if (gd != nullptr && !cekErrorJNI(env, "new GD"))
        {
            env->CallVoidMethod(gd, midShape, 0);
            env->CallVoidMethod(gd, midColor, static_cast<jint>(isi));
            env->CallVoidMethod(gd, midStroke, tebalPx, static_cast<jint>(garis));
            env->CallVoidMethod(gd, midRadius, static_cast<jfloat>(sudutPx));
            env->CallVoidMethod(btn, gMidSetBackground, gd);
            cekErrorJNI(env, "setBackground");
            env->DeleteLocalRef(gd);
        }
    }
    env->DeleteLocalRef(clsGD);
}

static void terapkanModeTombolDiUI(JNIEnv* env, int mode)
{
    if (env == nullptr || gBtnRef == nullptr) return;
    bool tampil = (mode != 0);

    if (gMidSetVisibility != nullptr)
    {
        env->CallVoidMethod(gBtnRef, gMidSetVisibility, tampil ? 0 : 8);
        cekErrorJNI(env, "setVisibility");
    }
    if (gMidSetClickable != nullptr)
        env->CallVoidMethod(gBtnRef, gMidSetClickable, tampil ? JNI_TRUE : JNI_FALSE);

    if (gPakaiWindowManager && gWmRef != nullptr && gBtnWmParamsRef != nullptr &&
        gFidLpFlags != nullptr && gMidWmUpdateLayout != nullptr)
    {
        jint fl = env->GetIntField(gBtnWmParamsRef, gFidLpFlags);
        fl = tampil ? (fl & ~gFlagNotTouchable) : (fl | gFlagNotTouchable);
        env->SetIntField(gBtnWmParamsRef, gFidLpFlags, fl);
        env->CallVoidMethod(gWmRef, gMidWmUpdateLayout, gBtnRef, gBtnWmParamsRef);
        cekErrorJNI(env, "updateViewLayout mode");
    }

    if (tampil)
    {
        uint32_t isi = 0xD80B1D26u;
        uint32_t garis = 0xFF22D3EEu;
        const char* label = "UNLOCK";
        if (mode == 2) { isi = 0xD8241A0Au; garis = 0xFFFBBF24u; }
        else if (mode == 3) { isi = 0xD01E293Bu; garis = 0xFF94A3B8u; label = "IDLE"; }

        setBackgroundTombol(env, gBtnRef, isi, garis, gTebalPxRuntime, gSudutPxRuntime);
        if (gMidSetAlpha != nullptr)
            env->CallVoidMethod(gBtnRef, gMidSetAlpha, static_cast<jfloat>(gAlphaSiap));
        setTeksTombol(env, gBtnRef, label);
    }
    else
    {
        gKotakUnlock.siap.store(false);
        gBtnWasPressed = false;
        gBtnFiredWhileHeld = false;
    }
    gUiModeApplied = mode;
}

static void bersihkanRefTombol(JNIEnv* env)
{
    if (gPakaiWindowManager && gWmRef != nullptr && gMidWmRemoveView != nullptr && gBtnRef != nullptr)
    {
        env->CallVoidMethod(gWmRef, gMidWmRemoveView, gBtnRef);
        cekErrorJNI(env, "wm.removeView");
    }
    if (gBtnRef != nullptr) { env->DeleteGlobalRef(gBtnRef); gBtnRef = nullptr; }
    if (gBtnWmParamsRef != nullptr) { env->DeleteGlobalRef(gBtnWmParamsRef); gBtnWmParamsRef = nullptr; }
    if (gWmRef != nullptr) { env->DeleteGlobalRef(gWmRef); gWmRef = nullptr; }
    if (gContainerRef != nullptr) { env->DeleteGlobalRef(gContainerRef); gContainerRef = nullptr; }
    if (gAppCtxRef != nullptr) { env->DeleteGlobalRef(gAppCtxRef); gAppCtxRef = nullptr; }
    if (gActivityRef != nullptr) { env->DeleteGlobalRef(gActivityRef); gActivityRef = nullptr; }
    gPakaiWindowManager = false;
}

static void buatTombolDiUI(void*)
{
    LepasTaskGuard lepas;
    if (aml == nullptr || gTombolDibuat.load() || !gBisaGetJNIEnv || !gBisaCurrentActivity) return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (env == nullptr) return;
    jobject act = aml->GetCurrentActivity();
    if (act == nullptr)
    {
        if (!gSudahLogTungguActivity) { gSudahLogTungguActivity = true; tulisLog("Menunggu Activity aktif..."); }
        return;
    }

    jclass clsActivity = env->GetObjectClass(act);
    jclass clsWin = env->FindClass("android/view/Window");
    jclass clsView = env->FindClass("android/view/View");
    jclass clsToggle = env->FindClass("android/widget/ToggleButton");
    jclass clsViewMgr = env->FindClass("android/view/ViewManager");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsViewMgr = nullptr; }
    jclass clsWM = env->FindClass("android/view/WindowManager");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsWM = nullptr; }
    jclass clsWMLP = env->FindClass("android/view/WindowManager$LayoutParams");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsWMLP = nullptr; }
    jclass clsFL = env->FindClass("android/widget/FrameLayout");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsFL = nullptr; }
    jclass clsFLP = env->FindClass("android/widget/FrameLayout$LayoutParams");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsFLP = nullptr; }
    jclass clsPF = env->FindClass("android/graphics/PixelFormat");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsPF = nullptr; }

    auto bersihkanKelas = [&]() {
        if (clsActivity) env->DeleteLocalRef(clsActivity);
        if (clsWin) env->DeleteLocalRef(clsWin);
        if (clsView) env->DeleteLocalRef(clsView);
        if (clsToggle) env->DeleteLocalRef(clsToggle);
        if (clsViewMgr) env->DeleteLocalRef(clsViewMgr);
        if (clsWM) env->DeleteLocalRef(clsWM);
        if (clsWMLP) env->DeleteLocalRef(clsWMLP);
        if (clsFL) env->DeleteLocalRef(clsFL);
        if (clsFLP) env->DeleteLocalRef(clsFLP);
        if (clsPF) env->DeleteLocalRef(clsPF);
    };

    if (!clsActivity || !clsWin || !clsView || !clsToggle)
    {
        tulisLog("GAGAL: Kelas Android dasar tidak ditemukan.");
        bersihkanKelas();
        return;
    }

    int wLayar = 0, hLayar = 0;
    if (gBisaDisplaySize) aml->GetDisplaySize(&wLayar, &hLayar);

    jobject decorToken = nullptr;
    jmethodID midGetWin = env->GetMethodID(clsActivity, "getWindow", "()Landroid/view/Window;");
    jmethodID midGetDecor = env->GetMethodID(clsWin, "getDecorView", "()Landroid/view/View;");
    jmethodID midGetToken = env->GetMethodID(clsView, "getWindowToken", "()Landroid/os/IBinder;");
    jmethodID midViewW = env->GetMethodID(clsView, "getWidth", "()I");
    jmethodID midViewH = env->GetMethodID(clsView, "getHeight", "()I");

    if (midGetWin && midGetDecor && midGetToken)
    {
        jobject win = env->CallObjectMethod(act, midGetWin);
        if (!cekErrorJNI(env, "getWindow") && win != nullptr)
        {
            jobject decor = env->CallObjectMethod(win, midGetDecor);
            if (!cekErrorJNI(env, "getDecorView") && decor != nullptr)
            {
                if (midViewW && midViewH)
                {
                    jint dw = env->CallIntMethod(decor, midViewW);
                    jint dh = env->CallIntMethod(decor, midViewH);
                    if (!cekErrorJNI(env, "decor size") && dw > 0 && dh > 0)
                    {
                        wLayar = static_cast<int>(dw);
                        hLayar = static_cast<int>(dh);
                    }
                }
                decorToken = env->CallObjectMethod(decor, midGetToken);
                if (cekErrorJNI(env, "getWindowToken")) decorToken = nullptr;
                env->DeleteLocalRef(decor);
            }
            env->DeleteLocalRef(win);
        }
    }

    if (decorToken == nullptr)
    {
        if (!gSudahLogTungguToken) { gSudahLogTungguToken = true; tulisLog("Menunggu WindowToken Activity siap..."); }
        bersihkanKelas();
        return;
    }

    int dpi = gBisaDisplayDPI ? aml->GetDisplayDPI() : 0;
    float skala = (dpi > 0) ? (static_cast<float>(dpi) / 160.0f) : 2.5f;
    int lebar = (wLayar > 0 && hLayar > 0) ? ((wLayar >= hLayar) ? wLayar : hLayar) : 2400;
    int tinggi = (wLayar > 0 && hLayar > 0) ? ((wLayar < hLayar) ? wLayar : hLayar) : 1080;
    gLayarW.store(lebar);
    gLayarH.store(tinggi);

    auto dpKePx = [skala](int dp) -> int {
        int px = static_cast<int>(std::lround(dp * skala));
        return (px < 1) ? 1 : px;
    };

    int wPx = dpKePx(gCfg.lebarDp);
    int hPx = dpKePx(gCfg.tinggiDp);
    gSudutPxRuntime = hPx / 2;
    gTebalPxRuntime = dpKePx(2);

    int maxX = (lebar > wPx) ? (lebar - wPx) : 0;
    int maxY = (tinggi > hPx) ? (tinggi - hPx) : 0;
    int targetX = (gCfg.posX >= 0) ? batasiInt(gCfg.posX, 0, maxX) : batasiInt((lebar - wPx) / 2, 0, maxX);
    int targetY = (gCfg.posY >= 0) ? batasiInt(gCfg.posY, 0, maxY) : batasiInt(dpKePx(20), 0, maxY);

    jmethodID midBtnCtor = env->GetMethodID(clsToggle, "<init>", "(Landroid/content/Context;)V");
    jmethodID midAllCaps = env->GetMethodID(clsToggle, "setAllCaps", "(Z)V");
    jmethodID midTextSize = env->GetMethodID(clsToggle, "setTextSize", "(IF)V");
    jmethodID midTextColor = env->GetMethodID(clsToggle, "setTextColor", "(I)V");
    jmethodID midGravity = env->GetMethodID(clsToggle, "setGravity", "(I)V");
    jmethodID midPadding = env->GetMethodID(clsToggle, "setPadding", "(IIII)V");
    jmethodID midMinW = env->GetMethodID(clsToggle, "setMinWidth", "(I)V");
    jmethodID midMinimumW = env->GetMethodID(clsToggle, "setMinimumWidth", "(I)V");
    jmethodID midMinH = env->GetMethodID(clsToggle, "setMinHeight", "(I)V");
    jmethodID midMinimumH = env->GetMethodID(clsToggle, "setMinimumHeight", "(I)V");
    jmethodID midFocus = env->GetMethodID(clsToggle, "setFocusable", "(Z)V");
    jmethodID midFocusTouch = env->GetMethodID(clsToggle, "setFocusableInTouchMode", "(Z)V");

    gMidSetBackground = env->GetMethodID(clsToggle, "setBackground", "(Landroid/graphics/drawable/Drawable;)V");
    gMidSetClickable = env->GetMethodID(clsToggle, "setClickable", "(Z)V");
    gMidSetLongClickable = env->GetMethodID(clsToggle, "setLongClickable", "(Z)V");
    gMidSetVisibility = env->GetMethodID(clsView, "setVisibility", "(I)V");
    gMidIsChecked = env->GetMethodID(clsToggle, "isChecked", "()Z");
    gMidSetChecked = env->GetMethodID(clsToggle, "setChecked", "(Z)V");
    gMidIsPressed = env->GetMethodID(clsToggle, "isPressed", "()Z");
    gMidSetText = env->GetMethodID(clsToggle, "setText", "(Ljava/lang/CharSequence;)V");
    gMidSetTextOn = env->GetMethodID(clsToggle, "setTextOn", "(Ljava/lang/CharSequence;)V");
    gMidSetTextOff = env->GetMethodID(clsToggle, "setTextOff", "(Ljava/lang/CharSequence;)V");
    gMidSetAlpha = env->GetMethodID(clsToggle, "setAlpha", "(F)V");

    if (cekErrorJNI(env, "GetMethodID Toggle") || !midBtnCtor || !gMidIsChecked || !gMidSetChecked)
    {
        env->DeleteLocalRef(decorToken);
        bersihkanKelas();
        return;
    }

    jobject btn = env->NewObject(clsToggle, midBtnCtor, act);
    if (!btn || cekErrorJNI(env, "new ToggleButton"))
    {
        env->DeleteLocalRef(decorToken);
        bersihkanKelas();
        return;
    }

    env->CallVoidMethod(btn, midAllCaps, JNI_FALSE);
    env->CallVoidMethod(btn, midTextSize, 2, static_cast<jfloat>(12.0f));
    env->CallVoidMethod(btn, midTextColor, static_cast<jint>(0xFFFFFFFFu));
    env->CallVoidMethod(btn, midGravity, 17);
    env->CallVoidMethod(btn, midPadding, 0, 0, 0, 0);
    if (midMinW) env->CallVoidMethod(btn, midMinW, 0);
    if (midMinimumW) env->CallVoidMethod(btn, midMinimumW, 0);
    if (midMinH) env->CallVoidMethod(btn, midMinH, 0);
    if (midMinimumH) env->CallVoidMethod(btn, midMinimumH, 0);
    if (midFocus) env->CallVoidMethod(btn, midFocus, JNI_FALSE);
    if (midFocusTouch) env->CallVoidMethod(btn, midFocusTouch, JNI_FALSE);
    if (gMidSetLongClickable) env->CallVoidMethod(btn, gMidSetLongClickable, JNI_FALSE);
    env->CallVoidMethod(btn, gMidSetChecked, JNI_FALSE);
    setTeksTombol(env, btn, "UNLOCK");

    bool berhasilWM = false;
    if (clsWM != nullptr && clsWMLP != nullptr)
    {
        auto cariMethodWM = [&](const char* nama, const char* sig) -> jmethodID {
            jmethodID m = env->GetMethodID(clsWM, nama, sig);
            if (env->ExceptionCheck() || m == nullptr)
            {
                if (env->ExceptionCheck()) env->ExceptionClear();
                if (clsViewMgr != nullptr)
                {
                    m = env->GetMethodID(clsViewMgr, nama, sig);
                    if (env->ExceptionCheck()) { env->ExceptionClear(); m = nullptr; }
                }
            }
            return m;
        };

        jmethodID midGetWM = env->GetMethodID(clsActivity, "getWindowManager", "()Landroid/view/WindowManager;");
        if (env->ExceptionCheck()) { env->ExceptionClear(); midGetWM = nullptr; }
        jmethodID midAddWM = cariMethodWM("addView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        gMidWmUpdateLayout = cariMethodWM("updateViewLayout", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        gMidWmRemoveView = cariMethodWM("removeView", "(Landroid/view/View;)V");
        jmethodID midWMLPC = env->GetMethodID(clsWMLP, "<init>", "(IIIII)V");
        jfieldID fidX = env->GetFieldID(clsWMLP, "x", "I");
        jfieldID fidY = env->GetFieldID(clsWMLP, "y", "I");
        gFidLpFlags = env->GetFieldID(clsWMLP, "flags", "I");
        jfieldID fidGravity = env->GetFieldID(clsWMLP, "gravity", "I");
        jfieldID fidToken = env->GetFieldID(clsWMLP, "token", "Landroid/os/IBinder;");
        jfieldID fidCutout = env->GetFieldID(clsWMLP, "layoutInDisplayCutoutMode", "I");
        if (env->ExceptionCheck()) { env->ExceptionClear(); fidCutout = nullptr; }

        jint typePanel = bacaStaticIntAtau(env, clsWMLP, "TYPE_APPLICATION_PANEL", 1000);
        jint fNoFocus = bacaStaticIntAtau(env, clsWMLP, "FLAG_NOT_FOCUSABLE", 0x00000008);
        jint fNoModal = bacaStaticIntAtau(env, clsWMLP, "FLAG_NOT_TOUCH_MODAL", 0x00000020);
        jint fInScreen = bacaStaticIntAtau(env, clsWMLP, "FLAG_LAYOUT_IN_SCREEN", 0x00000100);
        jint fSplit = bacaStaticIntAtau(env, clsWMLP, "FLAG_SPLIT_TOUCH", 0x00800000);
        gFlagNotTouchable = bacaStaticIntAtau(env, clsWMLP, "FLAG_NOT_TOUCHABLE", 0x00000010);
        jint flags = fNoFocus | fNoModal | fInScreen | fSplit | gFlagNotTouchable;
        jint fmtTrans = bacaStaticIntAtau(env, clsPF, "TRANSLUCENT", -3);

        if (!cekErrorJNI(env, "WM init") && midGetWM && midAddWM && gMidWmUpdateLayout &&
            gMidWmRemoveView && midWMLPC && fidX && fidY && gFidLpFlags && fidGravity && fidToken)
        {
            jobject wm = env->CallObjectMethod(act, midGetWM);
            jobject lp = env->NewObject(clsWMLP, midWMLPC, wPx, hPx, typePanel, flags, fmtTrans);
            if (!cekErrorJNI(env, "getWM/newLP") && wm != nullptr && lp != nullptr)
            {
                env->SetIntField(lp, fidGravity, 51);
                env->SetIntField(lp, fidX, targetX);
                env->SetIntField(lp, fidY, targetY);
                env->SetObjectField(lp, fidToken, decorToken);
                if (fidCutout != nullptr) env->SetIntField(lp, fidCutout, 1);

                env->CallVoidMethod(wm, midAddWM, btn, lp);
                if (!cekErrorJNI(env, "wm.addView"))
                {
                    gWmRef = env->NewGlobalRef(wm);
                    gBtnRef = env->NewGlobalRef(btn);
                    gBtnWmParamsRef = env->NewGlobalRef(lp);
                    gPakaiWindowManager = true;
                    berhasilWM = true;
                    tulisLog("UI_MODE: WindowManager (TYPE_APPLICATION_PANEL + FLAG_SPLIT_TOUCH)");
                }
            }
            if (lp) env->DeleteLocalRef(lp);
            if (wm) env->DeleteLocalRef(wm);
        }
    }

    bool berhasilFL = false;
    if (!berhasilWM && clsFL != nullptr && clsFLP != nullptr)
    {
        jmethodID midAddContent = env->GetMethodID(clsActivity, "addContentView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        jmethodID midFLCtor = env->GetMethodID(clsFL, "<init>", "(Landroid/content/Context;)V");
        jmethodID midFLAdd = env->GetMethodID(clsFL, "addView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        jmethodID midFLPCtor = env->GetMethodID(clsFLP, "<init>", "(III)V");
        jmethodID midMargins = env->GetMethodID(clsFLP, "setMargins", "(IIII)V");

        if (midAddContent && midFLCtor && midFLAdd && midFLPCtor && midMargins)
        {
            jobject fl = env->NewObject(clsFL, midFLCtor, act);
            jobject flp = env->NewObject(clsFLP, midFLPCtor, wPx, hPx, 51);
            jobject rootLp = env->NewObject(clsFLP, midFLPCtor, -1, -1, 51);
            if (fl && flp && rootLp)
            {
                env->CallVoidMethod(flp, midMargins, targetX, targetY, 0, 0);
                env->CallVoidMethod(fl, midFLAdd, btn, flp);
                env->CallVoidMethod(act, midAddContent, fl, rootLp);
                if (!cekErrorJNI(env, "addContentView FL"))
                {
                    gContainerRef = env->NewGlobalRef(fl);
                    gBtnRef = env->NewGlobalRef(btn);
                    berhasilFL = true;
                    tulisLog("UI_MODE: Fallback FrameLayout");
                }
            }
            if (rootLp) env->DeleteLocalRef(rootLp);
            if (flp) env->DeleteLocalRef(flp);
            if (fl) env->DeleteLocalRef(fl);
        }
    }

    env->DeleteLocalRef(btn);
    env->DeleteLocalRef(decorToken);

    if (berhasilWM || berhasilFL)
    {
        gActivityRef = env->NewGlobalRef(act);
        jclass clsCtx = env->FindClass("android/content/Context");
        if (!cekErrorJNI(env, "FindClass Context") && clsCtx != nullptr)
        {
            jmethodID midGetAppCtx = env->GetMethodID(clsCtx, "getApplicationContext", "()Landroid/content/Context;");
            if (!cekErrorJNI(env, "GetMethodID getApplicationContext") && midGetAppCtx != nullptr)
            {
                jobject appCtx = env->CallObjectMethod(act, midGetAppCtx);
                if (!cekErrorJNI(env, "getApplicationContext") && appCtx != nullptr)
                {
                    if (gAppCtxRef != nullptr) env->DeleteGlobalRef(gAppCtxRef);
                    gAppCtxRef = env->NewGlobalRef(appCtx);
                    env->DeleteLocalRef(appCtx);
                }
            }
            env->DeleteLocalRef(clsCtx);
        }

        gTombolDibuat.store(true);
        terapkanModeTombolDiUI(env, gTargetMode.load());
        char buf[180];
        std::snprintf(buf, sizeof(buf), "Tombol UNLOCK siap! pos=(%d,%d) sz=%dx%d WM=%d",
                      targetX, targetY, wPx, hPx, berhasilWM ? 1 : 0);
        tulisLog(buf);
        antreToast(false, "DffUnlock v0.8 siap!");
        kurasAntreanToastDiUI(env, gActivityRef);
    }
    else
    {
        bersihkanRefTombol(env);
    }
    bersihkanKelas();
}

static void sinkronKotakTombolDiUI(JNIEnv* env)
{
    if (env == nullptr || gBtnRef == nullptr || gTargetMode.load() == 0) return;

    static bool sCari = false;
    static jmethodID sMidLoc = nullptr;
    static jmethodID sMidW = nullptr;
    static jmethodID sMidH = nullptr;
    if (!sCari)
    {
        sCari = true;
        jclass clsView = env->FindClass("android/view/View");
        if (!cekErrorJNI(env, "FindClass View") && clsView != nullptr)
        {
            sMidLoc = env->GetMethodID(clsView, "getLocationOnScreen", "([I)V");
            sMidW = env->GetMethodID(clsView, "getWidth", "()I");
            sMidH = env->GetMethodID(clsView, "getHeight", "()I");
            cekErrorJNI(env, "GetMethodID View loc");
            env->DeleteLocalRef(clsView);
        }
    }
    if (!sMidLoc || !sMidW || !sMidH) return;

    jint w = env->CallIntMethod(gBtnRef, sMidW);
    jint h = env->CallIntMethod(gBtnRef, sMidH);
    if (cekErrorJNI(env, "btn wh") || w <= 0 || h <= 0) return;

    jintArray arr = env->NewIntArray(2);
    if (arr == nullptr) return;
    env->CallVoidMethod(gBtnRef, sMidLoc, arr);
    jint scr[2] = { 0, 0 };
    if (!cekErrorJNI(env, "btn loc"))
        env->GetIntArrayRegion(arr, 0, 2, scr);
    env->DeleteLocalRef(arr);

    if (scr[0] != gPrevKotak[0] || scr[1] != gPrevKotak[1] || w != gPrevKotak[2] || h != gPrevKotak[3])
    {
        gPrevKotak[0] = scr[0];
        gPrevKotak[1] = scr[1];
        gPrevKotak[2] = w;
        gPrevKotak[3] = h;
        float pad = static_cast<float>((w < h) ? w : h) * 0.2f;
        if (pad < 12.0f) pad = 12.0f;
        gKotakUnlock.x1.store(static_cast<float>(scr[0]));
        gKotakUnlock.y1.store(static_cast<float>(scr[1]));
        gKotakUnlock.x2.store(static_cast<float>(scr[0] + w));
        gKotakUnlock.y2.store(static_cast<float>(scr[1] + h));
        gKotakUnlock.pad.store(pad);
        gKotakUnlock.siap.store(true);
    }
}

static void pollTombolDiUI(void*)
{
    LepasTaskGuard lepas;
    if (aml == nullptr || !gTombolDibuat.load()) return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (env == nullptr) return;

    if (gMintaVibro.exchange(false))
        if (gBisaDoVibro) aml->DoVibro(25);
    kurasAntreanToastDiUI(env, gActivityRef);

    if (gBtnRef == nullptr || !gMidIsChecked || !gMidSetChecked) return;

    int mode = gTargetMode.load();
    if (mode != gUiModeApplied)
        terapkanModeTombolDiUI(env, mode);
    if (mode == 0) return;

    sinkronKotakTombolDiUI(env);

    jboolean dicek = env->CallBooleanMethod(gBtnRef, gMidIsChecked);
    if (cekErrorJNI(env, "isChecked")) return;
    jboolean ditekan = JNI_FALSE;
    if (gMidIsPressed != nullptr)
    {
        ditekan = env->CallBooleanMethod(gBtnRef, gMidIsPressed);
        if (cekErrorJNI(env, "isPressed")) ditekan = JNI_FALSE;
    }

    bool picu = false;
    if (ditekan == JNI_TRUE)
    {
        if (!gBtnWasPressed) { gBtnWasPressed = true; gBtnFiredWhileHeld = true; picu = true; }
    }
    else
    {
        if (dicek == JNI_TRUE && !gBtnFiredWhileHeld) picu = true;
        gBtnWasPressed = false;
        gBtnFiredWhileHeld = false;
    }

    if (dicek == JNI_TRUE)
    {
        env->CallVoidMethod(gBtnRef, gMidSetChecked, JNI_FALSE);
        cekErrorJNI(env, "setChecked(false)");
    }

    std::int64_t nowMs = waktuSekarangMs();
    bool echoRilis = (ditekan != JNI_TRUE && dicek == JNI_TRUE && (nowMs - gLastTouchHitMs.load() < 350));
    if (picu && !echoRilis)
    {
        if (gBisaDoVibro) aml->DoVibro(25);
        gMintaExport.store(true);
        tulisLogRawLine("TOMBOL UNLOCK DIKETUK (UI)", false, true);
    }
}

static void prosesMultiTouchUnlock(double sekarang)
{
    if (!gTombolDibuat.load() || gTargetMode.load() == 0 || !gKotakUnlock.siap.load()) return;
    if (gFnTouchIsDown == nullptr || gFnTouchGetPos == nullptr) return;

    float x1 = gKotakUnlock.x1.load(), y1 = gKotakUnlock.y1.load();
    float x2 = gKotakUnlock.x2.load(), y2 = gKotakUnlock.y2.load();
    float p = gKotakUnlock.pad.load();

    for (int i = 0; i < 5; ++i)
    {
        bool down = gFnTouchIsDown(i);
        if (down && !gTouchWasDown[i])
        {
            DffVec2 pos = gFnTouchGetPos(i);
            if (pos.x >= x1 - p && pos.x <= x2 + p && pos.y >= y1 - p && pos.y <= y2 + p)
            {
                if (sekarang - gWaktuTouchTerakhir >= 0.30)
                {
                    gWaktuTouchTerakhir = sekarang;
                    gLastTouchHitMs.store(waktuSekarangMs());
                    gMintaVibro.store(true);
                    gMintaExport.store(true);
                    tulisLogRawLine("TOMBOL UNLOCK DIKETUK (multi-touch)", false, true);
                }
            }
        }
        gTouchWasDown[i] = down;
    }
}

// =======================================================
// 13. HOOK CGame::Process() & TITIK MASUK
// =======================================================
static void Hook_CGameProcess()
{
    if (Orig_CGameProcess != nullptr) Orig_CGameProcess();

    if (!gGameLoopPernahJalan)
    {
        gGameLoopPernahJalan = true;
        tulisLog("CGame::Process() berjalan!");
    }
    if (!gCfg.aktif || aml == nullptr || !gBisaPushUI) return;

    double sekarang = waktuSekarangDetik();

    if (!gSudahInitSimbol && gFnFindPlayerPed != nullptr && gFnFindPlayerPed(0) != nullptr)
    {
        gSudahInitSimbol = true;
        void* handle = aml->GetLibHandle("libGTASA.so");
        if (handle == nullptr) handle = dlopen("libGTASA.so", RTLD_NOLOAD);
        if (handle != nullptr)
            resolveTabelMesin(handle);
    }

    if (sekarang - gWaktuScanTargetTerakhir >= 0.20)
    {
        gWaktuScanTargetTerakhir = sekarang;
        int mode = 0, kind = VK_NONE;
        float dist = -1.0f;
        (void)cariTargetKendaraan(&mode, &kind, &dist);
        if (mode == 0 && gCfg.selaluTampil) mode = 3;
        gTargetMode.store(mode);
        gTargetKind.store(kind);
    }

    if (gMintaExport.exchange(false) && (sekarang - gWaktuExportTerakhir >= 0.45))
    {
        gWaktuExportTerakhir = sekarang;
        int mode = 0, kind = VK_NONE;
        float dist = -1.0f;
        void* ent = cariTargetKendaraan(&mode, &kind, &dist);
        prosesUnlockKendaraan(ent, mode, kind);
    }

    prosesMultiTouchUnlock(sekarang);

    if (!gTombolDibuat.load())
    {
        if (sekarang - gWaktuCobaBuat >= 1.0 && !gTaskSedangJalan.exchange(true))
        {
            gWaktuCobaBuat = sekarang;
            if (!aml->PushToJavaUIThread(buatTombolDiUI, nullptr))
                gTaskSedangJalan.store(false);
        }
    }
    else
    {
        if (sekarang - gWaktuPollTerakhir >= 0.04 && !gTaskSedangJalan.exchange(true))
        {
            gWaktuPollTerakhir = sekarang;
            if (!aml->PushToJavaUIThread(pollTombolDiUI, nullptr))
                gTaskSedangJalan.store(false);
        }
    }
}

extern "C" void OnModLoad()
{
    if (aml == nullptr) return;
    const char* rawPath = aml->GetConfigPath();
    if (rawPath == nullptr || rawPath[0] == '\0') return;

    gPathConfigDir = rawPath;
    if (gPathConfigDir.back() != '/') gPathConfigDir += '/';
    gPathIni = gPathConfigDir + "DffUnlock.ini";
    gPathLog = gPathConfigDir + "DffUnlock_log.txt";
    gPathRecon = gPathConfigDir + "DffUnlock_recon.txt";

    salinCStrAman(gPathLogCStr, sizeof(gPathLogCStr), gPathLog.c_str());
    salinCStrAman(gPathReconCStr, sizeof(gPathReconCStr), gPathRecon.c_str());

    tulisLogRawLine("=== DFF UNLOCK v0.9 DIMUAT ===", true, true);
    tulisLogRawLine("BUILD_TAG: DffUnlock_v0_9_main.cpp (from v0.8, VB/IB/attr/mat/frame-name recon)", false, true);
    tulisReconRawLine("=== DFF UNLOCK v0.9 DIAGNOSTIK ===", true, true);
    muatConfig(gPathIni);
    cekSemuaSlotAML();
    siapkanFolderOutput();

    if (!gCfg.aktif)
    {
        tulisLog("Mod nonaktif di DffUnlock.ini (Aktif=0).");
        return;
    }

    void* handle = aml->GetLibHandle("libGTASA.so");
    if (handle == nullptr) handle = dlopen("libGTASA.so", RTLD_NOLOAD);
    if (handle == nullptr)
    {
        tulisLog("GAGAL: handle libGTASA.so NULL.");
        return;
    }

    muatSimbolDasarDanExport(handle);
    pasangWatchdogSigusr2();

    std::uintptr_t addrProcess = cariSimbol(handle, "_ZN5CGame7ProcessEv");
    if (addrProcess == 0)
    {
        tulisLog("GAGAL: simbol _ZN5CGame7ProcessEv tidak ditemukan.");
        return;
    }

    bool ok = aml->Hook(
        reinterpret_cast<void*>(addrProcess),
        reinterpret_cast<void*>(Hook_CGameProcess),
        reinterpret_cast<void**>(&Orig_CGameProcess));
    tulisLogRawLine((ok && Orig_CGameProcess != nullptr)
                    ? "Hook CGame::Process() BERHASIL dipasang!"
                    : "GAGAL memasang Hook CGame::Process().",
                    false, true);

    __android_log_print(ANDROID_LOG_INFO, "DffUnlock", "DffUnlock v0.9 loaded.");
}
