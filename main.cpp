#include <mod/amlmod.h>
#include <android/log.h>
#include <jni.h>
#include <atomic>
#include <cmath>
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
#include <link.h>
#include <mutex>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <type_traits>
#include <unistd.h>

MYMOD(net.higokumaruu.dffunlock, DFF Unlock Recon, 0.1, Higokumaruu)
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
    bool selaluTampil = false; // 0=kontekstual (naik/dekat kendaraan), 1=selalu muncul
    float jarakDeteksi = 6.5f; // radius deteksi kendaraan terdekat saat jalan kaki (meter)
    int lebarDp = 86;
    int tinggiDp = 40;
    int transparansi = 88;
    int posX = -1; // -1 = posisi otomatis
    int posY = -1;
};

static PengaturanDffUnlock gCfg;

static std::string gPathConfigDir;
static std::string gPathIni;
static std::string gPathLog;
static std::string gPathRecon;
static std::string gPathReconMirror;
static std::string gWritableUnprotectedDir;

// =======================================================
// 2. STATE RUNTIME, JNI OVERLAY & SINKRONISASI
// =======================================================
// Mode tombol kontekstual: 0=HIDE, 1=IN_VEH, 2=NEAR_VEH, 3=IDLE (jika SelaluTampil=1)
static std::atomic<int> gTargetMode(0);
static std::atomic<int> gTargetKind(0);
static std::atomic<bool> gMintaRecon(false);
static std::atomic<bool> gMintaVibro(false);
static std::atomic<bool> gTombolDibuat(false);
static std::atomic<bool> gTaskSedangJalan(false);
static std::atomic<int> gLayarW(2400);
static std::atomic<int> gLayarH(1080);
static std::atomic<std::int64_t> gLastTouchHitMs(0);

// Antrean toast aman lintas thread (dikuras di Java UI thread via JNI Toast)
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
static int gReconCounter = 0;
static bool gSudahLogTungguActivity = false;
static bool gSudahLogTungguToken = false;
static bool gGameLoopPernahJalan = false;
static bool gSudahReconAwal = false;
static double gWaktuCobaBuat = -10.0;
static double gWaktuPollTerakhir = -10.0;
static double gWaktuScanTargetTerakhir = -10.0;
static double gWaktuReconTerakhir = -10.0;

// Referensi JNI (hanya disentuh di UI thread)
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
struct CVector
{
    float x;
    float y;
    float z;
};

struct DffVec2
{
    float x;
    float y;
};

struct KamuiColBox
{
    CVector m_vecMin;
    CVector m_vecMax;
};

using FnGameProcess = void (*)();
using FnFindPlayerPed = void* (*)(int);
using FnFindPlayerVehicle = void* (*)(int, bool);
using FnFindPlayerCoors = CVector (*)(int);
using FnFindObjectsInRange = void (*)(const CVector*, float, bool, short*, short, void**, bool, bool, bool, bool, bool);
using FnGetBoundCentre = void (*)(void*, CVector*);
using FnGetColModel = void* (*)(void*);
using FnRpAnimClumpIsInit = int (*)(void*);
using FnTouchIsDown = bool (*)(int);
using FnTouchGetPos = DffVec2 (*)(int);

static FnGameProcess Orig_CGameProcess = nullptr;
static FnFindPlayerPed gFnFindPlayerPed = nullptr;
static FnFindPlayerVehicle gFnFindPlayerVehicle = nullptr;
static FnFindPlayerCoors gFnFindPlayerCoors = nullptr;
static FnFindObjectsInRange gFnFindObjectsInRange = nullptr;
static FnGetBoundCentre gFnGetBoundCentre = nullptr;
static FnGetColModel gFnGetColModel = nullptr;
static FnRpAnimClumpIsInit gFnRpAnimClumpIsInit = nullptr;
static FnTouchIsDown gFnTouchIsDown = nullptr;
static FnTouchGetPos gFnTouchGetPos = nullptr;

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
static std::uintptr_t gZtvPed = 0;
static std::uintptr_t gZtvPlayerPed = 0;
static std::uintptr_t gZtvObject = 0;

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
// 4. BANTUAN WAKTU, TEKS, MEMORI AMAN, LOG & TOAST JNI
// =======================================================
static double waktuSekarangDetik()
{
    struct timespec ts;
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
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float batasiFloat(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static std::string rapikanTeks(const std::string& teks)
{
    std::size_t a = teks.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    std::size_t b = teks.find_last_not_of(" \t\r\n");
    return teks.substr(a, b - a + 1);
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

static void tulisBarisFile(const std::string& path, const char* pesan, bool timpaBaru)
{
    if (path.empty() || pesan == nullptr) return;
    FILE* f = std::fopen(path.c_str(), timpaBaru ? "w" : "a");
    if (f == nullptr) return;
    std::fprintf(f, "%s\n", pesan);
    std::fclose(f);
}

static void tulisLog(const char* pesan, bool timpaBaru = false)
{
    if (gPathLog.empty() || pesan == nullptr) return;
    FILE* f = std::fopen(gPathLog.c_str(), timpaBaru ? "w" : "a");
    if (f == nullptr) return;
    std::fprintf(f, "[%.2fs] %s\n", waktuSekarangDetik(), pesan);
    std::fclose(f);
}

static void tulisRecon(const char* pesan, bool timpaBaru = false)
{
    tulisBarisFile(gPathRecon, pesan, timpaBaru);
    if (!gPathReconMirror.empty() && gPathReconMirror != gPathRecon)
    {
        tulisBarisFile(gPathReconMirror, pesan, timpaBaru);
    }
}

static void hexDumpAman(const char* judul, std::uintptr_t addr, std::size_t len)
{
    if (len > 256) len = 256;
    unsigned char buf[256] = {};
    char head[160];
    if (!bacaMemAman(addr, buf, len))
    {
        std::snprintf(head, sizeof(head), "%s @ 0x%llX -> GAGAL BACA",
                      judul, static_cast<unsigned long long>(stripTbiPtr(addr)));
        tulisRecon(head);
        return;
    }
    std::snprintf(head, sizeof(head), "%s @ 0x%llX (%zu byte):",
                  judul, static_cast<unsigned long long>(stripTbiPtr(addr)), len);
    tulisRecon(head);

    for (std::size_t off = 0; off < len; off += 16)
    {
        char line[140];
        int p = std::snprintf(line, sizeof(line), " +%02zX: ", off);
        for (std::size_t k = 0; k < 16 && (off + k) < len; ++k)
        {
            p += std::snprintf(line + p, sizeof(line) - static_cast<std::size_t>(p),
                               "%02X ", buf[off + k]);
        }
        p += std::snprintf(line + p, sizeof(line) - static_cast<std::size_t>(p), " |");
        for (std::size_t k = 0; k < 16 && (off + k) < len; ++k)
        {
            unsigned char c = buf[off + k];
            line[p++] = (c >= 32 && c <= 126) ? static_cast<char>(c) : '.';
        }
        line[p++] = '|';
        line[p] = '\0';
        tulisRecon(line);
    }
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
        "(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;"
    );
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

    jint durasi = panjang ? 1 : 0; // Toast.LENGTH_LONG / Toast.LENGTH_SHORT
    jobject toastObj = env->CallStaticObjectMethod(clsToast, midMakeText, ctx, jTeks, durasi);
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
    {
        tampilkanToastDiUI(env, ctx, lokal[i].teks.c_str(), lokal[i].panjang);
    }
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
// 5. BACA / BUAT DffUnlock.ini
// =======================================================
static void buatConfigBawaan(const std::string& pathIni)
{
    FILE* f = std::fopen(pathIni.c_str(), "w");
    if (f == nullptr) return;
    std::fprintf(f, "[Umum]\nAktif=%d\nSelaluTampil=%d\nJarakDeteksi=%.1f\n\n",
                 gCfg.aktif ? 1 : 0, gCfg.selaluTampil ? 1 : 0, gCfg.jarakDeteksi);
    std::fprintf(f, "[Tombol]\nLebarDp=%d\nTinggiDp=%d\nTransparansi=%d\nPosX=%d\nPosY=%d\n",
                 gCfg.lebarDp, gCfg.tinggiDp, gCfg.transparansi, gCfg.posX, gCfg.posY);
    std::fclose(f);
}

static void muatConfig(const std::string& pathIni)
{
    FILE* f = std::fopen(pathIni.c_str(), "r");
    if (f == nullptr)
    {
        buatConfigBawaan(pathIni);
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
    }
    std::fclose(f);
    gAlphaSiap = static_cast<float>(gCfg.transparansi) / 100.0f;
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
// 7. PROBE FOLDER android_unprotected (BACA/TULIS/ISI)
// =======================================================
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

static void probeSatuFolder(const char* label, const std::string& dir, bool bolehJadiMirror)
{
    struct stat st{};
    int sr = stat(dir.c_str(), &st);
    char line[320];
    if (sr != 0)
    {
        std::snprintf(line, sizeof(line), "DIR [%s] %s -> TIDAK ADA (%s)",
                      label, dir.c_str(), std::strerror(errno));
        tulisRecon(line);
        return;
    }
    bool isDir = S_ISDIR(st.st_mode);
    bool canR = (access(dir.c_str(), R_OK) == 0);
    bool canW = (access(dir.c_str(), W_OK) == 0);
    std::string writeErr;
    bool realWrite = isDir ? tesTulisFile(dir, &writeErr) : false;

    std::snprintf(line, sizeof(line), "DIR [%s] %s -> isDir=%d R=%d W=%d realWrite=%d%s%s",
                  label, dir.c_str(), isDir ? 1 : 0, canR ? 1 : 0, canW ? 1 : 0, realWrite ? 1 : 0,
                  realWrite ? "" : " err=", realWrite ? "" : writeErr.c_str());
    tulisRecon(line);

    if (bolehJadiMirror && realWrite && gWritableUnprotectedDir.empty())
    {
        gWritableUnprotectedDir = dir;
        if (gWritableUnprotectedDir.back() != '/') gWritableUnprotectedDir += '/';
    }

    if (isDir && canR)
    {
        DIR* dp = opendir(dir.c_str());
        if (dp != nullptr)
        {
            std::string entries;
            int count = 0;
            struct dirent* de;
            while ((de = readdir(dp)) != nullptr && count < 14)
            {
                if (std::strcmp(de->d_name, ".") == 0 || std::strcmp(de->d_name, "..") == 0)
                    continue;
                if (!entries.empty()) entries += ", ";
                entries += de->d_name;
                ++count;
            }
            closedir(dp);
            if (!entries.empty())
            {
                std::snprintf(line, sizeof(line), " ISI(%d%s): %s",
                              count, (count >= 14) ? "+" : "", entries.c_str());
                tulisRecon(line);
            }
        }
    }
}

static void jalankanProbeFolderUnprotected()
{
    // Cari dulu folder android_unprotected yang bisa ditulis untuk mirror recon
    const char* kMirrorCands[] = {
        "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files",
        "/storage/emulated/0/android_unprotected/com.rockstargames.gtasa/files",
        "/storage/emulated/0/android_unprotected/files",
        "/storage/emulated/0/android_unprotected"
    };
    for (int i = 0; i < 4; ++i)
    {
        std::string err;
        struct stat st{};
        if (stat(kMirrorCands[i], &st) == 0 && S_ISDIR(st.st_mode) && tesTulisFile(kMirrorCands[i], &err))
        {
            std::string p = kMirrorCands[i];
            if (p.back() != '/') p += '/';
            p += "DffUnlock_recon.txt";
            gPathReconMirror = p;
            gWritableUnprotectedDir = kMirrorCands[i];
            if (gWritableUnprotectedDir.back() != '/') gWritableUnprotectedDir += '/';
            break;
        }
    }

    tulisRecon("=== DFF UNLOCK RECON v0.1 (ARM64 / AML 1.4) ===", true);
    char head[320];
    std::snprintf(head, sizeof(head), "AML GetConfigPath: %s", gPathConfigDir.c_str());
    tulisRecon(head);
    if (!gPathReconMirror.empty())
    {
        std::snprintf(head, sizeof(head), "MIRROR RECON : %s", gPathReconMirror.c_str());
        tulisRecon(head);
    }
    tulisRecon("");
    tulisRecon("--- [1] PROBE FOLDER & android_unprotected ---");

    probeSatuFolder("AML_CONFIG", gPathConfigDir, false);
    probeSatuFolder("UNPROT_DATA_FILES", "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files", true);
    probeSatuFolder("UNPROT_TEXDB", "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files/texdb", false);
    probeSatuFolder("UNPROT_MODELS", "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files/models", false);
    probeSatuFolder("UNPROT_MODS", "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files/mods", false);
    probeSatuFolder("UNPROT_CONFIGS", "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa/files/configs", false);
    probeSatuFolder("UNPROT_DATA_ROOT", "/storage/emulated/0/android_unprotected/data/com.rockstargames.gtasa", false);
    probeSatuFolder("UNPROT_PKG_FILES", "/storage/emulated/0/android_unprotected/com.rockstargames.gtasa/files", true);
    probeSatuFolder("UNPROT_FILES", "/storage/emulated/0/android_unprotected/files", true);
    probeSatuFolder("UNPROT_ROOT", "/storage/emulated/0/android_unprotected", true);
    probeSatuFolder("SDCARD_UNPROT", "/sdcard/android_unprotected/data/com.rockstargames.gtasa/files", false);
    probeSatuFolder("ANDROID_DATA_CHECK", "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files", false);
}

// =======================================================
// 8. PEMINDAI SIMBOL ELF libGTASA.SO + RESOLVER TABEL
// =======================================================
static std::uintptr_t cariSimbol(void* handle, const char* nama)
{
    if (handle == nullptr || nama == nullptr) return 0;
    std::uintptr_t addr = (aml != nullptr) ? aml->GetSym(handle, nama) : 0;
    if (addr == 0) addr = reinterpret_cast<std::uintptr_t>(dlsym(handle, nama));
    return addr;
}

static int scanElfDffCallback(struct dl_phdr_info* info, size_t, void*)
{
    if (info == nullptr || info->dlpi_name == nullptr) return 0;
    if (std::strstr(info->dlpi_name, "libGTASA.so") == nullptr) return 0;
    if (info->dlpi_phdr == nullptr || info->dlpi_phnum == 0)
    {
        tulisRecon("ELF_SCAN GAGAL: phdr kosong.");
        return 1;
    }

    struct Rentang { std::uintptr_t awal; std::uintptr_t akhir; };
    Rentang seg[16] = {};
    int jmlSeg = 0;
    std::uintptr_t baseAddr = static_cast<std::uintptr_t>(info->dlpi_addr);
    std::uintptr_t dynAddr = 0;

    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i)
    {
        const ElfW(Phdr)& ph = info->dlpi_phdr[i];
        std::uintptr_t s = baseAddr + static_cast<std::uintptr_t>(ph.p_vaddr);
        if (ph.p_type == PT_LOAD && (ph.p_flags & PF_R) != 0 && jmlSeg < 16)
            seg[jmlSeg++] = { s, s + static_cast<std::uintptr_t>(ph.p_memsz) };
        else if (ph.p_type == PT_DYNAMIC)
            dynAddr = s;
    }

    auto dalamRentang = [&](std::uintptr_t addr, std::size_t len) -> bool {
        for (int i = 0; i < jmlSeg; ++i)
            if (addr >= seg[i].awal && addr <= seg[i].akhir && len <= (seg[i].akhir - addr))
                return true;
        return false;
    };
    auto fixAddr = [&](std::uintptr_t p) -> std::uintptr_t {
        if (p == 0) return 0;
        if (dalamRentang(p, 1)) return p;
        if (p <= UINTPTR_MAX - baseAddr && dalamRentang(baseAddr + p, 1)) return baseAddr + p;
        return 0;
    };

    if (dynAddr == 0 || !dalamRentang(dynAddr, sizeof(ElfW(Dyn))))
    {
        tulisRecon("ELF_SCAN GAGAL: PT_DYNAMIC tidak terbaca.");
        return 1;
    }

    std::uintptr_t symtabRaw = 0, strtabRaw = 0, hashRaw = 0, gnuHashRaw = 0;
    std::size_t strSz = 0;
    const ElfW(Dyn)* dyn = reinterpret_cast<const ElfW(Dyn)*>(dynAddr);
    for (std::size_t k = 0; k < 256; ++k)
    {
        if (!dalamRentang(dynAddr + k * sizeof(ElfW(Dyn)), sizeof(ElfW(Dyn)))) break;
        if (dyn[k].d_tag == DT_NULL) break;
        switch (dyn[k].d_tag)
        {
            case DT_SYMTAB: symtabRaw = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_STRTAB: strtabRaw = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_STRSZ: strSz = static_cast<std::size_t>(dyn[k].d_un.d_val); break;
            case DT_HASH: hashRaw = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_GNU_HASH: gnuHashRaw = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            default: break;
        }
    }

    std::uintptr_t symtabAddr = fixAddr(symtabRaw);
    std::uintptr_t strtabAddr = fixAddr(strtabRaw);
    std::uintptr_t hashAddr = fixAddr(hashRaw);
    std::uintptr_t gnuHashAddr = fixAddr(gnuHashRaw);
    if (symtabAddr == 0 || strtabAddr == 0 || strSz == 0)
    {
        tulisRecon("ELF_SCAN GAGAL: SYMTAB/STRTAB tidak lengkap.");
        return 1;
    }

    std::uint32_t jmlSym = 0;
    if (hashAddr != 0 && dalamRentang(hashAddr, 8))
    {
        jmlSym = reinterpret_cast<const std::uint32_t*>(hashAddr)[1];
    }
    else if (gnuHashAddr != 0 && dalamRentang(gnuHashAddr, 16))
    {
        const std::uint32_t* gh = reinterpret_cast<const std::uint32_t*>(gnuHashAddr);
        std::uint32_t nbuckets = gh[0], symoffset = gh[1], bloomSize = gh[2];
        std::uintptr_t bucketsAddr = gnuHashAddr + 16u + static_cast<std::uintptr_t>(bloomSize) * sizeof(ElfW(Addr));
        if (nbuckets > 0 && nbuckets < 200000u && bloomSize < 200000u &&
            dalamRentang(bucketsAddr, static_cast<std::size_t>(nbuckets) * 4u))
        {
            const std::uint32_t* buckets = reinterpret_cast<const std::uint32_t*>(bucketsAddr);
            std::uint32_t maxIdx = 0;
            for (std::uint32_t b = 0; b < nbuckets; ++b)
                if (buckets[b] > maxIdx) maxIdx = buckets[b];
            if (maxIdx < symoffset) jmlSym = symoffset;
            else
            {
                const std::uint32_t* chains = buckets + nbuckets;
                while (maxIdx < 200000u)
                {
                    if (!dalamRentang(reinterpret_cast<std::uintptr_t>(&chains[maxIdx - symoffset]), 4u)) break;
                    std::uint32_t h = chains[maxIdx - symoffset];
                    ++maxIdx;
                    if ((h & 1u) != 0u) break;
                }
                jmlSym = maxIdx;
            }
        }
    }

    char head[180];
    std::snprintf(head, sizeof(head), "libGTASA.so base=0x%llX totalSym=%u",
                  static_cast<unsigned long long>(baseAddr), jmlSym);
    tulisRecon(head);
    if (jmlSym == 0 || jmlSym > 200000u) return 1;

    auto adaKata = [](const char* s, const char* const* list, int jml) -> bool {
        for (int k = 0; k < jml; ++k)
            if (std::strstr(s, list[k]) != nullptr) return true;
        return false;
    };

    const char* kRwStream[] = {
        "RwStream", "RpClumpStream", "RpGeometryStream", "RpMaterialStream",
        "RwTextureStream", "RpClumpForAll", "RpClumpClone", "RpClumpDestroy",
        "RpGeometry", "RpAtomic", "RwFrame", "RwOsGetFileInterface", "RwEngine"
    };
    const char* kModelInfo[] = {
        "CModelInfo", "ms_modelInfoPtrs", "CVehicleModelInfo", "CBaseModelInfo",
        "CAtomicModelInfo", "CClumpModelInfo"
    };
    const char* kStreamFile[] = {
        "CStreaming", "CdStream", "CFileMgr", "OS_File", "LoadClump",
        "LoadObjectInstance", "AddImageToList", "ms_files"
    };
    const char* kVisSkin[] = {
        "RpSkin", "RpHAnim", "RpMatFX", "RpUVAnim", "CVisibilityPlugins", "SetClump"
    };
    const char* kLockHint[] = {
        "Encrypt", "Decrypt", "Crypto", "Cipher", "Compress", "Decompress",
        "Zlib", "Unlock", "Protect"
    };

    int cRw = 0, tRw = 0;
    int cMi = 0, tMi = 0;
    int cSf = 0, tSf = 0;
    int cVs = 0, tVs = 0;
    int cLk = 0, tLk = 0;

    for (std::uint32_t i = 0; i < jmlSym; ++i)
    {
        std::uintptr_t entry = symtabAddr + static_cast<std::uintptr_t>(i) * sizeof(ElfW(Sym));
        if (!dalamRentang(entry, sizeof(ElfW(Sym)))) break;
        const ElfW(Sym)& sym = *reinterpret_cast<const ElfW(Sym)*>(entry);
        if (sym.st_shndx == SHN_UNDEF || sym.st_name == 0 || sym.st_name >= strSz) continue;

        std::uintptr_t strPtr = strtabAddr + static_cast<std::uintptr_t>(sym.st_name);
        std::size_t sisa = strSz - static_cast<std::size_t>(sym.st_name);
        std::size_t maxCek = (sisa < 256u) ? sisa : 256u;
        if (!dalamRentang(strPtr, maxCek)) continue;

        const char* nama = reinterpret_cast<const char*>(strPtr);
        if (std::memchr(nama, '\0', maxCek) == nullptr) continue;
        unsigned tipe = static_cast<unsigned>(sym.st_info & 0x0Fu);
        unsigned long long val = static_cast<unsigned long long>(sym.st_value);

        auto logSym = [&](const char* tag, int& c, int& t, int maxLog) {
            ++t;
            if (c < maxLog)
            {
                char buf[340];
                std::snprintf(buf, sizeof(buf), "%s [t=%u off=0x%llX] %s", tag, tipe, val, nama);
                tulisRecon(buf);
                ++c;
            }
        };

        if (adaKata(nama, kRwStream, static_cast<int>(sizeof(kRwStream) / sizeof(kRwStream[0]))))
            logSym("RW_STREAM", cRw, tRw, 180);
        else if (adaKata(nama, kModelInfo, static_cast<int>(sizeof(kModelInfo) / sizeof(kModelInfo[0]))))
            logSym("MODEL_INFO", cMi, tMi, 120);
        else if (adaKata(nama, kStreamFile, static_cast<int>(sizeof(kStreamFile) / sizeof(kStreamFile[0]))))
            logSym("STREAM_FILE", cSf, tSf, 140);
        else if (adaKata(nama, kVisSkin, static_cast<int>(sizeof(kVisSkin) / sizeof(kVisSkin[0]))))
            logSym("VIS_SKIN", cVs, tVs, 100);
        else if (adaKata(nama, kLockHint, static_cast<int>(sizeof(kLockHint) / sizeof(kLockHint[0]))))
            logSym("LOCK_HINT", cLk, tLk, 80);
    }

    char ringkas[200];
    std::snprintf(ringkas, sizeof(ringkas),
                  "ELF_SCAN SELESAI: RW=%d/%d MI=%d/%d SF=%d/%d VS=%d/%d LK=%d/%d",
                  cRw, tRw, cMi, tMi, cSf, tSf, cVs, tVs, cLk, tLk);
    tulisRecon(ringkas);
    return 1;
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
    // 1) Resolve CStreaming::ms_aInfoForModel via GOT ADRP+LDR (teruji di AML 1.4 ARM64)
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

    // 2) Resolve CModelInfo::ms_modelInfoPtrs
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

    // 3) Resolve CStreaming::ms_files (daftar arsip .img)
    gPtrStreamingFiles = cariSimbol(handle, "_ZN10CStreaming8ms_filesE");

    char buf[220];
    std::snprintf(buf, sizeof(buf),
                  "TABLES: streamingInfo=0x%llX (%s) | modelInfoPtrs=0x%llX (%s) | ms_files=0x%llX",
                  static_cast<unsigned long long>(gPtrStreamingInfoBase), gStreamingInfoSrc.c_str(),
                  static_cast<unsigned long long>(gPtrModelInfoPtrs), gModelInfoSrc.c_str(),
                  static_cast<unsigned long long>(gPtrStreamingFiles));
    tulisRecon(buf);
}

static void muatSimbolDasar(void* handle)
{
    gFnFindPlayerPed = reinterpret_cast<FnFindPlayerPed>(cariSimbol(handle, "_Z13FindPlayerPedi"));
    gFnFindPlayerVehicle = reinterpret_cast<FnFindPlayerVehicle>(cariSimbol(handle, "_Z17FindPlayerVehicleib"));
    gFnFindPlayerCoors = reinterpret_cast<FnFindPlayerCoors>(cariSimbol(handle, "_Z15FindPlayerCoorsi"));
    gFnFindObjectsInRange = reinterpret_cast<FnFindObjectsInRange>(
        cariSimbol(handle, "_ZN6CWorld18FindObjectsInRangeERK7CVectorfbPssPP7CEntitybbbbb"));
    gFnGetBoundCentre = reinterpret_cast<FnGetBoundCentre>(cariSimbol(handle, "_ZNK7CEntity14GetBoundCentreER7CVector"));
    gFnGetColModel = reinterpret_cast<FnGetColModel>(cariSimbol(handle, "_ZN7CEntity11GetColModelEv"));
    gFnRpAnimClumpIsInit = reinterpret_cast<FnRpAnimClumpIsInit>(
        cariSimbol(handle, "_Z29RpAnimBlendClumpIsInitializedP7RpClump"));
    gFnTouchIsDown = reinterpret_cast<FnTouchIsDown>(cariSimbol(handle, "_ZN15CTouchInterface11IsTouchDownEi"));
    gFnTouchGetPos = reinterpret_cast<FnTouchGetPos>(cariSimbol(handle, "_ZN15CTouchInterface16GetTouchPositionEi"));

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
    gZtvPed = cariSimbol(handle, "_ZTV4CPed");
    gZtvPlayerPed = cariSimbol(handle, "_ZTV10CPlayerPed");
    gZtvObject = cariSimbol(handle, "_ZTV7CObject");

    char buf[200];
    std::snprintf(buf, sizeof(buf),
                  "BASE_SYM ped=%d veh=%d coors=%d range=%d bc=%d col=%d touch=%d/%d",
                  gFnFindPlayerPed != nullptr, gFnFindPlayerVehicle != nullptr,
                  gFnFindPlayerCoors != nullptr, gFnFindObjectsInRange != nullptr,
                  gFnGetBoundCentre != nullptr, gFnGetColModel != nullptr,
                  gFnTouchIsDown != nullptr, gFnTouchGetPos != nullptr);
    tulisLog(buf);
}

// =======================================================
// 9. DETEKSI TARGET KENDARAAN & RECON MEMORI AMAN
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
    CVector plcPos = {};
    if (bacaMemAman(addr + 0x08, &plcPos, sizeof(plcPos)) && apakahKoordValid(plcPos))
    {
        *outPos = plcPos;
        return true;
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
        float dx = vp.x - cjPos.x;
        float dy = vp.y - cjPos.y;
        float dz = vp.z - cjPos.z;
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

static void cetakStringsAsciiDariBuffer(const char* label, const unsigned char* buf, std::size_t len)
{
    std::string hasil;
    std::size_t i = 0;
    while (i < len)
    {
        if (buf[i] >= 32 && buf[i] <= 126)
        {
            std::size_t start = i;
            while (i < len && buf[i] >= 32 && buf[i] <= 126) ++i;
            if (i - start >= 3 && i - start <= 24)
            {
                if (!hasil.empty()) hasil += " | ";
                hasil.append(reinterpret_cast<const char*>(buf + start), i - start);
            }
        }
        else
        {
            ++i;
        }
    }
    if (!hasil.empty())
    {
        char line[280];
        std::snprintf(line, sizeof(line), " %s: %s", label, hasil.c_str());
        tulisRecon(line);
    }
}

static void dumpSnapshotEntity(void* ent, int mode, int kind, float dist, const char* alasan)
{
    ++gReconCounter;
    char head[220];
    tulisRecon("");
    std::snprintf(head, sizeof(head),
                  "--- [RECON #%d] alasan=%s mode=%d kind=%s dist=%.2f ent=0x%llX ---",
                  gReconCounter, alasan, mode, namaJenisKendaraan(kind), dist,
                  static_cast<unsigned long long>(stripTbiPtr(reinterpret_cast<std::uintptr_t>(ent))));
    tulisRecon(head);

    if (ent == nullptr)
    {
        tulisRecon(" Target NULL (sedang tidak di dalam/dekat kendaraan).");
        return;
    }

    std::uintptr_t entAddr = stripTbiPtr(reinterpret_cast<std::uintptr_t>(ent));
    std::uintptr_t vptr = 0;
    if (bacaMemAman(entAddr, &vptr, sizeof(vptr)))
    {
        Dl_info info{};
        const char* sname = "(unknown)";
        if (dladdr(reinterpret_cast<void*>(stripTbiPtr(vptr)), &info) != 0 && info.dli_sname != nullptr)
            sname = info.dli_sname;
        std::snprintf(head, sizeof(head), " vptr=0x%llX sym=%s",
                      static_cast<unsigned long long>(stripTbiPtr(vptr)), sname);
        tulisRecon(head);
    }

    CVector pos = {};
    if (bacaPosisiEntityAman(ent, &pos))
    {
        std::snprintf(head, sizeof(head), " pos=(%.2f, %.2f, %.2f)", pos.x, pos.y, pos.z);
        tulisRecon(head);
    }

    // 1) Raw dump CEntity header 0x00..0x80
    hexDumpAman(" CEntity", entAddr, 0x80);

    // 2) Probe RpClump / m_pRwObject di ent+0x20
    std::uintptr_t rwObj = 0;
    if (bacaMemAman(entAddr + 0x20, &rwObj, sizeof(rwObj)))
    {
        std::uintptr_t rwClean = stripTbiPtr(rwObj);
        unsigned char rwHdr[8] = {};
        if (bacaMemAman(rwClean, rwHdr, sizeof(rwHdr)))
        {
            std::snprintf(head, sizeof(head),
                          " m_pRwObject (ent+0x20)=0x%llX rwHdr=[%u,%u,%u,%u] (type=2 berarti RpClump)",
                          static_cast<unsigned long long>(rwClean),
                          rwHdr[0], rwHdr[1], rwHdr[2], rwHdr[3]);
            tulisRecon(head);
            hexDumpAman(" RpClump", rwClean, 0x60);
        }
    }

    // 3) Probe CColModel box
    if (gFnGetColModel != nullptr)
    {
        void* cm = gFnGetColModel(ent);
        std::uintptr_t cmClean = stripTbiPtr(reinterpret_cast<std::uintptr_t>(cm));
        KamuiColBox box = {};
        if (cmClean > 0x10000ULL && bacaMemAman(cmClean, &box, sizeof(box)))
        {
            std::snprintf(head, sizeof(head),
                          " ColModel=0x%llX min=(%.2f,%.2f,%.2f) max=(%.2f,%.2f,%.2f)",
                          static_cast<unsigned long long>(cmClean),
                          box.m_vecMin.x, box.m_vecMin.y, box.m_vecMin.z,
                          box.m_vecMax.x, box.m_vecMax.y, box.m_vecMax.z);
            tulisRecon(head);
        }
    }

    // 4) Scan kandidat m_nModelIndex di ent+0x24..0x54 (cross-check CModelInfo & CStreaming)
    unsigned char entBytes[0x60] = {};
    if (bacaMemAman(entAddr, entBytes, sizeof(entBytes)))
    {
        tulisRecon(" Kandidat m_nModelIndex (rentang ID kendaraan 400..611):");
        int ketemu = 0;
        for (std::size_t off = 0x24; off + 2 <= 0x54; off += 2)
        {
            std::uint16_t id = 0;
            std::memcpy(&id, entBytes + off, 2);
            if (id < 400u || id > 611u) continue;
            ++ketemu;

            std::uintptr_t miPtr = 0;
            if (gPtrModelInfoPtrs != 0)
            {
                std::uintptr_t raw = 0;
                if (bacaMemAman(gPtrModelInfoPtrs + static_cast<std::uintptr_t>(id) * sizeof(void*),
                                &raw, sizeof(raw)))
                {
                    miPtr = stripTbiPtr(raw);
                }
            }

            std::uint32_t cdSize = 0, cdPosn = 0;
            unsigned char imgId = 255, stLoad = 255;
            if (gPtrStreamingInfoBase != 0)
            {
                unsigned char si[20] = {};
                if (bacaMemAman(gPtrStreamingInfoBase + static_cast<std::uintptr_t>(id) * 20u, si, 20))
                {
                    std::memcpy(&cdPosn, si + 8, 4);
                    std::memcpy(&cdSize, si + 12, 4);
                    imgId = si[7];
                    stLoad = si[16];
                }
            }

            std::snprintf(head, sizeof(head),
                          " ent+0x%02zX => id=%u | modelInfo=0x%llX | stream[img=%u pos=%u sz=%u st=%u]",
                          off, static_cast<unsigned>(id),
                          static_cast<unsigned long long>(miPtr),
                          static_cast<unsigned>(imgId), static_cast<unsigned>(cdPosn),
                          static_cast<unsigned>(cdSize), static_cast<unsigned>(stLoad));
            tulisRecon(head);

            if (miPtr > 0x10000ULL && ketemu <= 3)
            {
                unsigned char miBuf[0xC0] = {};
                if (bacaMemAman(miPtr, miBuf, sizeof(miBuf)))
                {
                    cetakStringsAsciiDariBuffer("MI_ASCII", miBuf, sizeof(miBuf));
                }
                hexDumpAman(" CVehicleModelInfo", miPtr, 0x80);
            }
        }
        if (ketemu == 0)
        {
            tulisRecon(" (tidak ada nilai 400..611 di ent+0x24..0x54 -- cek hex CEntity di atas)");
        }
    }

    // 5) Dump singkat CStreaming::ms_files jika simbol tersedia
    if (gPtrStreamingFiles != 0)
    {
        unsigned char fbuf[0xC0] = {};
        if (bacaMemAman(gPtrStreamingFiles, fbuf, sizeof(fbuf)))
        {
            cetakStringsAsciiDariBuffer("ms_files_ASCII", fbuf, sizeof(fbuf));
        }
    }
}

// =======================================================
// 10. PEMBUATAN & POLLING TOMBOL KONTEKSTUAL "UNLOCK"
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
        env->CallVoidMethod(gBtnRef, gMidSetVisibility, tampil ? 0 : 8); // VISIBLE / GONE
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
        uint32_t garis = 0xFF22D3EEu; // cyan = di dalam kendaraan
        const char* label = "UNLOCK";
        if (mode == 2)
        {
            isi = 0xD8241A0Au;
            garis = 0xFFFBBF24u; // amber = dekat kendaraan
        }
        else if (mode == 3)
        {
            isi = 0xD01E293Bu;
            garis = 0xFF94A3B8u; // slate = idle (SelaluTampil=1)
            label = "IDLE";
        }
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

static void buatTombolDiUI(void* /*data*/)
{
    LepasTaskGuard lepas;
    if (aml == nullptr || gTombolDibuat.load() || !gBisaGetJNIEnv || !gBisaCurrentActivity) return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (env == nullptr) return;
    jobject act = aml->GetCurrentActivity();
    if (act == nullptr)
    {
        if (!gSudahLogTungguActivity)
        {
            gSudahLogTungguActivity = true;
            tulisLog("Menunggu Activity aktif...");
        }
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
        if (!gSudahLogTungguToken)
        {
            gSudahLogTungguToken = true;
            tulisLog("Menunggu WindowToken Activity siap...");
        }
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
    float teksSp = 12.0f;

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
        tulisLog("GAGAL: Method ID ToggleButton tidak lengkap.");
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
    env->CallVoidMethod(btn, midTextSize, 2, static_cast<jfloat>(teksSp));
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
                env->SetIntField(lp, fidGravity, 51); // TOP | LEFT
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

        // Simpan ApplicationContext untuk Toast JNI agar aman dari leak Activity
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
        antreToast(false, "DffUnlock Recon v0.1 siap!");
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

static void pollTombolDiUI(void* /*data*/)
{
    LepasTaskGuard lepas;
    if (aml == nullptr || !gTombolDibuat.load()) return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (env == nullptr) return;

    // Eksekusi vibro & toast dari game thread di UI thread (tetap aktif walau tombol GONE)
    if (gMintaVibro.exchange(false))
    {
        if (gBisaDoVibro) aml->DoVibro(25);
    }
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
        if (!gBtnWasPressed)
        {
            gBtnWasPressed = true;
            gBtnFiredWhileHeld = true;
            picu = true;
        }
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
        gMintaRecon.store(true);
        tulisLog("TOMBOL UNLOCK DIKETUK (UI)");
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
                if (sekarang - gWaktuTouchTerakhir >= 0.25)
                {
                    gWaktuTouchTerakhir = sekarang;
                    gLastTouchHitMs.store(waktuSekarangMs());
                    gMintaVibro.store(true);
                    gMintaRecon.store(true);
                    tulisLog("TOMBOL UNLOCK DIKETUK (multi-touch)");
                }
            }
        }
        gTouchWasDown[i] = down;
    }
}

// =======================================================
// 11. HOOK CGame::Process()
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

    // Jalankan resolusi tabel + scan ELF sekali setelah game benar-benar aktif
    if (!gSudahReconAwal && gFnFindPlayerPed != nullptr && gFnFindPlayerPed(0) != nullptr)
    {
        gSudahReconAwal = true;
        void* handle = aml->GetLibHandle("libGTASA.so");
        if (handle == nullptr) handle = dlopen("libGTASA.so", RTLD_NOLOAD);
        if (handle != nullptr)
        {
            tulisRecon("");
            tulisRecon("--- [2] RESOLUSI TABEL & SIMBOL ELF libGTASA.so ---");
            resolveTabelMesin(handle);
            dl_iterate_phdr(scanElfDffCallback, nullptr);
            tulisLog("Recon awal ELF & tabel selesai -> DffUnlock_recon.txt");
        }
    }

    // Perbarui mode tombol kontekstual setiap 0.20s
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

    // Jika tombol UNLOCK diketuk -> dump entity target segar di main thread
    if (gMintaRecon.exchange(false) && (sekarang - gWaktuReconTerakhir >= 0.30))
    {
        gWaktuReconTerakhir = sekarang;
        int mode = 0, kind = VK_NONE;
        float dist = -1.0f;
        void* ent = cariTargetKendaraan(&mode, &kind, &dist);
        dumpSnapshotEntity(ent, mode, kind, dist, "UNLOCK_TAP");
        if (ent != nullptr)
        {
            antreToast(true, "Recon #%d [%s] -> DffUnlock_recon.txt",
                       gReconCounter, namaJenisKendaraan(kind));
        }
        else
        {
            antreToast(false, "Tidak ada kendaraan dekat - recon kosong dicatat.");
        }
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

// =======================================================
// 12. TITIK MASUK PLUGIN
// =======================================================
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

    tulisLog("=== DFF UNLOCK RECON v0.1 DIMUAT ===", true);
    muatConfig(gPathIni);
    cekSemuaSlotAML();
    jalankanProbeFolderUnprotected();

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

    muatSimbolDasar(handle);

    std::uintptr_t addrProcess = cariSimbol(handle, "_ZN5CGame7ProcessEv");
    if (addrProcess == 0)
    {
        tulisLog("GAGAL: simbol _ZN5CGame7ProcessEv tidak ditemukan.");
        return;
    }

    bool ok = aml->Hook(
        reinterpret_cast<void*>(addrProcess),
        reinterpret_cast<void*>(Hook_CGameProcess),
        reinterpret_cast<void**>(&Orig_CGameProcess)
    );
    tulisLog((ok && Orig_CGameProcess != nullptr)
             ? "Hook CGame::Process() BERHASIL dipasang!"
             : "GAGAL memasang Hook CGame::Process().");

    __android_log_print(ANDROID_LOG_INFO, "DffUnlock", "DffUnlock Recon v0.1 loaded.");
}
