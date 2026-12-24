#include <mod/amlmod.h>
#include <android/log.h>
#include <jni.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <string>
#include <strings.h>
#include <time.h>
#include <cstring>
#include <type_traits>
#include <elf.h>
#include <link.h>
#include <unistd.h>



static bool gBisaShowToast       = false;
static bool gBisaGetJNIEnv       = false;
static bool gBisaDoVibro         = false;
static bool gBisaPushUI          = false;
static bool gBisaDisplaySize     = false;
static bool gBisaCurrentActivity = false;
static bool gBisaDisplayDPI      = false;
static bool gBisaForeground      = false;


MYMOD(net.higokumaruu.jutsupack, Jutsu Pack, 0.2, Higokumaruu)
NEEDGAME(com.rockstargames.gtasa)

// =======================================================
// 1. WADAH PENGATURAN (JutsuPack.ini)
// =======================================================
struct PengaturanUmum
{
    bool aktif = true;
};

struct PengaturanShunshin
{
    bool aktif = true;
    float jarak = 12.0f;
    float cooldown = 3.0f;
};

struct PengaturanShinra
{
    bool aktif = true;
    float radius = 10.0f;
    float kekuatan = 15.0f;
    float cooldown = 6.0f;
};

struct PengaturanKaton
{
    bool aktif = true;
    int jumlahLedakan = 5;
    float jarakAntar = 3.5f;
    float cooldown = 5.0f;
};
struct PengaturanKamui
{
    bool aktif = true;
};

struct PengaturanTombol
{
    int ukuran = 52;
    int transparansi = 75;
    int jarakTepiKanan = 16;
    int posisiAtasPersen = 38;
    int jarakAntar = 8;
    bool susunanVertikal = true;
    bool modeGeser = false;
    int posX[4] = { -1, -1, -1, -1 };
    int posY[4] = { -1, -1, -1, -1 };
};

static PengaturanUmum gUmum;
static PengaturanShunshin gShunshin;
static PengaturanShinra gShinra;
static PengaturanKaton gKaton;
static PengaturanKamui gKamui;
static PengaturanTombol gTombol;

static std::string gPathIni;
static std::string gPathLogTombol;

// =======================================================
// 2. DATA TOMBOL & STATUS RUNTIME
// =======================================================
static constexpr int JUMLAH_JUTSU = 4;
static const char* const gLabelSiap[JUMLAH_JUTSU]   = { "SHN", "SNR", "KTN", "KMU" };
static const char* const gNamaJutsu[JUMLAH_JUTSU]   = { "Shunshin", "Shinra Tensei", "Katon", "Kamui" };
static const uint32_t gWarnaIsi[JUMLAH_JUTSU]       = { 0xD0111827u, 0xD01B1429u, 0xD0261411u, 0xD01A101Au };
static const uint32_t gWarnaGaris[JUMLAH_JUTSU]     = { 0xFF38BDF8u, 0xFFA78BFAu, 0xFFFB923Cu, 0xFFEF4444u };
static constexpr uint32_t kKamuiWarnaIsiAktif       = 0xE8B91C1Cu;
static constexpr uint32_t kKamuiWarnaGarisAktif     = 0xFFFECACAu;

static std::atomic<bool> gKamuiActive(false);
static std::atomic<bool> gMintaToggleKamui(false);
static std::atomic<std::int64_t> gKamuiLastTouchHitMs(0);
static double gLastKamuiToggle = -100.0;
static int gKamuiVisualStateUi = -1; // -1=belum sync, 0=OFF, 1=ON

// State bersama drag button & WindowManager (C++11 safe)
static std::atomic<bool> gDragModeAktif(false);
static std::atomic<bool> gSedangDragAtomic(false);
static std::atomic<bool> gMintaKunciModeGeser(false);
static std::atomic<int>  gMaskTombolAktif(0);
static std::atomic<int>  gPosBtnX[JUMLAH_JUTSU];
static std::atomic<int>  gPosBtnY[JUMLAH_JUTSU];
static std::atomic<int>  gPerluUpdatePosMask(0);
static std::atomic<int>  gLayarW(2400);
static std::atomic<int>  gLayarH(1080);
static std::atomic<int>  gUkuranBtnPx(130);

// Referensi & method ID JNI (hanya disentuh di UI thread)
static bool      gPakaiWindowManager = false;
static jobject   gActivityRef = nullptr;
static jobject   gWmRef = nullptr;
static jobject   gContainerRef = nullptr; // fallback FrameLayout
static jobject   gBtnRef[JUMLAH_JUTSU] = { nullptr, nullptr, nullptr, nullptr };
static jobject   gBtnWmParamsRef[JUMLAH_JUTSU] = { nullptr, nullptr, nullptr, nullptr };
static jobject   gSaveBtnRef = nullptr;
static jobject   gSaveWmParamsRef = nullptr;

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
static jmethodID gMidWmUpdateLayout = nullptr;
static jmethodID gMidWmRemoveView = nullptr;
static jmethodID gMidGetLP = nullptr;
static jmethodID gMidSetLP = nullptr;
static jmethodID gMidFlpSetMargins = nullptr;
static jfieldID  gFidLpX = nullptr;
static jfieldID  gFidLpY = nullptr;
static jfieldID  gFidLpFlags = nullptr;

static jint  gFlagNotTouchable = 0x00000010;
static jint  gFlagBaseWm = 0x00000008 | 0x00000020 | 0x00000100 | 0x00800000;
static int   gUkuranPxRuntime = 130;
static int   gSudutPxRuntime = 43;
static int   gTebalNormalPxRuntime = 5;
static int   gTebalDragPxRuntime = 8;
static float gAlphaSiap = 0.75f;
static bool  gBtnWasPressed[JUMLAH_JUTSU] = { false, false, false, false };
static bool  gBtnFiredWhileHeld[JUMLAH_JUTSU] = { false, false, false, false };
static bool  gSaveWasPressed = false;

// Status siklus tombol, task UI thread, dan loop game
static std::atomic<bool>         gTombolDibuat(false);
static std::atomic<bool>         gTaskSedangJalan(false);
static std::atomic<int>          gJumlahKetuk[JUMLAH_JUTSU];
static std::atomic<std::int64_t> gCooldownSampaiMs[JUMLAH_JUTSU];
static int                       gDetikTerakhir[JUMLAH_JUTSU] = { 0, 0, 0, 0 };
static bool                      gSudahLogTungguActivity = false;
static bool                      gSudahLogTungguToken = false;
static bool                      gGameLoopPernahJalan = false;
static double                    gWaktuCobaBuat = -10.0;
static double                    gWaktuPollTerakhir = -10.0;

// Fungsi asli CGame::Process()
static void (*Orig_CGameProcess)() = nullptr;

// Penjaga otomatis agar flag gTaskSedangJalan selalu dilepas saat fungsi selesai
struct LepasTaskGuard
{
    ~LepasTaskGuard() { gTaskSedangJalan.store(false); }
};

// =======================================================
// 3. BANTUAN WAKTU, TEKS, DAN LOG
// =======================================================
static double waktuSekarangDetik()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

static int batasiInt(int nilai, int minimal, int maksimal)
{
    if (nilai < minimal) return minimal;
    if (nilai > maksimal) return maksimal;
    return nilai;
}

static float batasiFloat(float nilai, float minimal, float maksimal)
{
    if (nilai < minimal) return minimal;
    if (nilai > maksimal) return maksimal;
    return nilai;
}

static std::string rapikanTeks(const std::string& teks)
{
    std::size_t awal = teks.find_first_not_of(" \t\r\n");
    if (awal == std::string::npos) return "";
    std::size_t akhir = teks.find_last_not_of(" \t\r\n");
    return teks.substr(awal, akhir - awal + 1);
}

static void tulisLogTombol(const char* pesan, bool timpaBaru = false)
{
    if (gPathLogTombol.empty()) return;
    FILE* f = std::fopen(gPathLogTombol.c_str(), timpaBaru ? "w" : "a");
    if (f == nullptr) return;
    std::fprintf(f, "[%.2fs] %s\n", waktuSekarangDetik(), pesan);
    std::fclose(f);
}

static bool cekErrorJNI(JNIEnv* env, const char* tahap)
{
    if (env == nullptr || !env->ExceptionCheck()) return false;
    env->ExceptionDescribe();
    env->ExceptionClear();
    char buf[160];
    std::snprintf(buf, sizeof(buf), "JNI ERROR di tahap: %s", tahap);
    tulisLogTombol(buf);
    return true;
}

static void setTeksTombol(JNIEnv* env, jobject btn, const char* teks)
{
    jstring jTeks = env->NewStringUTF(teks);
    if (jTeks == nullptr) return;
    if (gMidSetTextOff != nullptr) env->CallVoidMethod(btn, gMidSetTextOff, jTeks);
    if (gMidSetTextOn != nullptr) env->CallVoidMethod(btn, gMidSetTextOn, jTeks);
    if (gMidSetText != nullptr) env->CallVoidMethod(btn, gMidSetText, jTeks);
    env->DeleteLocalRef(jTeks);
    cekErrorJNI(env, "setTeksTombol");
}

static std::int64_t waktuSekarangMs()
{
    return static_cast<std::int64_t>(std::llround(waktuSekarangDetik() * 1000.0));
}

static void bersihkanRefTombol(JNIEnv* env)
{
    if (gPakaiWindowManager && gWmRef != nullptr && gMidWmRemoveView != nullptr)
    {
        for (int i = 0; i < JUMLAH_JUTSU; ++i)
        {
            if (gBtnRef[i] != nullptr)
            {
                env->CallVoidMethod(gWmRef, gMidWmRemoveView, gBtnRef[i]);
                cekErrorJNI(env, "wm.removeView btn");
            }
        }
        if (gSaveBtnRef != nullptr)
        {
            env->CallVoidMethod(gWmRef, gMidWmRemoveView, gSaveBtnRef);
            cekErrorJNI(env, "wm.removeView save");
        }
    }

    for (int i = 0; i < JUMLAH_JUTSU; ++i)
    {
        if (gBtnRef[i] != nullptr) { env->DeleteGlobalRef(gBtnRef[i]); gBtnRef[i] = nullptr; }
        if (gBtnWmParamsRef[i] != nullptr) { env->DeleteGlobalRef(gBtnWmParamsRef[i]); gBtnWmParamsRef[i] = nullptr; }
    }
    if (gSaveBtnRef != nullptr) { env->DeleteGlobalRef(gSaveBtnRef); gSaveBtnRef = nullptr; }
    if (gSaveWmParamsRef != nullptr) { env->DeleteGlobalRef(gSaveWmParamsRef); gSaveWmParamsRef = nullptr; }
    if (gWmRef != nullptr) { env->DeleteGlobalRef(gWmRef); gWmRef = nullptr; }
    if (gContainerRef != nullptr) { env->DeleteGlobalRef(gContainerRef); gContainerRef = nullptr; }
    if (gActivityRef != nullptr) { env->DeleteGlobalRef(gActivityRef); gActivityRef = nullptr; }
    gPakaiWindowManager = false;
    gMaskTombolAktif.store(0);
}

// =======================================================
// 4. BACA / BUAT / PERBARUI JutsuPack.ini
// =======================================================
static void tulisBagianTombol(FILE* f)
{
    std::fprintf(f, "[Tombol]\n");
    std::fprintf(f, "Ukuran=%d\n", gTombol.ukuran);
    std::fprintf(f, "Transparansi=%d\n", gTombol.transparansi);
    std::fprintf(f, "JarakTepiKanan=%d\n", gTombol.jarakTepiKanan);
    std::fprintf(f, "PosisiAtasPersen=%d\n", gTombol.posisiAtasPersen);
    std::fprintf(f, "JarakAntar=%d\n", gTombol.jarakAntar);
    std::fprintf(f, "Susunan=%s\n", gTombol.susunanVertikal ? "Vertikal" : "Horizontal");
    std::fprintf(f, "ModeGeser=%d\n", gTombol.modeGeser ? 1 : 0);
    std::fprintf(f, "PosX_SHN=%d\n", gTombol.posX[0]);
    std::fprintf(f, "PosY_SHN=%d\n", gTombol.posY[0]);
    std::fprintf(f, "PosX_SNR=%d\n", gTombol.posX[1]);
    std::fprintf(f, "PosY_SNR=%d\n", gTombol.posY[1]);
    std::fprintf(f, "PosX_KTN=%d\n", gTombol.posX[2]);
    std::fprintf(f, "PosY_KTN=%d\n", gTombol.posY[2]);
    std::fprintf(f, "PosX_KMU=%d\n", gTombol.posX[3]);
    std::fprintf(f, "PosY_KMU=%d\n", gTombol.posY[3]);
    
}

static void buatConfigBawaan(const std::string& pathIni);

static void simpanConfigKeIni()
{
    if (gPathIni.empty()) return;
    buatConfigBawaan(gPathIni);
}

static void buatConfigBawaan(const std::string& pathIni)
{
    FILE* f = std::fopen(pathIni.c_str(), "w");
    if (f == nullptr) return;

    std::fprintf(f, "[Umum]\nAktif=%d\n\n", gUmum.aktif ? 1 : 0);

    std::fprintf(f, "[Shunshin]\nAktif=%d\nJarak=%.1f\nCooldown=%.1f\n\n",
        gShunshin.aktif ? 1 : 0, gShunshin.jarak, gShunshin.cooldown);

    std::fprintf(f, "[ShinraTensei]\nAktif=%d\nRadius=%.1f\nKekuatan=%.1f\nCooldown=%.1f\n\n",
        gShinra.aktif ? 1 : 0, gShinra.radius, gShinra.kekuatan, gShinra.cooldown);

    std::fprintf(f, "[Katon]\nAktif=%d\nJumlahLedakan=%d\nJarakAntar=%.1f\nCooldown=%.1f\n\n",
        gKaton.aktif ? 1 : 0, gKaton.jumlahLedakan, gKaton.jarakAntar, gKaton.cooldown);
    std::fprintf(f, "[Kamui]\nAktif=%d\n\n", gKamui.aktif ? 1 : 0);
    tulisBagianTombol(f);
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

    char barisBuffer[256];
    std::string bagianAktif = "";
    bool adaBagianTombol = false;
    bool adaBagianKamui = false;

    while (std::fgets(barisBuffer, sizeof(barisBuffer), f) != nullptr)
    {
        std::string baris = rapikanTeks(barisBuffer);
        if (baris.empty() || baris[0] == ';' || baris[0] == '#') continue;

        if (baris.front() == '[' && baris.back() == ']')
        {
            bagianAktif = rapikanTeks(baris.substr(1, baris.size() - 2));
            if (bagianAktif == "Tombol") adaBagianTombol = true;
            if (bagianAktif == "Kamui") adaBagianKamui = true;
            continue;
        }

        std::size_t posisiSama = baris.find('=');
        if (posisiSama == std::string::npos) continue;

        std::string kunci = rapikanTeks(baris.substr(0, posisiSama));
        std::string nilai = rapikanTeks(baris.substr(posisiSama + 1));

        if (bagianAktif == "Umum" && kunci == "Aktif")
        {
            gUmum.aktif = (std::atoi(nilai.c_str()) != 0);
        }
        else if (bagianAktif == "Shunshin")
        {
            if (kunci == "Aktif") gShunshin.aktif = (std::atoi(nilai.c_str()) != 0);
            else if (kunci == "Jarak") gShunshin.jarak = static_cast<float>(std::atof(nilai.c_str()));
            else if (kunci == "Cooldown") gShunshin.cooldown = batasiFloat(static_cast<float>(std::atof(nilai.c_str())), 0.0f, 60.0f);
        }
        else if (bagianAktif == "ShinraTensei")
        {
            if (kunci == "Aktif") gShinra.aktif = (std::atoi(nilai.c_str()) != 0);
            else if (kunci == "Radius") gShinra.radius = static_cast<float>(std::atof(nilai.c_str()));
            else if (kunci == "Kekuatan") gShinra.kekuatan = static_cast<float>(std::atof(nilai.c_str()));
            else if (kunci == "Cooldown") gShinra.cooldown = batasiFloat(static_cast<float>(std::atof(nilai.c_str())), 0.0f, 60.0f);
        }
        else if (bagianAktif == "Katon")
        {
            if (kunci == "Aktif") gKaton.aktif = (std::atoi(nilai.c_str()) != 0);
            else if (kunci == "JumlahLedakan") gKaton.jumlahLedakan = std::atoi(nilai.c_str());
            else if (kunci == "JarakAntar") gKaton.jarakAntar = static_cast<float>(std::atof(nilai.c_str()));
            else if (kunci == "Cooldown") gKaton.cooldown = batasiFloat(static_cast<float>(std::atof(nilai.c_str())), 0.0f, 60.0f);
        }
                    else if (bagianAktif == "Kamui")
        {
            if (kunci == "Aktif") gKamui.aktif = (std::atoi(nilai.c_str()) != 0);
        }
                        
        else if (bagianAktif == "Tombol")
        {
            if (kunci == "Ukuran") gTombol.ukuran = batasiInt(std::atoi(nilai.c_str()), 28, 120);
            else if (kunci == "Transparansi") gTombol.transparansi = batasiInt(std::atoi(nilai.c_str()), 20, 100);
            else if (kunci == "JarakTepiKanan") gTombol.jarakTepiKanan = batasiInt(std::atoi(nilai.c_str()), 0, 300);
            else if (kunci == "PosisiAtasPersen") gTombol.posisiAtasPersen = batasiInt(std::atoi(nilai.c_str()), 0, 85);
            else if (kunci == "JarakAntar") gTombol.jarakAntar = batasiInt(std::atoi(nilai.c_str()), 0, 40);
            else if (kunci == "Susunan") gTombol.susunanVertikal = (strcasecmp(nilai.c_str(), "Horizontal") != 0);
            else if (kunci == "ModeGeser") gTombol.modeGeser = (std::atoi(nilai.c_str()) != 0);
            else if (kunci == "PosX_SHN") gTombol.posX[0] = std::atoi(nilai.c_str());
            else if (kunci == "PosY_SHN") gTombol.posY[0] = std::atoi(nilai.c_str());
            else if (kunci == "PosX_SNR") gTombol.posX[1] = std::atoi(nilai.c_str());
            else if (kunci == "PosY_SNR") gTombol.posY[1] = std::atoi(nilai.c_str());
            else if (kunci == "PosX_KTN") gTombol.posX[2] = std::atoi(nilai.c_str());
            else if (kunci == "PosY_KTN") gTombol.posY[2] = std::atoi(nilai.c_str());
            else if (kunci == "PosX_KMU") gTombol.posX[3] = std::atoi(nilai.c_str());
            else if (kunci == "PosY_KMU") gTombol.posY[3] = std::atoi(nilai.c_str());
            
        }
    }

    std::fclose(f);

    // Tambahkan bagian [Tombol] otomatis jika file JutsuPack.ini lama belum memilikinya
    if (!adaBagianTombol)
    {
        FILE* fAppend = std::fopen(pathIni.c_str(), "a");
        if (fAppend != nullptr)
        {
            std::fprintf(fAppend, "\n");
            tulisBagianTombol(fAppend);
            std::fclose(fAppend);
        }
    }
    if (!adaBagianKamui)
    {
        FILE* fAppend = std::fopen(pathIni.c_str(), "a");
        if (fAppend != nullptr)
        {
            std::fprintf(fAppend, "\n[Kamui]\nAktif=%d\n", gKamui.aktif ? 1 : 0);
            std::fclose(fAppend);
        }
    }
    
    gAlphaSiap = static_cast<float>(gTombol.transparansi) / 100.0f;
    gDragModeAktif.store(gTombol.modeGeser);
}

static void tulisLogStatus(const std::string& pathLog)
{
    FILE* f = std::fopen(pathLog.c_str(), "w");
    if (f == nullptr) return;

    std::fprintf(f, "=== STATUS JUTSU PACK v0.2 (TEST TOMBOL) ===\n");
    std::fprintf(f, "Umum: Aktif=%d\n", gUmum.aktif ? 1 : 0);
    std::fprintf(f, "Shunshin: Aktif=%d | Jarak=%.1f | Cooldown=%.1f\n",
        gShunshin.aktif ? 1 : 0, gShunshin.jarak, gShunshin.cooldown);
    std::fprintf(f, "ShinraTensei: Aktif=%d | Radius=%.1f | Kekuatan=%.1f | Cooldown=%.1f\n",
        gShinra.aktif ? 1 : 0, gShinra.radius, gShinra.kekuatan, gShinra.cooldown);
    std::fprintf(f, "Katon: Aktif=%d | JumlahLedakan=%d | JarakAntar=%.1f | Cooldown=%.1f\n",
        gKaton.aktif ? 1 : 0, gKaton.jumlahLedakan, gKaton.jarakAntar, gKaton.cooldown);
    std::fprintf(f, "Kamui: Aktif=%d (Pure Toggle ON/OFF, Debounce=0.06s)\n", gKamui.aktif ? 1 : 0);
    std::fprintf(f, "Tombol: Ukuran=%d | Transparansi=%d%% | JarakTepiKanan=%d | PosisiAtasPersen=%d%% | JarakAntar=%d | Susunan=%s\n",
        gTombol.ukuran, gTombol.transparansi, gTombol.jarakTepiKanan,
        gTombol.posisiAtasPersen, gTombol.jarakAntar,
        gTombol.susunanVertikal ? "Vertikal" : "Horizontal");

    std::fclose(f);
}

// =======================================================
// 5. PEMBUATAN & PEMBACAAN TOMBOL OVERLAY (JAVA UI THREAD)
// =======================================================
static void setKotakTombolIdx(int idx, float x1, float y1, float x2, float y2, float padPx);

static void setBackgroundTombol(JNIEnv* env, jobject btn, uint32_t warnaIsi,
                                uint32_t warnaGaris, int tebalPx, int sudutPx)
{
    if (env == nullptr || btn == nullptr || gMidSetBackground == nullptr) return;
    jclass clsGD = env->FindClass("android/graphics/drawable/GradientDrawable");
    if (cekErrorJNI(env, "FindClass GD") || clsGD == nullptr) return;

    jmethodID midCtor   = env->GetMethodID(clsGD, "<init>", "()V");
    jmethodID midShape  = env->GetMethodID(clsGD, "setShape", "(I)V");
    jmethodID midColor  = env->GetMethodID(clsGD, "setColor", "(I)V");
    jmethodID midStroke = env->GetMethodID(clsGD, "setStroke", "(II)V");
    jmethodID midRadius = env->GetMethodID(clsGD, "setCornerRadius", "(F)V");

    if (!cekErrorJNI(env, "GetMethodID GD") && midCtor && midShape && midColor && midStroke && midRadius)
    {
        jobject gd = env->NewObject(clsGD, midCtor);
        if (gd != nullptr && !cekErrorJNI(env, "new GD"))
        {
            env->CallVoidMethod(gd, midShape, 0);
            env->CallVoidMethod(gd, midColor, static_cast<jint>(warnaIsi));
            env->CallVoidMethod(gd, midStroke, tebalPx, static_cast<jint>(warnaGaris));
            env->CallVoidMethod(gd, midRadius, static_cast<jfloat>(sudutPx));
            env->CallVoidMethod(btn, gMidSetBackground, gd);
            cekErrorJNI(env, "setBackground");
            env->DeleteLocalRef(gd);
        }
    }
    env->DeleteLocalRef(clsGD);
}
static void terapkanVisualKamuiDiUI(JNIEnv* env, bool aktif)
{
    if (env == nullptr || gBtnRef[3] == nullptr) return;
    uint32_t isi   = aktif ? kKamuiWarnaIsiAktif : gWarnaIsi[3];
    uint32_t garis = aktif ? kKamuiWarnaGarisAktif : gWarnaGaris[3];
    int tebal      = aktif ? gTebalDragPxRuntime : gTebalNormalPxRuntime;
    float alpha    = aktif ? batasiFloat(gAlphaSiap + 0.25f, 0.85f, 1.0f) : gAlphaSiap;

    setBackgroundTombol(env, gBtnRef[3], isi, garis, tebal, gSudutPxRuntime);
    if (gMidSetAlpha != nullptr)
        env->CallVoidMethod(gBtnRef[3], gMidSetAlpha, static_cast<jfloat>(alpha));
    setTeksTombol(env, gBtnRef[3], gLabelSiap[3]);
    gKamuiVisualStateUi = aktif ? 1 : 0;
}

static void terapkanModeGeserDiUI(JNIEnv* env, bool aktif)
{
    int mask = gMaskTombolAktif.load();
    for (int i = 0; i < JUMLAH_JUTSU; ++i)
    {
        if ((mask & (1 << i)) == 0 || gBtnRef[i] == nullptr) continue;

        uint32_t garis = aktif ? 0xFFFACC15u : gWarnaGaris[i];
        int tebal = aktif ? gTebalDragPxRuntime : gTebalNormalPxRuntime;
        float alpha = aktif ? 0.95f : gAlphaSiap;

        setBackgroundTombol(env, gBtnRef[i], gWarnaIsi[i], garis, tebal, gSudutPxRuntime);
        if (gMidSetAlpha != nullptr)
            env->CallVoidMethod(gBtnRef[i], gMidSetAlpha, static_cast<jfloat>(alpha));
        if (gMidSetClickable != nullptr)
            env->CallVoidMethod(gBtnRef[i], gMidSetClickable, aktif ? JNI_FALSE : JNI_TRUE);
        if (gMidSetLongClickable != nullptr)
            env->CallVoidMethod(gBtnRef[i], gMidSetLongClickable, JNI_FALSE);

        if (gPakaiWindowManager && gWmRef != nullptr && gBtnWmParamsRef[i] != nullptr &&
            gFidLpFlags != nullptr && gMidWmUpdateLayout != nullptr)
        {
            jint fl = env->GetIntField(gBtnWmParamsRef[i], gFidLpFlags);
            fl = aktif ? (fl | gFlagNotTouchable) : (fl & ~gFlagNotTouchable);
            env->SetIntField(gBtnWmParamsRef[i], gFidLpFlags, fl);
            env->CallVoidMethod(gWmRef, gMidWmUpdateLayout, gBtnRef[i], gBtnWmParamsRef[i]);
            cekErrorJNI(env, "updateViewLayout flags");
        }

        gBtnWasPressed[i] = false;
        gBtnFiredWhileHeld[i] = false;
    }
    if (!aktif && gBtnRef[3] != nullptr)
    {
        terapkanVisualKamuiDiUI(env, gKamuiActive.load());
    }
    if (!aktif && gSaveBtnRef != nullptr)
    {
        if (gPakaiWindowManager && gWmRef != nullptr && gMidWmRemoveView != nullptr)
        {
            env->CallVoidMethod(gWmRef, gMidWmRemoveView, gSaveBtnRef);
            cekErrorJNI(env, "removeView saveBtn");
        }
        else if (gContainerRef != nullptr)
        {
            jclass clsFL = env->FindClass("android/widget/FrameLayout");
            if (!cekErrorJNI(env, "FindClass FL") && clsFL != nullptr)
            {
                jmethodID midRem = env->GetMethodID(clsFL, "removeView", "(Landroid/view/View;)V");
                if (midRem != nullptr)
                {
                    env->CallVoidMethod(gContainerRef, midRem, gSaveBtnRef);
                    cekErrorJNI(env, "fl.removeView saveBtn");
                }
                env->DeleteLocalRef(clsFL);
            }
        }
        env->DeleteGlobalRef(gSaveBtnRef);
        gSaveBtnRef = nullptr;
        if (gSaveWmParamsRef != nullptr)
        {
            env->DeleteGlobalRef(gSaveWmParamsRef);
            gSaveWmParamsRef = nullptr;
        }
    }
}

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

static void buatTombolDiUI(void* /*data*/)
{
    LepasTaskGuard lepas;
    if (aml == nullptr || gTombolDibuat.load() || !gBisaGetJNIEnv || !gBisaCurrentActivity) return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (env == nullptr)
    {
        tulisLogTombol("GAGAL: GetJNIEnvironment() mengembalikan NULL.");
        return;
    }

    jobject act = aml->GetCurrentActivity();
    if (act == nullptr)
    {
        if (!gSudahLogTungguActivity)
        {
            tulisLogTombol("Menunggu Activity aktif...");
            gSudahLogTungguActivity = true;
        }
        return;
    }

    jclass clsActivity = env->GetObjectClass(act);
    jclass clsWin      = env->FindClass("android/view/Window");
    jclass clsView     = env->FindClass("android/view/View");
    jclass clsToggle   = env->FindClass("android/widget/ToggleButton");
    jclass clsViewMgr  = env->FindClass("android/view/ViewManager");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsViewMgr = nullptr; }
    jclass clsWM       = env->FindClass("android/view/WindowManager");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsWM = nullptr; }
    jclass clsWMLP     = env->FindClass("android/view/WindowManager$LayoutParams");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsWMLP = nullptr; }
    jclass clsFL       = env->FindClass("android/widget/FrameLayout");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsFL = nullptr; }
    jclass clsFLP      = env->FindClass("android/widget/FrameLayout$LayoutParams");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsFLP = nullptr; }
    jclass clsPF       = env->FindClass("android/graphics/PixelFormat");
    if (env->ExceptionCheck()) { env->ExceptionClear(); clsPF = nullptr; }

    auto bersihkanKelas = [&]() {
        if (clsActivity) env->DeleteLocalRef(clsActivity);
        if (clsWin)      env->DeleteLocalRef(clsWin);
        if (clsView)     env->DeleteLocalRef(clsView);
        if (clsToggle)   env->DeleteLocalRef(clsToggle);
        if (clsViewMgr)  env->DeleteLocalRef(clsViewMgr);
        if (clsWM)       env->DeleteLocalRef(clsWM);
        if (clsWMLP)     env->DeleteLocalRef(clsWMLP);
        if (clsFL)       env->DeleteLocalRef(clsFL);
        if (clsFLP)      env->DeleteLocalRef(clsFLP);
        if (clsPF)       env->DeleteLocalRef(clsPF);
    };

    if (!clsActivity || !clsWin || !clsView || !clsToggle)
    {
        tulisLogTombol("GAGAL: Salah satu kelas Android dasar tidak ditemukan.");
        bersihkanKelas();
        return;
    }

    // Ambil ukuran layar real dari DecorView terlebih dulu (mengatasi selisih 80px cutout)
    int wLayar = 0, hLayar = 0;
    if (gBisaDisplaySize) aml->GetDisplaySize(&wLayar, &hLayar);

    jobject decorToken    = nullptr;
    jmethodID midGetWin   = env->GetMethodID(clsActivity, "getWindow", "()Landroid/view/Window;");
    jmethodID midGetDecor = env->GetMethodID(clsWin, "getDecorView", "()Landroid/view/View;");
    jmethodID midGetToken = env->GetMethodID(clsView, "getWindowToken", "()Landroid/os/IBinder;");
    jmethodID midViewW    = env->GetMethodID(clsView, "getWidth", "()I");
    jmethodID midViewH    = env->GetMethodID(clsView, "getHeight", "()I");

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
            tulisLogTombol("Menunggu WindowToken Activity siap...");
            gSudahLogTungguToken = true;
        }
        bersihkanKelas();
        return;
    }

    int dpi = gBisaDisplayDPI ? aml->GetDisplayDPI() : 0;
    float skala = (dpi > 0) ? (static_cast<float>(dpi) / 160.0f) : 2.5f;
    int lebarLandscape = (wLayar > 0 && hLayar > 0) ? ((wLayar >= hLayar) ? wLayar : hLayar) : 2400;
    int tinggiLandscape = (wLayar > 0 && hLayar > 0) ? ((wLayar < hLayar) ? wLayar : hLayar) : 1080;

    auto dpKePx = [skala](int dp) -> int {
        int px = static_cast<int>(std::lround(dp * skala));
        return (px < 1) ? 1 : px;
    };

    int ukuranPx = dpKePx(gTombol.ukuran);
    int marginKananPx = dpKePx(gTombol.jarakTepiKanan);
    int marginAntarPx = dpKePx(gTombol.jarakAntar);
    int marginAtasPx = (tinggiLandscape * gTombol.posisiAtasPersen) / 100;
    int sudutPx = ukuranPx / 3;
    int tebalNormalPx = dpKePx(2);
    int tebalDragPx = dpKePx(3);
    float teksSp = batasiFloat(static_cast<float>(gTombol.ukuran) * 0.25f, 10.0f, 22.0f);

    gLayarW.store(lebarLandscape);
    gLayarH.store(tinggiLandscape);
    gUkuranBtnPx.store(ukuranPx);
    gUkuranPxRuntime = ukuranPx;
    gSudutPxRuntime = sudutPx;
    gTebalNormalPxRuntime = tebalNormalPx;
    gTebalDragPxRuntime = tebalDragPx;

    // Method ID ToggleButton & View
    jmethodID midBtnCtor    = env->GetMethodID(clsToggle, "<init>", "(Landroid/content/Context;)V");
    jmethodID midAllCaps    = env->GetMethodID(clsToggle, "setAllCaps", "(Z)V");
    jmethodID midTextSize   = env->GetMethodID(clsToggle, "setTextSize", "(IF)V");
    jmethodID midTextColor  = env->GetMethodID(clsToggle, "setTextColor", "(I)V");
    jmethodID midBtnGravity = env->GetMethodID(clsToggle, "setGravity", "(I)V");
    jmethodID midPadding    = env->GetMethodID(clsToggle, "setPadding", "(IIII)V");
    jmethodID midMinW       = env->GetMethodID(clsToggle, "setMinWidth", "(I)V");
    jmethodID midMinimumW   = env->GetMethodID(clsToggle, "setMinimumWidth", "(I)V");
    jmethodID midMinH       = env->GetMethodID(clsToggle, "setMinHeight", "(I)V");
    jmethodID midMinimumH   = env->GetMethodID(clsToggle, "setMinimumHeight", "(I)V");
    jmethodID midFocus      = env->GetMethodID(clsToggle, "setFocusable", "(Z)V");
    jmethodID midFocusTouch = env->GetMethodID(clsToggle, "setFocusableInTouchMode", "(Z)V");

    gMidSetBackground    = env->GetMethodID(clsToggle, "setBackground", "(Landroid/graphics/drawable/Drawable;)V");
    gMidSetClickable     = env->GetMethodID(clsToggle, "setClickable", "(Z)V");
    gMidSetLongClickable = env->GetMethodID(clsToggle, "setLongClickable", "(Z)V");
    gMidIsChecked        = env->GetMethodID(clsToggle, "isChecked", "()Z");
    gMidSetChecked       = env->GetMethodID(clsToggle, "setChecked", "(Z)V");
    gMidIsPressed        = env->GetMethodID(clsToggle, "isPressed", "()Z");
    gMidSetText          = env->GetMethodID(clsToggle, "setText", "(Ljava/lang/CharSequence;)V");
    gMidSetTextOn        = env->GetMethodID(clsToggle, "setTextOn", "(Ljava/lang/CharSequence;)V");
    gMidSetTextOff       = env->GetMethodID(clsToggle, "setTextOff", "(Ljava/lang/CharSequence;)V");
    gMidSetAlpha         = env->GetMethodID(clsToggle, "setAlpha", "(F)V");
    gMidGetLP            = env->GetMethodID(clsView, "getLayoutParams", "()Landroid/view/ViewGroup$LayoutParams;");
    gMidSetLP            = env->GetMethodID(clsView, "setLayoutParams", "(Landroid/view/ViewGroup$LayoutParams;)V");

    if (cekErrorJNI(env, "GetMethodID Toggle") || !midBtnCtor || !gMidIsChecked || !gMidSetChecked)
    {
        tulisLogTombol("GAGAL: Method ID ToggleButton tidak lengkap.");
        env->DeleteLocalRef(decorToken);
        bersihkanKelas();
        return;
    }

    // Hitung posisi default + override dari PosX_*/PosY_* di JutsuPack.ini
    bool aktifJutsu[JUMLAH_JUTSU] = { gShunshin.aktif, gShinra.aktif, gKaton.aktif, gKamui.aktif };
    bool vertikal = gTombol.susunanVertikal;
    int maxX = (lebarLandscape > ukuranPx) ? (lebarLandscape - ukuranPx) : 0;
    int maxY = (tinggiLandscape > ukuranPx) ? (tinggiLandscape - ukuranPx) : 0;

    int totalW = vertikal ? ukuranPx : 0;
    int totalH = vertikal ? 0 : ukuranPx;
    for (int i = 0; i < JUMLAH_JUTSU; ++i)
    {
        if (!aktifJutsu[i]) continue;
        int mKanan = (!vertikal && i < JUMLAH_JUTSU - 1) ? marginAntarPx : 0;
        int mBawah = (vertikal && i < JUMLAH_JUTSU - 1) ? marginAntarPx : 0;
        if (vertikal) totalH += ukuranPx + mBawah;
        else          totalW += ukuranPx + mKanan;
    }

    int curX = lebarLandscape - marginKananPx - totalW;
    int curY = marginAtasPx;
    int targetX[JUMLAH_JUTSU] = { 0, 0, 0, 0 };
    int targetY[JUMLAH_JUTSU] = { 0, 0, 0, 0 };
    int maskAktif = 0;
    int jumlahTombolAktif = 0;

    for (int i = 0; i < JUMLAH_JUTSU; ++i)
    {
        if (!aktifJutsu[i]) continue;
        if (gTombol.posX[i] >= 0 && gTombol.posY[i] >= 0)
        {
            targetX[i] = batasiInt(gTombol.posX[i], 0, maxX);
            targetY[i] = batasiInt(gTombol.posY[i], 0, maxY);
        }
        else
        {
            targetX[i] = batasiInt(curX, 0, maxX);
            targetY[i] = batasiInt(curY, 0, maxY);
        }
        gPosBtnX[i].store(targetX[i]);
        gPosBtnY[i].store(targetY[i]);
        maskAktif |= (1 << i);
        ++jumlahTombolAktif;

        int mKanan = (!vertikal && i < JUMLAH_JUTSU - 1) ? marginAntarPx : 0;
        int mBawah = (vertikal && i < JUMLAH_JUTSU - 1) ? marginAntarPx : 0;
        if (vertikal) curY += ukuranPx + mBawah;
        else          curX += ukuranPx + mKanan;
    }

    if (jumlahTombolAktif == 0)
    {
        tulisLogTombol("Info: Semua jutsu nonaktif di JutsuPack.ini.");
        gTombolDibuat.store(true);
        env->DeleteLocalRef(decorToken);
        bersihkanKelas();
        return;
    }

    auto siapkanBtn = [&](jobject btn, const char* teks, uint32_t isi, uint32_t garis,
                          int tebal, int sudut, float alpha, float sp, bool clickable)
    {
        env->CallVoidMethod(btn, midAllCaps, JNI_FALSE);
        env->CallVoidMethod(btn, midTextSize, 2, static_cast<jfloat>(sp));
        env->CallVoidMethod(btn, midTextColor, static_cast<jint>(0xFFFFFFFFu));
        env->CallVoidMethod(btn, midBtnGravity, 17);
        env->CallVoidMethod(btn, midPadding, 0, 0, 0, 0);
        if (midMinW) env->CallVoidMethod(btn, midMinW, 0);
        if (midMinimumW) env->CallVoidMethod(btn, midMinimumW, 0);
        if (midMinH) env->CallVoidMethod(btn, midMinH, 0);
        if (midMinimumH) env->CallVoidMethod(btn, midMinimumH, 0);
        if (midFocus) env->CallVoidMethod(btn, midFocus, JNI_FALSE);
        if (midFocusTouch) env->CallVoidMethod(btn, midFocusTouch, JNI_FALSE);
        if (gMidSetClickable) env->CallVoidMethod(btn, gMidSetClickable, clickable ? JNI_TRUE : JNI_FALSE);
        if (gMidSetLongClickable) env->CallVoidMethod(btn, gMidSetLongClickable, JNI_FALSE);
        if (gMidSetAlpha) env->CallVoidMethod(btn, gMidSetAlpha, static_cast<jfloat>(alpha));
        setBackgroundTombol(env, btn, isi, garis, tebal, sudut);
        env->CallVoidMethod(btn, gMidSetChecked, JNI_FALSE);
        setTeksTombol(env, btn, teks);
    };

    bool modeGeser = gDragModeAktif.load();
    bool berhasilWM = false;

    // 1) Utamakan WindowManager (TYPE_APPLICATION_PANEL + FLAG_SPLIT_TOUCH)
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

        jmethodID midGetWM  = env->GetMethodID(clsActivity, "getWindowManager", "()Landroid/view/WindowManager;");
        if (env->ExceptionCheck()) { env->ExceptionClear(); midGetWM = nullptr; }
        jmethodID midAddWM  = cariMethodWM("addView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        gMidWmUpdateLayout  = cariMethodWM("updateViewLayout", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        gMidWmRemoveView    = cariMethodWM("removeView", "(Landroid/view/View;)V");
        jmethodID midWMLPC  = env->GetMethodID(clsWMLP, "<init>", "(IIIII)V");
        gFidLpX             = env->GetFieldID(clsWMLP, "x", "I");
        gFidLpY             = env->GetFieldID(clsWMLP, "y", "I");
        gFidLpFlags         = env->GetFieldID(clsWMLP, "flags", "I");
        jfieldID fidGravity = env->GetFieldID(clsWMLP, "gravity", "I");
        jfieldID fidToken   = env->GetFieldID(clsWMLP, "token", "Landroid/os/IBinder;");
        jfieldID fidCutout  = env->GetFieldID(clsWMLP, "layoutInDisplayCutoutMode", "I");
        if (env->ExceptionCheck()) { env->ExceptionClear(); fidCutout = nullptr; }

        jint typePanel = bacaStaticIntAtau(env, clsWMLP, "TYPE_APPLICATION_PANEL", 1000);
        jint fNoFocus  = bacaStaticIntAtau(env, clsWMLP, "FLAG_NOT_FOCUSABLE", 0x00000008);
        jint fNoModal  = bacaStaticIntAtau(env, clsWMLP, "FLAG_NOT_TOUCH_MODAL", 0x00000020);
        jint fInScreen = bacaStaticIntAtau(env, clsWMLP, "FLAG_LAYOUT_IN_SCREEN", 0x00000100);
        jint fSplit    = bacaStaticIntAtau(env, clsWMLP, "FLAG_SPLIT_TOUCH", 0x00800000);
        gFlagNotTouchable = bacaStaticIntAtau(env, clsWMLP, "FLAG_NOT_TOUCHABLE", 0x00000010);
        gFlagBaseWm    = fNoFocus | fNoModal | fInScreen | fSplit;
        jint fmtTrans  = bacaStaticIntAtau(env, clsPF, "TRANSLUCENT", -3);

        if (!cekErrorJNI(env, "WM init") && midGetWM && midAddWM && gMidWmUpdateLayout &&
            gMidWmRemoveView && midWMLPC && gFidLpX && gFidLpY && gFidLpFlags && fidGravity && fidToken)
        {
            jobject wm = env->CallObjectMethod(act, midGetWM);
            if (!cekErrorJNI(env, "getWindowManager") && wm != nullptr)
            {
                gWmRef = env->NewGlobalRef(wm);
                gPakaiWindowManager = true;
                bool semuaOk = true;

                for (int i = 0; i < JUMLAH_JUTSU; ++i)
                {
                    if (!aktifJutsu[i]) continue;
                    jobject btn = env->NewObject(clsToggle, midBtnCtor, act);
                    if (!btn || cekErrorJNI(env, "new btn WM")) { semuaOk = false; break; }

                    siapkanBtn(btn, gLabelSiap[i], gWarnaIsi[i],
                               modeGeser ? 0xFFFACC15u : gWarnaGaris[i],
                               modeGeser ? tebalDragPx : tebalNormalPx,
                               sudutPx, modeGeser ? 0.95f : gAlphaSiap, teksSp, !modeGeser);

                    jint flags = modeGeser ? (gFlagBaseWm | gFlagNotTouchable) : gFlagBaseWm;
                    jobject lp = env->NewObject(clsWMLP, midWMLPC, ukuranPx, ukuranPx, typePanel, flags, fmtTrans);
                    if (!lp || cekErrorJNI(env, "new WMLP")) { env->DeleteLocalRef(btn); semuaOk = false; break; }

                    env->SetIntField(lp, fidGravity, 51); // Gravity.TOP | Gravity.LEFT
                    env->SetIntField(lp, gFidLpX, targetX[i]);
                    env->SetIntField(lp, gFidLpY, targetY[i]);
                    env->SetObjectField(lp, fidToken, decorToken);
                    if (fidCutout != nullptr) env->SetIntField(lp, fidCutout, 1); // SHORT_EDGES

                    env->CallVoidMethod(wm, midAddWM, btn, lp);
                    if (cekErrorJNI(env, "wm.addView btn"))
                    {
                        env->DeleteLocalRef(lp);
                        env->DeleteLocalRef(btn);
                        semuaOk = false;
                        break;
                    }

                    gBtnRef[i] = env->NewGlobalRef(btn);
                    gBtnWmParamsRef[i] = env->NewGlobalRef(lp);
                    gDetikTerakhir[i] = 0;
                    env->DeleteLocalRef(lp);
                    env->DeleteLocalRef(btn);
                }

                if (semuaOk && modeGeser)
                {
                    jobject sBtn = env->NewObject(clsToggle, midBtnCtor, act);
                    jobject sLp  = env->NewObject(clsWMLP, midWMLPC, -2, dpKePx(38), typePanel, gFlagBaseWm, fmtTrans);
                    if (sBtn && sLp && !cekErrorJNI(env, "new saveBtn WM"))
                    {
                        siapkanBtn(sBtn, "SIMPAN", 0xE6065F46u, 0xFF10B981u,
                                   tebalNormalPx, dpKePx(19), 0.96f, 12.0f, true);
                        env->CallVoidMethod(sBtn, midPadding, dpKePx(18), 0, dpKePx(18), 0);
                        env->SetIntField(sLp, fidGravity, 49); // Gravity.TOP | Gravity.CENTER_HORIZONTAL
                        env->SetIntField(sLp, gFidLpX, 0);
                        env->SetIntField(sLp, gFidLpY, dpKePx(14));
                        env->SetObjectField(sLp, fidToken, decorToken);
                        if (fidCutout != nullptr) env->SetIntField(sLp, fidCutout, 1);
                        env->CallVoidMethod(wm, midAddWM, sBtn, sLp);
                        if (!cekErrorJNI(env, "wm.addView saveBtn"))
                        {
                            gSaveBtnRef = env->NewGlobalRef(sBtn);
                            gSaveWmParamsRef = env->NewGlobalRef(sLp);
                        }
                    }
                    if (sLp) env->DeleteLocalRef(sLp);
                    if (sBtn) env->DeleteLocalRef(sBtn);
                }

                env->DeleteLocalRef(wm);
                if (semuaOk)
                {
                    berhasilWM = true;
                    tulisLogTombol("UI_MODE: WindowManager (TYPE_APPLICATION_PANEL + FLAG_SPLIT_TOUCH)");
                }
                else
                {
                    tulisLogTombol("WM_FALLBACK: gagal addView WindowManager, beralih ke FrameLayout...");
                    bersihkanRefTombol(env);
                }
            }
        }
    }

    // 2) Fallback: FrameLayout + addContentView (tetap bisa drag per tombol)
    bool berhasilFL = false;
    if (!berhasilWM && clsFL != nullptr && clsFLP != nullptr)
    {
        jmethodID midAddContent = env->GetMethodID(clsActivity, "addContentView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        jmethodID midFLCtor     = env->GetMethodID(clsFL, "<init>", "(Landroid/content/Context;)V");
        jmethodID midFLAdd      = env->GetMethodID(clsFL, "addView", "(Landroid/view/View;Landroid/view/ViewGroup$LayoutParams;)V");
        jmethodID midFLPCtor    = env->GetMethodID(clsFLP, "<init>", "(III)V");
        gMidFlpSetMargins       = env->GetMethodID(clsFLP, "setMargins", "(IIII)V");

        if (midAddContent && midFLCtor && midFLAdd && midFLPCtor && gMidFlpSetMargins)
        {
            jobject fl = env->NewObject(clsFL, midFLCtor, act);
            if (fl && !cekErrorJNI(env, "new FrameLayout"))
            {
                for (int i = 0; i < JUMLAH_JUTSU; ++i)
                {
                    if (!aktifJutsu[i]) continue;
                    jobject btn = env->NewObject(clsToggle, midBtnCtor, act);
                    if (!btn || cekErrorJNI(env, "new btn FL")) continue;

                    siapkanBtn(btn, gLabelSiap[i], gWarnaIsi[i],
                               modeGeser ? 0xFFFACC15u : gWarnaGaris[i],
                               modeGeser ? tebalDragPx : tebalNormalPx,
                               sudutPx, modeGeser ? 0.95f : gAlphaSiap, teksSp, !modeGeser);

                    jobject flp = env->NewObject(clsFLP, midFLPCtor, ukuranPx, ukuranPx, 51);
                    if (flp != nullptr)
                    {
                        env->CallVoidMethod(flp, gMidFlpSetMargins, targetX[i], targetY[i], 0, 0);
                        env->CallVoidMethod(fl, midFLAdd, btn, flp);
                        env->DeleteLocalRef(flp);
                    }
                    gBtnRef[i] = env->NewGlobalRef(btn);
                    gDetikTerakhir[i] = 0;
                    env->DeleteLocalRef(btn);
                }

                if (modeGeser)
                {
                    jobject sBtn = env->NewObject(clsToggle, midBtnCtor, act);
                    jobject sFlp = env->NewObject(clsFLP, midFLPCtor, -2, dpKePx(38), 49);
                    if (sBtn && sFlp)
                    {
                        siapkanBtn(sBtn, "SIMPAN", 0xE6065F46u, 0xFF10B981u,
                                   tebalNormalPx, dpKePx(19), 0.96f, 12.0f, true);
                        env->CallVoidMethod(sBtn, midPadding, dpKePx(18), 0, dpKePx(18), 0);
                        env->CallVoidMethod(sFlp, gMidFlpSetMargins, 0, dpKePx(14), 0, 0);
                        env->CallVoidMethod(fl, midFLAdd, sBtn, sFlp);
                        gSaveBtnRef = env->NewGlobalRef(sBtn);
                    }
                    if (sFlp) env->DeleteLocalRef(sFlp);
                    if (sBtn) env->DeleteLocalRef(sBtn);
                }

                jobject rootLP = env->NewObject(clsFLP, midFLPCtor, -1, -1, 51);
                if (rootLP != nullptr)
                {
                    env->CallVoidMethod(act, midAddContent, fl, rootLP);
                    env->DeleteLocalRef(rootLP);
                }
                if (!cekErrorJNI(env, "addContentView FL"))
                {
                    gContainerRef = env->NewGlobalRef(fl);
                    berhasilFL = true;
                    tulisLogTombol("UI_MODE: Fallback FrameLayout");
                }
                env->DeleteLocalRef(fl);
            }
        }
    }

    if (berhasilWM || berhasilFL)
    {
        gActivityRef = env->NewGlobalRef(act);
        gMaskTombolAktif.store(maskAktif);
        gTombolDibuat.store(true);

        float uPx = static_cast<float>(ukuranPx);
        float padPx = uPx * 0.18f;
        for (int i = 0; i < JUMLAH_JUTSU; ++i)
        {
            if ((maskAktif & (1 << i)) == 0) continue;
            setKotakTombolIdx(i, static_cast<float>(targetX[i]), static_cast<float>(targetY[i]),
                              static_cast<float>(targetX[i]) + uPx, static_cast<float>(targetY[i]) + uPx, padPx);
        }

        char buf[180];
        std::snprintf(buf, sizeof(buf),
            "BERHASIL membuat %d tombol! Layar=%dx%d UkuranPx=%d ModeGeser=%d WM=%d",
            jumlahTombolAktif, lebarLandscape, tinggiLandscape, ukuranPx, modeGeser ? 1 : 0, berhasilWM ? 1 : 0);
        tulisLogTombol(buf);

        if (gBisaShowToast)
        {
            if (modeGeser) aml->ShowToast(true, "Mode Geser AKTIF: seret SHN/SNR/KTN/KMU lalu ketuk SIMPAN");
            else aml->ShowToast(false, "Jutsu Pack v0.2: %d tombol aktif!", jumlahTombolAktif);
        }
    }
    else
    {
        bersihkanRefTombol(env);
    }

    env->DeleteLocalRef(decorToken);
    bersihkanKelas();
}

// ==========================================
// 5B. FUNGSI JURUS TAHAP 4 (SHUNSHIN)
// ==========================================
struct CVector
{
    float x;
    float y;
    float z;
};

using FnFindPlayerPed       = void* (*)(int);
using FnFindPlayerVehicle   = void* (*)(int, bool);
using FnFindPlayerCoors     = CVector (*)(int);
using FnFindPlayerHeading   = float (*)(int);
using FnTeleport            = void (*)(void*, CVector, std::uint8_t);
using FnFindGroundZ2D       = float (*)(float, float);
using FnFindGroundZ3D       = float (*)(float, float, float, bool*, void**);
using FnCreateFxSystem      = void* (*)(void*, const char*, CVector*, void*, std::uint8_t);
using FnPlayAndKill         = void (*)(void*);
using FnFindObjectsInRange  = void (*)(const CVector*, float, bool, short*, short, void**, bool, bool, bool, bool, bool);
using FnApplyMoveForce      = void (*)(void*, CVector);
using FnGenerateDamageEvent = void (*)(void*, void*, int, int, int, int);

using FnAddExplosion      = bool (*)(void*, void*, int, CVector, std::uint32_t, std::uint8_t, float, std::uint8_t);
using FnGetBoundCentre    = void (*)(void*, CVector*);
using FnApplyTurnForce    = void (*)(void*, CVector, CVector);
using FnSwitchVehPhysics  = void (*)(void*);
using FnAddToMovingList   = void (*)(void*);

static std::atomic<bool> gMintaShunshin(false);
static std::atomic<bool> gMintaShinra(false);
static std::atomic<bool> gMintaKaton(false);
static bool gSudahLogFxShunshin = false;

static bool    gKatonAktifJalan   = false;
static CVector gKatonAwal         = { 0.0f, 0.0f, 0.0f };
static float   gKatonDx           = 0.0f;
static float   gKatonDy           = 0.0f;
static float   gKatonJarakAntar   = 3.5f;
static int     gKatonLangkah      = 0;
static int     gKatonTotal        = 0;
static double  gKatonWaktuBerikut = 0.0;
static int     gShinraSisaGelombang = 0;
static CVector gShinraPusat         = { 0.0f, 0.0f, 0.0f };
static float   gShinraRadiusAktif   = 10.0f;
static float   gShinraKekuatanAktif = 15.0f;
static double  gShinraWaktuBerikut  = 0.0;

using FnFxVoid    = void (*)(void*);
using FnFxRate    = void (*)(void*, float);
using FnFxDestroy = void (*)(void*, void*);
using FnGetAnimBlock        = void* (*)(const char*);
using FnGetAnimBlockIdx     = int   (*)(const char*);
using FnGetAnimFromBlock    = void* (*)(const char*, const void*);
using FnUncompressAnim      = void  (*)(void*);
using FnBlendAnimHier       = void* (*)(void*, void*, int, float);
using FnBlendAnimId         = void* (*)(void*, int, int, float);
using FnRpAnimClumpIsInit   = int   (*)(void*);
using FnRpAnimClumpGetAssoc = void* (*)(void*, const char*);
using FnAddAnimBlockRef     = void  (*)(int);

static FnGetAnimBlock        gFnGetAnimBlock        = nullptr;
static FnGetAnimBlockIdx     gFnGetAnimBlockIdx     = nullptr;
static FnGetAnimFromBlock    gFnGetAnimFromBlock    = nullptr;
static FnUncompressAnim      gFnUncompressAnim      = nullptr;
static FnBlendAnimHier       gFnBlendAnimHier       = nullptr;
static FnBlendAnimId         gFnBlendAnimId         = nullptr;
static FnRpAnimClumpIsInit   gFnRpAnimClumpIsInit   = nullptr;
static FnRpAnimClumpGetAssoc gFnRpAnimClumpGetAssoc = nullptr;
static FnAddAnimBlockRef     gFnAddAnimBlockRef     = nullptr;
static bool                  gSudahProbeAnim        = false;
struct JutsuVec2 { float x; float y; };

using FnRpAnimRemoveAssoc    = void      (*)(void*, unsigned int);
using FnRpAnimSetBlendDeltas = void      (*)(void*, unsigned int, float);
using FnTouchIsDown          = bool      (*)(int);
using FnTouchGetPos          = JutsuVec2 (*)(int);
using FnOSPointerNum         = int       (*)();

static FnRpAnimRemoveAssoc    gFnRpAnimRemoveAssoc    = nullptr;
static FnRpAnimSetBlendDeltas gFnRpAnimSetBlendDeltas = nullptr;
static FnTouchIsDown          gFnTouchIsDown          = nullptr;
static FnTouchGetPos          gFnTouchGetPos          = nullptr;
static FnOSPointerNum         gFnOSPointerNum         = nullptr;

static bool        gAnimJutsuAktif   = false;
static bool        gAnimSudahFade    = false;
static double      gAnimWaktuFade    = 0.0;
static double      gAnimWaktuHapus   = 0.0;
static const char* gAnimAktifNama    = nullptr;

static bool        gTouchWasDown[5]  = {};
static int         gTouchLogCount    = 0;
static bool        gTouchInitLogged  = false;
struct KotakTombol
{
    std::atomic<float> x1{0.0f}, y1{0.0f}, x2{0.0f}, y2{0.0f};
    std::atomic<float> pad{20.0f};
    std::atomic<bool>  siap{false};
};

static KotakTombol gKotakSHN;
static KotakTombol gKotakSNR;
static KotakTombol gKotakKTN;
static KotakTombol gKotakKMU;

static double gWaktuHitTombol[JUMLAH_JUTSU] = { -100.0, -100.0, -100.0, -100.0 };
static double gWaktuTouchTombol[JUMLAH_JUTSU] = { -100.0, -100.0, -100.0, -100.0 };
// Sesuaikan nilai cooldown multi-touch (detik) dengan CD masing-masing jurus
static double ambilCooldownJutsu(int idx)
{
    if (idx == 0) return static_cast<double>(gShunshin.cooldown);
    if (idx == 1) return static_cast<double>(gShinra.cooldown);
    if (idx == 2) return static_cast<double>(gKaton.cooldown);
    return 0.0;
}

static void setKotakTombol(KotakTombol& k, float x1, float y1, float x2, float y2, float padPx)
{
    float p = (padPx < 12.0f) ? 12.0f : padPx;
    k.x1.store(x1);
    k.y1.store(y1);
    k.x2.store(x2);
    k.y2.store(y2);
    k.pad.store(p);
    k.siap.store(true);
}
static void setKotakTombolIdx(int idx, float x1, float y1, float x2, float y2, float padPx)
{
    if (idx == 0)      setKotakTombol(gKotakSHN, x1, y1, x2, y2, padPx);
    else if (idx == 1) setKotakTombol(gKotakSNR, x1, y1, x2, y2, padPx);
    else if (idx == 2) setKotakTombol(gKotakKTN, x1, y1, x2, y2, padPx);
    else if (idx == 3) setKotakTombol(gKotakKMU, x1, y1, x2, y2, padPx);
}
static bool dalamKotak(float x, float y, const KotakTombol& k)
{
    if (!k.siap.load()) return false;
    float p = k.pad.load();
    return (x >= (k.x1.load() - p) && x <= (k.x2.load() + p) &&
            y >= (k.y1.load() - p) && y <= (k.y2.load() + p));
}


static FnFindPlayerPed       gFnFindPlayerPed       = nullptr;
static FnFindPlayerVehicle   gFnFindPlayerVehicle   = nullptr;
static FnFindPlayerCoors     gFnFindPlayerCoors     = nullptr;
static FnFindPlayerHeading   gFnFindPlayerHeading   = nullptr;
static FnTeleport            gFnTeleport            = nullptr;
static FnFindGroundZ2D       gFnFindGroundZ2D       = nullptr;
static FnFindGroundZ3D       gFnFindGroundZ3D       = nullptr;
static void*                 gPtrFxMan              = nullptr;
static FnCreateFxSystem      gFnCreateFxSystem      = nullptr;
static FnPlayAndKill         gFnPlayAndKill         = nullptr;
static FnFindObjectsInRange  gFnFindObjectsInRange  = nullptr;
static FnApplyMoveForce      gFnApplyMoveForce      = nullptr;
static FnGenerateDamageEvent gFnGenerateDamageEvent = nullptr;
static FnAddExplosion      gFnAddExplosion      = nullptr;
static FnFxVoid       gFnFxPlay          = nullptr;
static FnFxVoid       gFnFxStop          = nullptr;
static FnFxVoid       gFnFxKill          = nullptr;
static FnFxRate       gFnFxRate          = nullptr;
static FnFxDestroy    gFnFxDestroy       = nullptr;
static FnTeleport     gFnTeleportEntity  = nullptr;
static std::uintptr_t gZtvBoat           = 0;
static std::uintptr_t gZtvPlane          = 0;
static std::uintptr_t gZtvHeli           = 0;
static std::uintptr_t gZtvBike           = 0;
static std::uintptr_t gZtvBmx            = 0;
static void*          gShinraFxAktif[24]  = {};
static int            gShinraFxJumlah     = 0;
static double         gShinraFxWaktuHapus = 0.0;

static FnGetBoundCentre    gFnGetBoundCentre    = nullptr;
static FnApplyTurnForce    gFnApplyTurnForce    = nullptr;
static FnSwitchVehPhysics  gFnSwitchVehPhysics  = nullptr;
static FnAddToMovingList   gFnAddToMovingList   = nullptr;
static std::uintptr_t      gZtvTrain            = 0;
static std::uintptr_t gZtvAutomobile = 0;
static std::uintptr_t gZtvVehicle    = 0;
using FnGetColModel = void* (*)(void*);
static FnGetColModel  gFnGetColModel = nullptr;
static std::uintptr_t gZtvMonster    = 0;
static std::uintptr_t gZtvTrailer    = 0;
static std::uintptr_t gZtvQuad       = 0;
static std::uintptr_t gZtvPed        = 0;
static std::uintptr_t gZtvPlayerPed  = 0;
static std::uintptr_t gZtvObject     = 0;



static std::uintptr_t cariSimbolGTASA(void* handle, const char* nama)
{
    if (handle == nullptr || nama == nullptr) return 0;
    if (aml != nullptr) return aml->GetSym(handle, nama);
    return reinterpret_cast<std::uintptr_t>(dlsym(handle, nama));
}

static std::uintptr_t cariSimbolPilih(void* handle, const char* label, const char* const* daftar, int jumlah)
{
    for (int i = 0; i < jumlah; ++i)
    {
        std::uintptr_t addr = cariSimbolGTASA(handle, daftar[i]);
        if (addr != 0)
        {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "SIMBOL [ADA] %-19s -> %s", label, daftar[i]);
            tulisLogTombol(buf);
            return addr;
        }
    }
    char buf[120];
    std::snprintf(buf, sizeof(buf), "SIMBOL [NO ] %-19s", label);
    tulisLogTombol(buf);
    return 0;
}
static int scanSimbolAnimCallback(struct dl_phdr_info* info, size_t, void*)
{
    if (info == nullptr || info->dlpi_name == nullptr) return 0;
    if (std::strstr(info->dlpi_name, "libGTASA.so") == nullptr) return 0;

    if (info->dlpi_phdr == nullptr || info->dlpi_phnum == 0)
    {
        tulisLogTombol("ANIM_SYM GAGAL: phdr kosong.");
        return 1;
    }

    struct RentangMem { std::uintptr_t awal; std::uintptr_t akhir; };
    RentangMem seg[16] = {};
    int jmlSeg = 0;
    std::uintptr_t baseAddr = static_cast<std::uintptr_t>(info->dlpi_addr);
    std::uintptr_t dynAddr = 0;

    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i)
    {
        const ElfW(Phdr)& ph = info->dlpi_phdr[i];
        std::uintptr_t s = baseAddr + static_cast<std::uintptr_t>(ph.p_vaddr);
        if (ph.p_type == PT_LOAD && (ph.p_flags & PF_R) != 0 && jmlSeg < 16)
        {
            seg[jmlSeg++] = { s, s + static_cast<std::uintptr_t>(ph.p_memsz) };
        }
        else if (ph.p_type == PT_DYNAMIC)
        {
            dynAddr = s;
        }
    }

    auto dalamRentang = [&](std::uintptr_t addr, std::size_t len) -> bool
    {
        for (int i = 0; i < jmlSeg; ++i)
        {
            if (addr >= seg[i].awal && addr <= seg[i].akhir && len <= (seg[i].akhir - addr))
                return true;
        }
        return false;
    };

    auto fixAddr = [&](std::uintptr_t p) -> std::uintptr_t
    {
        if (p == 0) return 0;
        if (dalamRentang(p, 1)) return p;
        if (p <= UINTPTR_MAX - baseAddr && dalamRentang(baseAddr + p, 1)) return baseAddr + p;
        return 0;
    };

    if (dynAddr == 0 || !dalamRentang(dynAddr, sizeof(ElfW(Dyn))))
    {
        tulisLogTombol("ANIM_SYM GAGAL: PT_DYNAMIC tidak terbaca.");
        return 1;
    }

    std::uintptr_t symtabRaw = 0;
    std::uintptr_t strtabRaw = 0;
    std::size_t strSz = 0;
    std::uintptr_t hashRaw = 0;
    std::uintptr_t gnuHashRaw = 0;

    const ElfW(Dyn)* dyn = reinterpret_cast<const ElfW(Dyn)*>(dynAddr);
    for (std::size_t k = 0; k < 256; ++k)
    {
        if (!dalamRentang(dynAddr + k * sizeof(ElfW(Dyn)), sizeof(ElfW(Dyn)))) break;
        if (dyn[k].d_tag == DT_NULL) break;
        switch (dyn[k].d_tag)
        {
            case DT_SYMTAB:   symtabRaw  = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_STRTAB:   strtabRaw  = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_STRSZ:    strSz      = static_cast<std::size_t>(dyn[k].d_un.d_val);    break;
            case DT_HASH:     hashRaw    = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_GNU_HASH: gnuHashRaw = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            default: break;
        }
    }

    std::uintptr_t symtabAddr  = fixAddr(symtabRaw);
    std::uintptr_t strtabAddr  = fixAddr(strtabRaw);
    std::uintptr_t hashAddr    = fixAddr(hashRaw);
    std::uintptr_t gnuHashAddr = fixAddr(gnuHashRaw);

    if (symtabAddr == 0 || strtabAddr == 0 || strSz == 0)
    {
        tulisLogTombol("ANIM_SYM GAGAL: SYMTAB/STRTAB tidak lengkap.");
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
        std::uint32_t nbuckets  = gh[0];
        std::uint32_t symoffset = gh[1];
        std::uint32_t bloomSize = gh[2];
        std::uintptr_t bucketsAddr = gnuHashAddr + 16u +
            static_cast<std::uintptr_t>(bloomSize) * sizeof(ElfW(Addr));

        if (nbuckets > 0 && nbuckets < 200000u && bloomSize < 200000u &&
            dalamRentang(bucketsAddr, static_cast<std::size_t>(nbuckets) * 4u))
        {
            const std::uint32_t* buckets = reinterpret_cast<const std::uint32_t*>(bucketsAddr);
            std::uint32_t maxIdx = 0;
            for (std::uint32_t b = 0; b < nbuckets; ++b)
            {
                if (buckets[b] > maxIdx) maxIdx = buckets[b];
            }
            if (maxIdx < symoffset)
            {
                jmlSym = symoffset;
            }
            else
            {
                const std::uint32_t* chains = buckets + nbuckets;
                while (maxIdx < 200000u)
                {
                    std::uintptr_t ce = reinterpret_cast<std::uintptr_t>(&chains[maxIdx - symoffset]);
                    if (!dalamRentang(ce, 4u)) break;
                    std::uint32_t h = chains[maxIdx - symoffset];
                    ++maxIdx;
                    if ((h & 1u) != 0u) break;
                }
                jmlSym = maxIdx;
            }
        }
    }

    if (jmlSym == 0 || jmlSym > 200000u)
    {
        char errBuf[96];
        std::snprintf(errBuf, sizeof(errBuf), "ANIM_SYM GAGAL: jmlSym tidak valid (%u).", jmlSym);
        tulisLogTombol(errBuf);
        return 1;
    }

    auto adalahDigit = [](char c) -> bool { return c >= '1' && c <= '9'; };
    auto cocokKelas = [&](const char* s, const char* cls, bool izinkanCtor = false) -> bool
    {
        if (s == nullptr || cls == nullptr) return false;
        const char* p = nullptr;
        if (std::strncmp(s, "_ZN", 3) == 0) p = s + 3;
        else if (std::strncmp(s, "_ZNK", 4) == 0) p = s + 4;
        else return false;

        std::size_t n = std::strlen(cls);
        if (std::strncmp(p, cls, n) != 0) return false;
        char next = p[n];
        if (adalahDigit(next)) return true;
        if (izinkanCtor && next == 'C' && (p[n + 1] == '1' || p[n + 1] == '2')) return true;
        return false;
    };
    auto adaKata = [](const char* s, const char* const* list, int jml) -> bool
    {
        for (int k = 0; k < jml; ++k)
        {
            if (std::strstr(s, list[k]) != nullptr) return true;
        }
        return false;
    };

    const char* kColGlobal[] = {
        "ProcessEntityCollision", "ProcessCollision", "ProcessShift",
        "ProcessVerticalLine", "TestCollision", "CheckCollision",
        "ApplyCollision", "TestForCollision", "UsesCollision",
        "SetUsesCollision", "CollisionProof", "BulletProof",
        "FireProof", "ExplosionProof", "MeleeProof",
        "NoClip", "Invincible", "MakePlayerSafe"
    };
    const char* kColSkipGlobal[] = {
        "ModelInfo", "ColStore", "ColAccel", "ColModel", "Plugin",
        "Widget", "Menu", "Script", "Audio", "Stats", "Debug", "Text"
    };
    const char* kColPhysical[] = {
        "Collision", "Control", "Shift", "Buoyancy", "MoveForce",
        "TurnForce", "Friction", "Spring", "Speed", "Velocity",
        "Gravity", "MovingList", "ApplyForce", "Reset", "Proof",
        "Flag", "Touch", "Freeze", "Damage"
    };
    const char* kColEntity[] = {
        "Collision", "Touching", "Bound", "Sphere", "Control",
        "Shift", "Flag", "ColModel", "GetIsType", "GetMatrix",
        "UpdateRw", "SetPosn", "GetPosn", "Proof", "Status",
        "Attach", "Detach"
    };
    const char* kColPed[] = {
        "Collision", "Control", "Shift", "Buoyancy", "Ground",
        "Damage", "Health", "Fire", "Kill", "Death", "Fall",
        "Knock", "PedState", "MoveState", "Clear", "IsPlayer",
        "CanBe", "Attach", "Detach", "Fight", "Strike", "Hit",
        "Ragdoll", "React", "Proof", "Freeze", "Flag"
    };
    const char* kColPlayer[] = {
        "Collision", "Control", "Damage", "Health", "Fire",
        "Busted", "Wasted", "Clear", "DoStuff", "Compute",
        "Inflict", "Wanted", "Kill", "Fall", "Hit", "Proof",
        "Safe", "Flag", "Strike", "Fight", "Move", "Physics"
    };
    const char* kColCCol[] = {
        "Process", "Test", "Line", "Sphere", "Vertical",
        "ColModels", "Point", "Check", "Calc", "Box"
    };
    const char* kColCColSkip[] = {
        "TrianglePlanes", "Draw", "Sort", "Init", "Shutdown", "Memory"
    };
    const char* kColVeh[] = {
        "Collision", "InflictDamage", "KillPed", "Damage", "HitPed"
    };
    const char* kColTrain[] = {
        "Collision", "InflictDamage", "KillPed", "Damage", "HitPed", "Control"
    };

    const char* kRayGlobal[] = {
        "ProcessLineOfSight", "GetIsLineOfSightClear", "TestSphereAgainst",
        "DoBulletImpact", "FireInstantHit"
    };
    const char* kRayWorld[] = {
        "LineOfSight", "VerticalLine", "Sphere", "GroundZ",
        "PedsAfterPreRender", "FindObjects", "TriggerExplosion",
        "SetPedsOnFire", "Players", "PlayerInFocus", "FindPlayer",
        "Add", "Remove", "TestFor", "Extinguish", "Process", "CallPolice"
    };
    const char* kRayWeapon[] = {
        "Fire", "Bullet", "LineOfSight", "Damage", "Melee",
        "Explosion", "Projectile", "Target", "Impact", "CheckFor",
        "Update", "Hit", "Test"
    };
    const char* kRayProj[] = {
        "Update", "Add", "Explode", "Remove", "Test", "Fire"
    };

    const char* kDmgGlobal[] = {
        "InflictDamage", "DamageResponse", "FightStrike",
        "ComputeDamage", "KillPedWithCar"
    };
    const char* kDmgFire[] = {
        "Start", "Extinguish", "Update", "FindNearest",
        "IsScript", "Process", "Create", "Clear", "Num"
    };
    const char* kDmgEvent[] = {
        "Affects", "Compute", "Process", "Response", "Create",
        "Add", "CanBe", "Clone", "GetEvent"
    };
    const char* kDmgTaskCls[] = {
        "CTaskSimpleBeHit", "CTaskSimpleFall", "CTaskSimpleHitWall",
        "CTaskSimpleOnFire", "CTaskSimpleFight", "CTaskSimpleChoking",
        "CTaskSimpleHitByGun", "CTaskComplexFallAndGetUp", "CTaskSimpleKnock",
        "CTaskSimpleGetUp"
    };
    const char* kDmgTaskFn[] = {
        "ProcessPed", "FightStrike", "Hit", "Create", "Start", "Compute", "Calc"
    };
    const char* kDmgPInfo[] = {
        "Safe", "Proof", "Invinc", "Damage", "Health",
        "Wanted", "Process", "Kill", "Death"
    };

    const char* kVtvExact[] = {
        "_ZTV7CEntity", "_ZTV9CPhysical", "_ZTV4CPed", "_ZTV10CPlayerPed",
        "_ZTV8CVehicle", "_ZTV11CAutomobile", "_ZTV6CTrain", "_ZTV7CObject",
        "_ZTV9CBuilding", "_ZTV6CDummy", "_ZTV5CBike", "_ZTV5CBoat",
        "_ZTV5CHeli", "_ZTV6CPlane"
    };
    const char* kWorldData[] = {
        "Ignore", "Collision", "Shift", "LoS", "LineOfSight",
        "Player", "Fire", "Force", "Cutscene", "Ground", "Moving"
    };

    int dicetak = 0;
    int dicetakTouch = 0;
    int dicetakCol = 0, totalCol = 0;
    int dicetakRay = 0, totalRay = 0;
    int dicetakDmg = 0, totalDmg = 0;
    int dicetakVtv = 0, totalVtv = 0;
    tulisLogTombol("KAMUI_PROBE MULAI");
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

        bool isStream =
            (std::strstr(nama, "CAnimManager") != nullptr) ||
            (std::strstr(nama, "AnimBlock") != nullptr) ||
            (std::strstr(nama, "LoadAnim") != nullptr) ||
            (std::strstr(nama, "IFP") != nullptr) ||
            (std::strstr(nama, "Ifp") != nullptr) ||
            (std::strstr(nama, "CStreaming") != nullptr &&
             (std::strstr(nama, "RequestModel") != nullptr ||
              std::strstr(nama, "LoadAllRequested") != nullptr ||
              std::strstr(nama, "LoadRequested") != nullptr ||
              std::strstr(nama, "SetModelIsDeletable") != nullptr ||
              std::strstr(nama, "RemoveModel") != nullptr ||
              std::strstr(nama, "HasModelLoaded") != nullptr ||
              std::strstr(nama, "aInfoForModel") != nullptr ||
              std::strstr(nama, "Anim") != nullptr ||
              std::strstr(nama, "Ifp") != nullptr ||
              std::strstr(nama, "IFP") != nullptr));

        if (isStream)
        {
            if (dicetak < 250)
            {
                char buf[320];
                std::snprintf(buf, sizeof(buf), "STREAM_SYM [t=%u] %s",
                              static_cast<unsigned>(sym.st_info & 0x0Fu), nama);
                tulisLogTombol(buf);
                ++dicetak;
            }
        }

        bool isTouch =
            (std::strstr(nama, "TouchInterface") != nullptr) ||
            (std::strstr(nama, "OS_Pointer") != nullptr) ||
            (std::strstr(nama, "SwitchVehicleToRealPhysics") != nullptr) ||
            (std::strstr(nama, "AddToMovingList") != nullptr) ||
            (std::strstr(nama, "Widget") != nullptr && std::strstr(nama, "Touch") != nullptr);

        if (isTouch && dicetakTouch < 250)
        {
            char buf[320];
            std::snprintf(buf, sizeof(buf), "TOUCH_SYM [t=%u] %s",
                          static_cast<unsigned>(sym.st_info & 0x0Fu), nama);
            tulisLogTombol(buf);
            ++dicetakTouch;
        }

        unsigned symTipe = static_cast<unsigned>(sym.st_info & 0x0Fu);
        bool isVtv = false;
        for (int k = 0; k < static_cast<int>(sizeof(kVtvExact) / sizeof(kVtvExact[0])); ++k)
        {
            if (std::strcmp(nama, kVtvExact[k]) == 0) { isVtv = true; break; }
        }
        if (!isVtv && symTipe == 1u && cocokKelas(nama, "6CWorld") &&
            adaKata(nama, kWorldData, static_cast<int>(sizeof(kWorldData) / sizeof(kWorldData[0]))))
        {
            isVtv = true;
        }

        if (isVtv)
        {
            ++totalVtv;
            if (dicetakVtv < 60)
            {
                char buf[320];
                std::snprintf(buf, sizeof(buf), "KAMUI_VTV [t=%u] %s", symTipe, nama);
                tulisLogTombol(buf);
                ++dicetakVtv;
            }
            continue;
        }

        bool isRay =
            adaKata(nama, kRayGlobal, static_cast<int>(sizeof(kRayGlobal) / sizeof(kRayGlobal[0]))) ||
            (cocokKelas(nama, "6CWorld") &&
             adaKata(nama, kRayWorld, static_cast<int>(sizeof(kRayWorld) / sizeof(kRayWorld[0])))) ||
            (cocokKelas(nama, "7CWeapon") &&
             adaKata(nama, kRayWeapon, static_cast<int>(sizeof(kRayWeapon) / sizeof(kRayWeapon[0])))) ||
            ((cocokKelas(nama, "11CBulletInfo") ||
              cocokKelas(nama, "11CProjectile") ||
              cocokKelas(nama, "15CProjectileInfo")) &&
             adaKata(nama, kRayProj, static_cast<int>(sizeof(kRayProj) / sizeof(kRayProj[0]))));

        if (isRay)
        {
            ++totalRay;
            if (dicetakRay < 220)
            {
                char buf[320];
                std::snprintf(buf, sizeof(buf), "KAMUI_RAY [t=%u] %s", symTipe, nama);
                tulisLogTombol(buf);
                ++dicetakRay;
            }
            continue;
        }

        bool isCol =
            (adaKata(nama, kColGlobal, static_cast<int>(sizeof(kColGlobal) / sizeof(kColGlobal[0]))) &&
             !adaKata(nama, kColSkipGlobal, static_cast<int>(sizeof(kColSkipGlobal) / sizeof(kColSkipGlobal[0])))) ||
            (cocokKelas(nama, "9CPhysical") &&
             adaKata(nama, kColPhysical, static_cast<int>(sizeof(kColPhysical) / sizeof(kColPhysical[0])))) ||
            (cocokKelas(nama, "7CEntity") &&
             adaKata(nama, kColEntity, static_cast<int>(sizeof(kColEntity) / sizeof(kColEntity[0])))) ||
            (cocokKelas(nama, "4CPed") &&
             adaKata(nama, kColPed, static_cast<int>(sizeof(kColPed) / sizeof(kColPed[0])))) ||
            (cocokKelas(nama, "10CPlayerPed") &&
             adaKata(nama, kColPlayer, static_cast<int>(sizeof(kColPlayer) / sizeof(kColPlayer[0])))) ||
            (cocokKelas(nama, "10CCollision") &&
             adaKata(nama, kColCCol, static_cast<int>(sizeof(kColCCol) / sizeof(kColCCol[0]))) &&
             !adaKata(nama, kColCColSkip, static_cast<int>(sizeof(kColCColSkip) / sizeof(kColCColSkip[0])))) ||
            (cocokKelas(nama, "6CTrain") &&
             adaKata(nama, kColTrain, static_cast<int>(sizeof(kColTrain) / sizeof(kColTrain[0])))) ||
            ((cocokKelas(nama, "8CVehicle") ||
              cocokKelas(nama, "11CAutomobile") ||
              cocokKelas(nama, "5CBike") ||
              cocokKelas(nama, "7CObject")) &&
             adaKata(nama, kColVeh, static_cast<int>(sizeof(kColVeh) / sizeof(kColVeh[0]))));

        if (isCol)
        {
            ++totalCol;
            if (dicetakCol < 350)
            {
                char buf[320];
                std::snprintf(buf, sizeof(buf), "KAMUI_COL [t=%u] %s", symTipe, nama);
                tulisLogTombol(buf);
                ++dicetakCol;
            }
            continue;
        }

        bool isDmg =
            adaKata(nama, kDmgGlobal, static_cast<int>(sizeof(kDmgGlobal) / sizeof(kDmgGlobal[0]))) ||
            cocokKelas(nama, "10CExplosion") ||
            cocokKelas(nama, "28CPedDamageResponseCalculator", true) ||
            cocokKelas(nama, "12CEventDamage", true) ||
            ((cocokKelas(nama, "12CFireManager") || cocokKelas(nama, "5CFire")) &&
             adaKata(nama, kDmgFire, static_cast<int>(sizeof(kDmgFire) / sizeof(kDmgFire[0])))) ||
            ((cocokKelas(nama, "15CEventExplosion", true) ||
              cocokKelas(nama, "12CEventOnFire", true) ||
              cocokKelas(nama, "18CEventKnockOffBike", true) ||
              cocokKelas(nama, "22CEventVehicleCollision", true) ||
              cocokKelas(nama, "25CEventPedCollisionWithPed", true) ||
              cocokKelas(nama, "28CEventPedCollisionWithPlayer", true) ||
              cocokKelas(nama, "18CEventCarCollision", true) ||
              cocokKelas(nama, "14CEventHitByCar", true) ||
              cocokKelas(nama, "13CEventHandler") ||
              cocokKelas(nama, "11CEventGroup") ||
              cocokKelas(nama, "17CEventGlobalGroup")) &&
             adaKata(nama, kDmgEvent, static_cast<int>(sizeof(kDmgEvent) / sizeof(kDmgEvent[0])))) ||
            (adaKata(nama, kDmgTaskCls, static_cast<int>(sizeof(kDmgTaskCls) / sizeof(kDmgTaskCls[0]))) &&
             std::strstr(nama, "D0") == nullptr &&
             std::strstr(nama, "D1") == nullptr &&
             std::strstr(nama, "D2") == nullptr &&
             adaKata(nama, kDmgTaskFn, static_cast<int>(sizeof(kDmgTaskFn) / sizeof(kDmgTaskFn[0])))) ||
            (cocokKelas(nama, "11CPlayerInfo") &&
             adaKata(nama, kDmgPInfo, static_cast<int>(sizeof(kDmgPInfo) / sizeof(kDmgPInfo[0]))));

        if (isDmg)
        {
            ++totalDmg;
            if (dicetakDmg < 280)
            {
                char buf[320];
                std::snprintf(buf, sizeof(buf), "KAMUI_DMG [t=%u] %s", symTipe, nama);
                tulisLogTombol(buf);
                ++dicetakDmg;
            }
        }
    }

    char ringkas[128];
    std::snprintf(ringkas, sizeof(ringkas), "ANIM_SYM SELESAI: total=%u dicetak=%d touch=%d", jmlSym, dicetak, dicetakTouch);
    tulisLogTombol(ringkas);
    char ringkasKamui[160];
    std::snprintf(ringkasKamui, sizeof(ringkasKamui),
                  "KAMUI_SYM SELESAI: col=%d/%d ray=%d/%d dmg=%d/%d vtv=%d/%d",
                  dicetakCol, totalCol, dicetakRay, totalRay, dicetakDmg, totalDmg, dicetakVtv, totalVtv);
    tulisLogTombol(ringkasKamui);
    return 1;
}

static void dumpSimbolAnimGTASA()
{
    dl_iterate_phdr(scanSimbolAnimCallback, nullptr);
}


static void muatSimbolJurus(void* handle)
{
    const char* sPed[]      = { "_Z13FindPlayerPedi" };
    const char* sVeh[]      = { "_Z17FindPlayerVehicleib" };
    const char* sCoors[]    = { "_Z15FindPlayerCoorsi" };
    const char* sHeading[]  = { "_Z17FindPlayerHeadingi" };
    const char* sTp[]       = { "_ZN4CPed8TeleportE7CVectorh", "_ZN7CEntity8TeleportE7CVectorh" };
    const char* sGz2D[]     = { "_ZN6CWorld19FindGroundZForCoordEff" };
    const char* sGz3D[]     = { "_ZN6CWorld21FindGroundZFor3DCoordEfffPbPP7CEntity" };
    const char* sFxMan[]    = { "g_fxMan" };
    const char* sFxCreate[] = {
        "_ZN11FxManager_c14CreateFxSystemEPcP5RwV3dP11RwMatrixTagh",
        "_ZN11FxManager_c14CreateFxSystemEPKcP5RwV3dP11RwMatrixTagh",
        "_ZN11FxManager_c14CreateFxSystemEPcP5RwV3dP8RwMatrixh",
        "_ZN11FxManager_c14CreateFxSystemEPKcP5RwV3dP8RwMatrixh"
    };
    const char* sFxPlay[]   = { "_ZN10FxSystem_c11PlayAndKillEv", "_ZN8FxSystem11PlayAndKillEv" };
    const char* sRange[]    = { "_ZN6CWorld18FindObjectsInRangeERK7CVectorfbPssPP7CEntitybbbbb" };
    const char* sMoveF[]    = { "_ZN9CPhysical14ApplyMoveForceE7CVector" };
    const char* sDmg[]      = {
        "_ZN7CWeapon19GenerateDamageEventEP4CPedP7CEntity11eWeaponTypei14ePedPieceTypesi",
        "_ZN7CWeapon19GenerateDamageEventEP4CPedP7CEntity11eWeaponTypej14ePedPieceTypesi"
    };
    // Probe tambahan untuk Tahap 5 (Shinra) & Tahap 6 (Katon)
    const char* sExp[]      = {
        "_ZN10CExplosion12AddExplosionEP7CEntityS1_14eExplosionType7CVectorjhfh",
        "_ZN10CExplosion12AddExplosionEP7CEntityS1_j7CVectorjhfh"
    };
    const char* sFireMan[]  = { "gFireManager" };
    const char* sFireEnt[]  = { "_ZN12CFireManager9StartFireEP7CEntityS1_fhjh" };
    const char* sFireVec[]  = { "_ZN12CFireManager9StartFireE7CVectorffhjh" };
    const char* sTurnF[]    = { "_ZN9CPhysical14ApplyTurnForceE7CVectorS0_" };

    gFnFindPlayerPed       = reinterpret_cast<FnFindPlayerPed>(cariSimbolPilih(handle, "FindPlayerPed", sPed, 1));
    gFnFindPlayerVehicle   = reinterpret_cast<FnFindPlayerVehicle>(cariSimbolPilih(handle, "FindPlayerVehicle", sVeh, 1));
    gFnFindPlayerCoors     = reinterpret_cast<FnFindPlayerCoors>(cariSimbolPilih(handle, "FindPlayerCoors", sCoors, 1));
    gFnFindPlayerHeading   = reinterpret_cast<FnFindPlayerHeading>(cariSimbolPilih(handle, "FindPlayerHeading", sHeading, 1));
    gFnTeleport            = reinterpret_cast<FnTeleport>(cariSimbolPilih(handle, "Teleport", sTp, 2));
    gFnFindGroundZ2D       = reinterpret_cast<FnFindGroundZ2D>(cariSimbolPilih(handle, "FindGroundZ2D", sGz2D, 1));
    gFnFindGroundZ3D       = reinterpret_cast<FnFindGroundZ3D>(cariSimbolPilih(handle, "FindGroundZ3D", sGz3D, 1));
    gPtrFxMan              = reinterpret_cast<void*>(cariSimbolPilih(handle, "g_fxMan", sFxMan, 1));
    gFnCreateFxSystem      = reinterpret_cast<FnCreateFxSystem>(cariSimbolPilih(handle, "CreateFxSystem", sFxCreate, 4));
    gFnPlayAndKill         = reinterpret_cast<FnPlayAndKill>(cariSimbolPilih(handle, "PlayAndKill", sFxPlay, 2));
    gFnFindObjectsInRange  = reinterpret_cast<FnFindObjectsInRange>(cariSimbolPilih(handle, "FindObjectsInRange", sRange, 1));
    gFnApplyMoveForce      = reinterpret_cast<FnApplyMoveForce>(cariSimbolPilih(handle, "ApplyMoveForce", sMoveF, 1));
    gFnGenerateDamageEvent = reinterpret_cast<FnGenerateDamageEvent>(cariSimbolPilih(handle, "GenerateDamageEvent", sDmg, 2));

        gFnAddExplosion = reinterpret_cast<FnAddExplosion>(cariSimbolPilih(handle, "AddExplosion", sExp, 2));
    const char* sBoundC[] = {
        "_ZNK7CEntity14GetBoundCentreER7CVector",
        "_ZN7CEntity14GetBoundCentreER7CVector"
    };
    gFnGetBoundCentre = reinterpret_cast<FnGetBoundCentre>(cariSimbolPilih(handle, "GetBoundCentre", sBoundC, 2));
    (void)cariSimbolPilih(handle, "gFireManager(probe)", sFireMan, 1);
    gFnApplyTurnForce = reinterpret_cast<FnApplyTurnForce>(cariSimbolPilih(handle, "ApplyTurnForce", sTurnF, 1));
    const char* sSwitchVeh[] = { "_ZN8CCarCtrl26SwitchVehicleToRealPhysicsEP8CVehicle" };
    const char* sMoveList[]  = { "_ZN9CPhysical15AddToMovingListEv" };
    gFnSwitchVehPhysics = reinterpret_cast<FnSwitchVehPhysics>(cariSimbolPilih(handle, "SwitchVehPhysics", sSwitchVeh, 1));
    gFnAddToMovingList  = reinterpret_cast<FnAddToMovingList>(cariSimbolPilih(handle, "AddToMovingList", sMoveList, 1));
    const char* sZtvTrain[] = { "_ZTV6CTrain" };
    gZtvTrain = cariSimbolPilih(handle, "ZTV_CTrain", sZtvTrain, 1);
        // Probe kontrol FX cepat-hilang, teleport, & tipe kendaraan
        const char* sFxPlayOnly[] = { "_ZN10FxSystem_c4PlayEv" };

    const char* sFxStop[]    = { "_ZN10FxSystem_c4StopEv" };
    const char* sFxKill[]    = { "_ZN10FxSystem_c4KillEv" };
    const char* sFxRate[]    = { "_ZN10FxSystem_c11SetRateMultEf" };
    const char* sFxDestroy[] = { "_ZN11FxManager_c15DestroyFxSystemEP10FxSystem_c" };

        gFnFxPlay    = reinterpret_cast<FnFxVoid>(cariSimbolPilih(handle, "FxPlay", sFxPlayOnly, 1));
    gFnFxStop    = reinterpret_cast<FnFxVoid>(cariSimbolPilih(handle, "FxStop", sFxStop, 1));
    gFnFxKill    = reinterpret_cast<FnFxVoid>(cariSimbolPilih(handle, "FxKill", sFxKill, 1));
    gFnFxRate    = reinterpret_cast<FnFxRate>(cariSimbolPilih(handle, "FxRate", sFxRate, 1));
    gFnFxDestroy = reinterpret_cast<FnFxDestroy>(cariSimbolPilih(handle, "FxDestroy", sFxDestroy, 1));

    const char* sTpEnt[] = { "_ZN7CEntity8TeleportE7CVectorh" };
    gFnTeleportEntity = reinterpret_cast<FnTeleport>(cariSimbolPilih(handle, "TpEntity", sTpEnt, 1));

    const char* sZtvBoat[]  = { "_ZTV5CBoat" };
    const char* sZtvPlane[] = { "_ZTV6CPlane" };
    const char* sZtvHeli[]  = { "_ZTV5CHeli" };
    const char* sZtvBike[]  = { "_ZTV5CBike" };
    const char* sZtvBmx[]   = { "_ZTV4CBmx" };
    gZtvBoat  = cariSimbolPilih(handle, "ZTV_CBoat", sZtvBoat, 1);
    gZtvPlane = cariSimbolPilih(handle, "ZTV_CPlane", sZtvPlane, 1);
    gZtvHeli  = cariSimbolPilih(handle, "ZTV_CHeli", sZtvHeli, 1);
    gZtvBike  = cariSimbolPilih(handle, "ZTV_CBike", sZtvBike, 1);
    gZtvBmx   = cariSimbolPilih(handle, "ZTV_CBmx", sZtvBmx, 1);
    const char* sZtvAuto[] = { "_ZTV11CAutomobile" };
    const char* sZtvVeh[]  = { "_ZTV8CVehicle" };
    gZtvAutomobile = cariSimbolPilih(handle, "ZTV_CAutomobile", sZtvAuto, 1);
    gZtvVehicle    = cariSimbolPilih(handle, "ZTV_CVehicle", sZtvVeh, 1);
        const char* sZtvPed[]       = { "_ZTV4CPed" };
    const char* sZtvPlayerPed[] = { "_ZTV10CPlayerPed" };
    const char* sZtvObj[]       = { "_ZTV7CObject" };
    gZtvPed       = cariSimbolPilih(handle, "ZTV_CPed", sZtvPed, 1);
    gZtvPlayerPed = cariSimbolPilih(handle, "ZTV_CPlayerPed", sZtvPlayerPed, 1);
    gZtvObject    = cariSimbolPilih(handle, "ZTV_CObject", sZtvObj, 1);
    const char* sGetColModel[] = { "_ZN7CEntity11GetColModelEv" };
    const char* sZtvMonster[]  = { "_ZTV13CMonsterTruck" };
    const char* sZtvTrailer[]  = { "_ZTV8CTrailer" };
    const char* sZtvQuad[]     = { "_ZTV9CQuadBike" };
    gFnGetColModel = reinterpret_cast<FnGetColModel>(cariSimbolPilih(handle, "GetColModel", sGetColModel, 1));
    gZtvMonster    = cariSimbolPilih(handle, "ZTV_CMonsterTruck", sZtvMonster, 1);
    gZtvTrailer    = cariSimbolPilih(handle, "ZTV_CTrailer", sZtvTrailer, 1);
    gZtvQuad       = cariSimbolPilih(handle, "ZTV_CQuadBike", sZtvQuad, 1);
    
    dumpSimbolAnimGTASA();

    const char* sAnimGetBlk[]    = { "_ZN12CAnimManager17GetAnimationBlockEPKc" };
    const char* sAnimGetBlkIdx[] = { "_ZN12CAnimManager22GetAnimationBlockIndexEPKc" };
    const char* sAnimGetFrom[]   = { "_ZN12CAnimManager12GetAnimationEPKcPK10CAnimBlock" };
    const char* sAnimUncomp[]    = { "_ZN12CAnimManager19UncompressAnimationEP19CAnimBlendHierarchy" };
    const char* sAnimBlendH[]    = { "_ZN12CAnimManager14BlendAnimationEP7RpClumpP19CAnimBlendHierarchyif" };
    const char* sAnimBlendId[]   = { "_ZN12CAnimManager14BlendAnimationEP7RpClump12AssocGroupId11AnimationIdf" };
    const char* sAnimClumpInit[] = { "_Z29RpAnimBlendClumpIsInitializedP7RpClump" };
    const char* sAnimGetAssoc[]  = { "_Z30RpAnimBlendClumpGetAssociationP7RpClumpPKc" };
    const char* sAnimAddRef[]    = { "_ZN12CAnimManager15AddAnimBlockRefEi" };

    gFnGetAnimBlock        = reinterpret_cast<FnGetAnimBlock>(cariSimbolPilih(handle, "AnimGetBlock", sAnimGetBlk, 1));
    gFnGetAnimBlockIdx     = reinterpret_cast<FnGetAnimBlockIdx>(cariSimbolPilih(handle, "AnimGetBlockIdx", sAnimGetBlkIdx, 1));
    gFnGetAnimFromBlock    = reinterpret_cast<FnGetAnimFromBlock>(cariSimbolPilih(handle, "AnimGetFromBlk", sAnimGetFrom, 1));
    gFnUncompressAnim      = reinterpret_cast<FnUncompressAnim>(cariSimbolPilih(handle, "AnimUncompress", sAnimUncomp, 1));
    gFnBlendAnimHier       = reinterpret_cast<FnBlendAnimHier>(cariSimbolPilih(handle, "AnimBlendHier", sAnimBlendH, 1));
    gFnBlendAnimId         = reinterpret_cast<FnBlendAnimId>(cariSimbolPilih(handle, "AnimBlendId", sAnimBlendId, 1));
    gFnRpAnimClumpIsInit   = reinterpret_cast<FnRpAnimClumpIsInit>(cariSimbolPilih(handle, "AnimClumpInit", sAnimClumpInit, 1));
    gFnRpAnimClumpGetAssoc = reinterpret_cast<FnRpAnimClumpGetAssoc>(cariSimbolPilih(handle, "AnimGetAssoc", sAnimGetAssoc, 1));
    gFnAddAnimBlockRef     = reinterpret_cast<FnAddAnimBlockRef>(cariSimbolPilih(handle, "AnimAddBlockRef", sAnimAddRef, 1));

                
    
    const char* sAnimRemove[]   = { "_Z34RpAnimBlendClumpRemoveAssociationsP7RpClumpj" };
    const char* sAnimSetDelta[] = { "_Z30RpAnimBlendClumpSetBlendDeltasP7RpClumpjf" };
    const char* sTouchDown[]    = { "_ZN15CTouchInterface11IsTouchDownEi" };
    const char* sTouchPos[]     = { "_ZN15CTouchInterface16GetTouchPositionEi" };
    const char* sOSPtrNum[]     = { "_Z19OS_PointerGetNumberv" };

    gFnRpAnimRemoveAssoc    = reinterpret_cast<FnRpAnimRemoveAssoc>(cariSimbolPilih(handle, "AnimRemoveAssoc", sAnimRemove, 1));
    gFnRpAnimSetBlendDeltas = reinterpret_cast<FnRpAnimSetBlendDeltas>(cariSimbolPilih(handle, "AnimSetDelta", sAnimSetDelta, 1));
    gFnTouchIsDown          = reinterpret_cast<FnTouchIsDown>(cariSimbolPilih(handle, "TouchIsDown", sTouchDown, 1));
    gFnTouchGetPos          = reinterpret_cast<FnTouchGetPos>(cariSimbolPilih(handle, "TouchGetPos", sTouchPos, 1));
    gFnOSPointerNum         = reinterpret_cast<FnOSPointerNum>(cariSimbolPilih(handle, "OSPointerNum", sOSPtrNum, 1));
    
    
}

static bool munculkanAsapShunshin(const CVector& pos)
{
    if (gPtrFxMan == nullptr || gFnCreateFxSystem == nullptr || gFnPlayAndKill == nullptr)
        return false;
    CVector p = pos;
    void* fx = gFnCreateFxSystem(gPtrFxMan, "riot_smoke", &p, nullptr, 1);
    if (fx == nullptr)
        fx = gFnCreateFxSystem(gPtrFxMan, "prt_smokeII_3_expand", &p, nullptr, 1);
    if (fx != nullptr)
    {
        gFnPlayAndKill(fx);
        return true;
    }
    return false;
}
static bool apakahKereta(void* ent);
static float hitungZTanah(float x, float y, float zRef);

static bool apakahVtable(void* ent, std::uintptr_t ztvBase)
{
    if (ent == nullptr || ztvBase == 0) return false;
    std::uintptr_t vptr = *reinterpret_cast<std::uintptr_t*>(ent);
    return (vptr > ztvBase && vptr <= ztvBase + 0x40);
}
static bool bacaMemAman(std::uintptr_t addr, void* outBuf, std::size_t len)
{
    if (addr == 0 || outBuf == nullptr || len == 0) return false;
    int pfd[2] = { -1, -1 };
    if (pipe(pfd) != 0) return false;
    ssize_t w = write(pfd[1], reinterpret_cast<const void*>(addr), len);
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

// =======================================================
// 5C. KAMUI OBITO v4 (ON-FOOT + ALL VEHICLES + TRAILER)
// =======================================================
static constexpr float  kKamuiPedCenterOffset    = 1.0f;
static constexpr float  kKamuiRayUp              = 1.05f;  // tangkap tanjakan/tangga, aman di bawah plafon
static constexpr float  kKamuiStepUpMax          = 1.40f;  // izinkan naik gundukan/tanjakan, tetap tolak atap
static constexpr float  kKamuiSinkTolerance      = 0.16f;  // cegah micro-bounce (jalan kaki)
static constexpr float  kKamuiHardDropSnap       = 2.50f;  // hanya teleport darurat bila jatuh ekstrem
static constexpr float  kKamuiVoidMinZ           = -85.0f; // batas keras void bawah map GTA:SA
static constexpr float  kKamuiDropVoidMax        = 12.0f;  // tolak drop tajam ke void/plane bawah
static constexpr float  kKamuiFloorNormalMinZ    = 0.72f;  // ~cos(44°): pangkal pohon/dinding miring tembus
static constexpr float  kKamuiPointMaxRelZ       = -0.45f; // hanya betis/kaki ke bawah yang dianggap lantai
static constexpr bool   kKamuiSkipProcShift      = true;
static constexpr double kKamuiEmergencyTpCd      = 0.25;   // jeda minimal antar teleport darurat (anti-stuck)

// Konstanta khusus kendaraan (darat, laut, udara, rel, trailer)
static constexpr float  kKamuiVehRayUp           = 1.05f;  // tetap di bawah atap terowongan
static constexpr float  kKamuiVehStepUpMax       = 2.20f;  // ramah tanjakan/ramp curam saat ngebut
static constexpr float  kKamuiVehSinkTolerance   = 0.28f;  // beri ruang ayunan suspensi roda normal
static constexpr float  kKamuiVehHardDropSnap    = 3.50f;  // ambang teleport darurat kendaraan
static constexpr float  kKamuiVehFloorBand       = 0.36f;  // toleransi titik aspal di atas dasar bodi/roda
static constexpr int    kKamuiPedGraceFrames     = 10;
static constexpr int    kKamuiVehGraceBase       = 45;     // grace awal saat KMU OFF di kendaraan
static constexpr int    kKamuiVehGraceHoldMin    = 15;     // tahan grace minimal bila masih overlap objek
static constexpr int    kKamuiVehGraceQuietDone  = 18;     // selesai lebih cepat bila sudah bersih di jalan
static constexpr int    kKamuiVehGraceMaxFrames  = 180;    // batas aman agar tidak nyangkut ghost selamanya
static constexpr int    kKamuiExitVehGraceFrames = 45;     // perlindungan mobil saat CJ turun di dekat tembok
static constexpr double kKamuiTrlScanInterval    = 0.25;

enum KamuiVehKind : int
{
    KVK_NONE    = 0,
    KVK_AUTO    = 1,
    KVK_BIKE    = 2,
    KVK_BMX     = 3,
    KVK_MONSTER = 4,
    KVK_TRAILER = 5,
    KVK_QUAD    = 6,
    KVK_BOAT    = 7,
    KVK_HELI    = 8,
    KVK_PLANE   = 9,
    KVK_TRAIN   = 10
};

static const char* namaJenisKendaraanKamui(int kind);
static double gKamuiLastEmergencyTp    = -100.0;
static double gKamuiLastVehEmergencyTp = -100.0;
static double gKamuiLastTrlEmergencyTp = -100.0;
static double gKamuiLastDiagLog        = -100.0;
static double gKamuiLastVehDiagLog     = -100.0;
static double gKamuiLastGraceLog       = -100.0;
static double gKamuiLastTrlScan        = -100.0;

// State atomik lock-free (C++11 safe, tanpa std::atomic<CVector>)
static std::atomic<void*> gKamuiPlayerPtr(nullptr);
static std::atomic<void*> gKamuiVehiclePtr(nullptr);
static std::atomic<void*> gKamuiTrailerPtr(nullptr);
static std::atomic<void*> gKamuiExitVehPtr(nullptr);
static std::atomic<void*> gKamuiExitTrlPtr(nullptr);

static std::atomic<bool>  gKamuiInVehicle(false);
static std::atomic<bool>  gKamuiHoldGround(false);
static std::atomic<bool>  gKamuiTrlHoldGround(false);
static std::atomic<bool>  gKamuiExitVehHoldGround(false);
static std::atomic<bool>  gKamuiExitTrlHoldGround(false);

static std::atomic<int>   gKamuiVehKind(KVK_NONE);
static std::atomic<int>   gKamuiTrlKind(KVK_NONE);
static std::atomic<int>   gKamuiExitVehKind(KVK_NONE);
static std::atomic<int>   gKamuiExitTrlKind(KVK_NONE);

static std::atomic<float> gKamuiVehBottomOff(1.00f);
static std::atomic<float> gKamuiTrlBottomOff(1.30f);
static std::atomic<float> gKamuiExitVehBottomOff(1.00f);
static std::atomic<float> gKamuiExitTrlBottomOff(1.30f);

static std::atomic<float> gKamuiVehPosX(0.0f), gKamuiVehPosY(0.0f), gKamuiVehPosZ(0.0f);
static std::atomic<float> gKamuiTrlPosX(0.0f), gKamuiTrlPosY(0.0f), gKamuiTrlPosZ(0.0f);
static std::atomic<float> gKamuiExitVehPosX(0.0f), gKamuiExitVehPosY(0.0f), gKamuiExitVehPosZ(0.0f);
static std::atomic<float> gKamuiExitTrlPosX(0.0f), gKamuiExitTrlPosY(0.0f), gKamuiExitTrlPosZ(0.0f);

static std::atomic<int>   gKamuiTransitionGrace(0);
static std::atomic<int>   gKamuiExitVehGrace(0);
static std::atomic<int>   gKamuiFrameCounter(0);
static std::atomic<int>   gKamuiLastOverlapFrame(-100);
static std::atomic<int>   gKamuiV3HitLogCount(0);

// State khusus main game thread
static int   gKamuiVehGraceElapsed      = 0;
static int   gKamuiVehQuietFrames       = 0;
static bool  gKamuiAdaGroundZ           = false;
static float gKamuiLastGroundZ          = 0.0f;
static bool  gKamuiVehCalibFromGround   = false;
static bool  gKamuiTrlAdaGroundZ        = false;
static float gKamuiTrlLastGroundZ       = 0.0f;
static bool  gKamuiTrlCalibFromGround   = false;
static bool  gKamuiExitVehAdaGroundZ    = false;
static float gKamuiExitVehLastGroundZ   = 0.0f;
static bool  gKamuiExitTrlAdaGroundZ    = false;
static float gKamuiExitTrlLastGroundZ   = 0.0f;
static bool  gKamuiExitVehCalibFromGround = true;
static bool  gKamuiExitTrlCalibFromGround = true;
static int   gKamuiOffTrailerCache      = -1;
static int   gKamuiOffTractorCache      = -1;

// CColPoint tanpa pointer: ukuran identik 0x2C (44 byte) pada ARM64
struct CColPoint
{
    CVector      m_vecPoint;        // 0x00
    float        m_fPad0;           // 0x0C
    CVector      m_vecNormal;       // 0x10
    float        m_fPad1;           // 0x1C
    std::uint8_t m_nSurfaceTypeA;   // 0x20
    std::uint8_t m_nPieceTypeA;     // 0x21
    std::uint8_t m_nLightingA;      // 0x22
    std::uint8_t m_nSurfaceTypeB;   // 0x23
    std::uint8_t m_nPieceTypeB;     // 0x24
    std::uint8_t m_nLightingB;      // 0x25
    std::uint8_t m_nPad2[2];        // 0x26
    float        m_fDepth;          // 0x28
};
static_assert(sizeof(CColPoint) == 0x2C, "Ukuran CColPoint harus 0x2C byte");

struct KamuiColBox
{
    CVector m_vecMin;
    CVector m_vecMax;
};
static_assert(sizeof(KamuiColBox) == 0x18, "Ukuran KamuiColBox harus 0x18 byte");

using FnCanPhysicalBeDamaged      = bool (*)(void*, int, std::uint8_t*);
using FnProcessCollisionSector    = bool (*)(void*, int, int);
using FnProcessShiftSector        = bool (*)(void*, int, int);
using FnApplyCollisionEnt         = bool (*)(void*, void*, void*, float*);
using FnApplyCollisionPhys        = bool (*)(void*, void*, void*, float*, float*);
using FnApplyCollisionAlt         = bool (*)(void*, void*, void*, float*, CVector*, CVector*);
using FnApplyGravity              = void (*)(void*);
using FnPositionPedOutOfCollision = bool (*)(void*);
using FnEntityProcessCollision    = int  (*)(void*, void*, CColPoint*);
// Kamui v3: Anti-Hit-Reaction & Efek Tembakan Tembus
using FnDoBulletImpact            = void (*)(void*, void*, void*, CVector*, CVector*, CColPoint*, int);
using FnTaskSimpleProcessPed      = bool (*)(void*, void*);
using FnFightHitPed               = bool (*)(void*, void*, void*, void*, void*, short);
using FnBeHitWhileBlocking        = bool (*)(void*, void*, void*, int, int);

// Kamui v4 Kendaraan: Anti-Damage, Anti-KnockOff, Anti-KillPed, Anti-Blade, Anti-PunchCar
using FnCanVehicleBeDamaged       = bool (*)(void*, void*, int, std::uint8_t*);
using FnVehicleInflictDamage      = void (*)(void*, void*, int, float, CVector);
using FnVehicleDamage             = void (*)(void*, float, std::uint16_t, void*, CVector*, CVector*, int);
using FnDamageKnockOffRider       = bool (*)(void*, float, std::uint16_t, void*, CVector*, CVector*);
using FnKillPedWithCar            = void (*)(void*, void*, float, bool);
using FnFightHitCar               = bool (*)(void*, void*, void*, void*, void*, short, std::uint8_t);
using FnDoBladeCollision          = void (*)(void*, CVector, void*, short, float, float);

static FnGenerateDamageEvent       Orig_GenerateDamageEvent       = nullptr;
static FnCanPhysicalBeDamaged      Orig_CanPhysicalBeDamaged      = nullptr;
static FnProcessCollisionSector    Orig_ProcessCollisionSector    = nullptr;
static FnProcessShiftSector        Orig_ProcessShiftSector        = nullptr;
static FnApplyCollisionEnt         Orig_ApplyCollisionEnt         = nullptr;
static FnApplyCollisionPhys        Orig_ApplyCollisionPhys        = nullptr;
static FnApplyCollisionAlt         Orig_ApplyCollisionAlt         = nullptr;
static FnApplyGravity              Orig_ApplyGravity              = nullptr;
static FnPositionPedOutOfCollision Orig_PositionPedOutOfCollision = nullptr;
static FnEntityProcessCollision    Orig_PedProcessEntCol          = nullptr;
static FnEntityProcessCollision    Orig_PhysProcessEntCol         = nullptr;
static FnEntityProcessCollision    Orig_AutoProcessEntCol         = nullptr;
static FnEntityProcessCollision    Orig_BikeProcessEntCol         = nullptr;
static FnEntityProcessCollision    Orig_MonsterProcessEntCol      = nullptr;
static FnEntityProcessCollision    Orig_TrailerProcessEntCol      = nullptr;
static FnEntityProcessCollision    Orig_VehProcessEntCol          = nullptr;
static FnEntityProcessCollision    Orig_BoatProcessEntCol         = nullptr;
static FnEntityProcessCollision    Orig_HeliProcessEntCol         = nullptr;
static FnEntityProcessCollision    Orig_PlaneProcessEntCol        = nullptr;
static FnEntityProcessCollision    Orig_BmxProcessEntCol          = nullptr;
static FnEntityProcessCollision    Orig_QuadProcessEntCol         = nullptr;
static FnEntityProcessCollision    Orig_TrainProcessEntCol        = nullptr;
static FnDoBulletImpact            Orig_DoBulletImpact            = nullptr;
static FnTaskSimpleProcessPed      Orig_TaskBeHit_ProcessPed      = nullptr;
static FnTaskSimpleProcessPed      Orig_TaskBeHitMoving_ProcessPed = nullptr;
static FnFightHitPed               Orig_FightHitPed               = nullptr;
static FnBeHitWhileBlocking        Orig_BeHitWhileBlocking        = nullptr;

static FnCanVehicleBeDamaged       Orig_CanVehicleBeDamaged       = nullptr;
static FnVehicleInflictDamage      Orig_VehicleInflictDamage      = nullptr;
static FnVehicleDamage             Orig_AutoVehicleDamage         = nullptr;
static FnVehicleDamage             Orig_BikeVehicleDamage         = nullptr;
static FnVehicleDamage             Orig_VehVehicleDamage          = nullptr;
static FnDamageKnockOffRider       Orig_DamageKnockOffRider       = nullptr;
static FnKillPedWithCar            Orig_KillPedWithCar            = nullptr;
static FnFightHitCar               Orig_FightHitCar               = nullptr;
static FnDoBladeCollision          Orig_DoBladeCollision          = nullptr;

using FnApplyFrictionEnt     = bool (*)(void*, float, void*);
using FnApplyFrictionPhys    = bool (*)(void*, void*, float, void*);
using FnApplySoftColEnt      = bool (*)(void*, void*, void*, float*);
using FnApplySoftColPhys     = bool (*)(void*, void*, void*, float*, float*);
using FnProcessShift         = bool (*)(void*);
using FnPosPedOutOfColVeh    = bool (*)(void*, int, void*, bool);

static FnApplyFrictionEnt     Orig_ApplyFrictionEnt     = nullptr;
static FnApplyFrictionPhys    Orig_ApplyFrictionPhys    = nullptr;
static FnApplySoftColEnt      Orig_ApplySoftColEnt      = nullptr;
static FnApplySoftColPhys     Orig_ApplySoftColPhys     = nullptr;
static FnProcessShift         Orig_ProcessShift         = nullptr;
static FnPosPedOutOfColVeh    Orig_PosPedOutOfColVeh    = nullptr;
static FnTaskSimpleProcessPed Orig_TaskFall_ProcessPed  = nullptr;

// === KAMUI v5: State Tambahan (Air-Phasing, Counter Per-Label, Hook Baru) ===
static constexpr float  kKamuiAirMoveSpeedMin    = 2.20f; // m/detik (dari delta posisi live, tanpa offset memori)
static constexpr float  kKamuiAirGroundClearMin  = 1.25f; // di atas groundZ saat takeoff/terbang
static constexpr double kKamuiAirHoldAfterMove   = 1.10;  // tahan mode air-phasing sesaat setelah melambat

static std::atomic<bool>   gKamuiAirPhasingOn(false);
static std::atomic<bool>   gKamuiExitAirPhasingOn(false);
static double              gKamuiVehLastMoveTime   = -100.0;
static double              gKamuiLastAirDiagLog    = -100.0;
static double              gKamuiLastHitSummaryLog = -100.0;
static bool                gKamuiPrevVehPosValid   = false;
static CVector             gKamuiPrevVehPos        = { 0.0f, 0.0f, 0.0f };
static double              gKamuiPrevVehPosTime    = -100.0;
static float               gKamuiVehEstSpeed       = 0.0f;

// Signature tambahan V5 (terkonfirmasi ada di JutsuPack_tombol_log_4.txt)
using FnReduceVehicleDamage        = void (*)(void*, float*);
using FnProcCtrlColCheck           = void (*)(void*, bool);
using FnUpdateMovingCollision      = void (*)(void*, float);
using FnAddMovingCollisionSpeed    = void (*)(void*, CVector*);
using FnAddExplosion               = bool (*)(void*, void*, int, CVector, std::uint32_t, std::uint8_t, float, std::uint8_t);

static FnVehicleDamage             Orig_PlaneVehicleDamage       = nullptr;
static FnReduceVehicleDamage       Orig_ReduceVehicleDamage      = nullptr;
static FnProcCtrlColCheck          Orig_AutoProcCtrlColCheck     = nullptr;
static FnProcCtrlColCheck          Orig_VehProcCtrlColCheck      = nullptr;
static FnProcCtrlColCheck          Orig_BikeProcCtrlColCheck     = nullptr;
static FnUpdateMovingCollision     Orig_AutoUpdateMovingCol      = nullptr;
static FnAddMovingCollisionSpeed   Orig_VehAddMovingColSpeed     = nullptr;
static FnAddMovingCollisionSpeed   Orig_AutoAddMovingColSpeed    = nullptr;
static FnAddExplosion              Orig_AddExplosion             = nullptr;

// Counter per-label agar spam AutoVehDmg / DoBladeCol tidak menelan log Plane/Boat/Auto
enum KamuiV5HitIdx : int
{
    KV5_AUTO_DMG = 0,
    KV5_BIKE_DMG,
    KV5_VEH_DMG,
    KV5_PLANE_DMG,
    KV5_REDUCE_DMG,
    KV5_BLADE_COL,
    KV5_CTRL_COL_CHK,
    KV5_UPD_MOV_COL,
    KV5_ADD_MOV_SPD,
    KV5_ADD_EXPL,
    KV5_AIR_COL_SKIP,
    KV5_OTHER,
    KV5_HIT_COUNT
};
static std::atomic<int> gKamuiV5HitTotal[KV5_HIT_COUNT] = {};
static std::atomic<int> gKamuiV5HitFirst[KV5_HIT_COUNT] = {};

static inline std::uintptr_t stripTbiPtr(std::uintptr_t p)
{
    return p & 0x00FFFFFFFFFFFFFFULL;
}

static inline void* ambilCJAktifKamui()
{
    if (gFnFindPlayerPed != nullptr) return gFnFindPlayerPed(0);
    return gKamuiPlayerPtr.load();
}

static inline bool apakahKamuiPhasingAktif()
{
    return gKamuiActive.load() || (gKamuiTransitionGrace.load() > 0);
}

static inline bool apakahKamuiAdaAktivitasHook()
{
    return gKamuiActive.load() ||
           (gKamuiTransitionGrace.load() > 0) ||
           (gKamuiExitVehGrace.load() > 0);
}

static inline bool apakahTargetCJ(void* ent)
{
    return ent != nullptr && apakahKamuiPhasingAktif() && ent == ambilCJAktifKamui();
}

static inline bool apakahTargetVehAktif(void* ent)
{
    if (ent == nullptr) return false;
    if (apakahKamuiPhasingAktif())
    {
        if (ent == gKamuiVehiclePtr.load() || ent == gKamuiTrailerPtr.load())
            return true;
    }
    if (gKamuiExitVehGrace.load() > 0)
    {
        if (ent == gKamuiExitVehPtr.load() || ent == gKamuiExitTrlPtr.load())
            return true;
    }
    return false;
}

static inline bool apakahTargetKamui(void* ent)
{
    return apakahTargetCJ(ent) || apakahTargetVehAktif(ent);
}

static inline bool ambilInfoVehTarget(void* ent, CVector* outPos, float* outBottomOff, bool* outIsActiveGraceTracked)
{
    if (ent == nullptr) return false;
    if (apakahKamuiPhasingAktif())
    {
        if (ent == gKamuiVehiclePtr.load())
        {
            if (outPos != nullptr) *outPos = { gKamuiVehPosX.load(), gKamuiVehPosY.load(), gKamuiVehPosZ.load() };
            if (outBottomOff != nullptr) *outBottomOff = gKamuiVehBottomOff.load();
            if (outIsActiveGraceTracked != nullptr) *outIsActiveGraceTracked = true;
            return true;
        }
        if (ent == gKamuiTrailerPtr.load())
        {
            if (outPos != nullptr) *outPos = { gKamuiTrlPosX.load(), gKamuiTrlPosY.load(), gKamuiTrlPosZ.load() };
            if (outBottomOff != nullptr) *outBottomOff = gKamuiTrlBottomOff.load();
            if (outIsActiveGraceTracked != nullptr) *outIsActiveGraceTracked = true;
            return true;
        }
    }
    if (gKamuiExitVehGrace.load() > 0)
    {
        if (ent == gKamuiExitVehPtr.load())
        {
            if (outPos != nullptr) *outPos = { gKamuiExitVehPosX.load(), gKamuiExitVehPosY.load(), gKamuiExitVehPosZ.load() };
            if (outBottomOff != nullptr) *outBottomOff = gKamuiExitVehBottomOff.load();
            if (outIsActiveGraceTracked != nullptr) *outIsActiveGraceTracked = false;
            return true;
        }
        if (ent == gKamuiExitTrlPtr.load())
        {
            if (outPos != nullptr) *outPos = { gKamuiExitTrlPosX.load(), gKamuiExitTrlPosY.load(), gKamuiExitTrlPosZ.load() };
            if (outBottomOff != nullptr) *outBottomOff = gKamuiExitTrlBottomOff.load();
            if (outIsActiveGraceTracked != nullptr) *outIsActiveGraceTracked = false;
            return true;
        }
    }
    return false;
}

static inline void catatOverlapVehGrace(void* targetVeh)
{
    if (gKamuiTransitionGrace.load() > 0 && targetVeh != nullptr &&
        (targetVeh == gKamuiVehiclePtr.load() || targetVeh == gKamuiTrailerPtr.load()))
    {
        gKamuiLastOverlapFrame.store(gKamuiFrameCounter.load());
    }
}

static int mapLabelKamuiV5(const char* label)
{
    if (label == nullptr) return KV5_OTHER;
    if (std::strcmp(label, "AutoVehDmg") == 0)    return KV5_AUTO_DMG;
    if (std::strcmp(label, "BikeVehDmg") == 0)    return KV5_BIKE_DMG;
    if (std::strcmp(label, "VehBaseDmg") == 0)    return KV5_VEH_DMG;
    if (std::strcmp(label, "PlaneVehDmg") == 0)   return KV5_PLANE_DMG;
    if (std::strcmp(label, "ReduceVehDmg") == 0)  return KV5_REDUCE_DMG;
    if (std::strcmp(label, "DoBladeCol") == 0)    return KV5_BLADE_COL;
    if (std::strcmp(label, "CtrlColCheck") == 0)  return KV5_CTRL_COL_CHK;
    if (std::strcmp(label, "UpdMovCol") == 0)     return KV5_UPD_MOV_COL;
    if (std::strcmp(label, "AddMovColSpd") == 0)  return KV5_ADD_MOV_SPD;
    if (std::strcmp(label, "AddExplosion") == 0)  return KV5_ADD_EXPL;
    if (std::strcmp(label, "AirColSkip") == 0)    return KV5_AIR_COL_SKIP;
    return KV5_OTHER;
}

static const char* namaJenisKendaraanKamui(int kind);

static void catatKamuiV3Hit(const char* label)
{
    int idx = mapLabelKamuiV5(label);
    int prev = gKamuiV5HitTotal[idx].fetch_add(1);
    // Log 3 kejadian pertama tiap kategori agar Plane/Boat/AddExplosion tidak tertutup spam Heli
    if (prev < 3)
    {
        char buf[120];
        std::snprintf(buf, sizeof(buf), "KAMUI_V5_HIT [%s] #%d (kind=%s)",
                      label != nullptr ? label : "?", prev + 1,
                      namaJenisKendaraanKamui(gKamuiVehKind.load()));
        tulisLogTombol(buf);
    }
}

static void cetakRingkasanKamuiV5(double sekarang, bool paksa = false)
{
    if (!paksa && (sekarang - gKamuiLastHitSummaryLog < 2.0)) return;
    int totalAll = 0;
    for (int i = 0; i < KV5_HIT_COUNT; ++i) totalAll += gKamuiV5HitTotal[i].load();
    if (totalAll == 0) return;

    gKamuiLastHitSummaryLog = sekarang;
    char buf[240];
    std::snprintf(buf, sizeof(buf),
        "KAMUI_V5_SUM [kind=%s] aDmg=%d pDmg=%d bDmg=%d vDmg=%d rDmg=%d blade=%d chk=%d upd=%d mov=%d expl=%d airSkip=%d",
        namaJenisKendaraanKamui(gKamuiVehKind.load()),
        gKamuiV5HitTotal[KV5_AUTO_DMG].load(),
        gKamuiV5HitTotal[KV5_PLANE_DMG].load(),
        gKamuiV5HitTotal[KV5_BIKE_DMG].load(),
        gKamuiV5HitTotal[KV5_VEH_DMG].load(),
        gKamuiV5HitTotal[KV5_REDUCE_DMG].load(),
        gKamuiV5HitTotal[KV5_BLADE_COL].load(),
        gKamuiV5HitTotal[KV5_CTRL_COL_CHK].load(),
        gKamuiV5HitTotal[KV5_UPD_MOV_COL].load(),
        gKamuiV5HitTotal[KV5_ADD_MOV_SPD].load(),
        gKamuiV5HitTotal[KV5_ADD_EXPL].load(),
        gKamuiV5HitTotal[KV5_AIR_COL_SKIP].load());
    tulisLogTombol(buf);
}

static void resetRingkasanKamuiV5()
{
    for (int i = 0; i < KV5_HIT_COUNT; ++i)
    {
        gKamuiV5HitTotal[i].store(0);
        gKamuiV5HitFirst[i].store(0);
    }
    gKamuiPrevVehPosValid = false;
    gKamuiVehEstSpeed     = 0.0f;
    gKamuiVehLastMoveTime = -100.0;
    gKamuiAirPhasingOn.store(false);
}

static inline bool apakahAirVehAktifKamui(void* ent)
{
    if (ent == nullptr) return false;
    if (apakahKamuiPhasingAktif() && ent == gKamuiVehiclePtr.load())
    {
        int k = gKamuiVehKind.load();
        return (k == KVK_HELI || k == KVK_PLANE) && gKamuiAirPhasingOn.load();
    }
    if (gKamuiExitVehGrace.load() > 0 && ent == gKamuiExitVehPtr.load())
    {
        int k = gKamuiExitVehKind.load();
        return (k == KVK_HELI || k == KVK_PLANE) && gKamuiExitAirPhasingOn.load();
    }
    return false;
}

static inline bool apakahVtableCepat(void* ent, std::uintptr_t ztvBase)
{
    if (ent == nullptr || ztvBase == 0) return false;
    std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ent);
    if ((addr & 7u) != 0 || stripTbiPtr(addr) <= 0x10000ULL) return false;
    std::uintptr_t vptr = *reinterpret_cast<const std::uintptr_t*>(ent);
    return (vptr > ztvBase && vptr <= ztvBase + 0x40);
}

static bool apakahVtableAman(void* ent, std::uintptr_t ztvBase)
{
    if (ent == nullptr || ztvBase == 0) return false;
    std::uintptr_t vptr = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(ent), &vptr, sizeof(vptr))) return false;
    return (vptr > ztvBase && vptr <= ztvBase + 0x40);
}

static bool apakahKendaraanKamui(void* ent)
{
    if (ent == nullptr) return false;
    return apakahVtableCepat(ent, gZtvAutomobile) ||
           apakahVtableCepat(ent, gZtvVehicle) ||
           apakahVtableCepat(ent, gZtvMonster) ||
           apakahVtableCepat(ent, gZtvTrailer) ||
           apakahVtableCepat(ent, gZtvQuad) ||
           apakahVtableCepat(ent, gZtvBike) ||
           apakahVtableCepat(ent, gZtvBmx) ||
           apakahVtableCepat(ent, gZtvBoat) ||
           apakahVtableCepat(ent, gZtvHeli) ||
           apakahVtableCepat(ent, gZtvPlane) ||
           apakahVtableCepat(ent, gZtvTrain);
}

static bool apakahKendaraanKamuiAman(void* ent)
{
    if (ent == nullptr) return false;
    std::uintptr_t vptr = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(ent), &vptr, sizeof(vptr))) return false;
    auto cek = [vptr](std::uintptr_t ztvBase) -> bool {
        return (ztvBase != 0 && vptr > ztvBase && vptr <= ztvBase + 0x40);
    };
    return cek(gZtvAutomobile) || cek(gZtvVehicle) || cek(gZtvMonster) ||
           cek(gZtvTrailer) || cek(gZtvQuad) || cek(gZtvBike) || cek(gZtvBmx) ||
           cek(gZtvBoat) || cek(gZtvHeli) || cek(gZtvPlane) || cek(gZtvTrain);
}

static bool apakahPedKamui(void* ent)
{
    if (ent == nullptr) return false;
    return apakahVtableCepat(ent, gZtvPed) || apakahVtableCepat(ent, gZtvPlayerPed);
}

static bool apakahObjekKamui(void* ent)
{
    if (ent == nullptr) return false;
    return apakahVtableCepat(ent, gZtvObject);
}

static int klasifikasiKendaraanKamui(void* ent)
{
    if (ent == nullptr) return KVK_NONE;
    std::uintptr_t vptr = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(ent), &vptr, sizeof(vptr))) return KVK_AUTO;
    auto cek = [vptr](std::uintptr_t ztvBase) -> bool {
        return (ztvBase != 0 && vptr > ztvBase && vptr <= ztvBase + 0x40);
    };
    // Urutan: kelas paling spesifik terlebih dahulu
    if (cek(gZtvTrailer))    return KVK_TRAILER;
    if (cek(gZtvMonster))    return KVK_MONSTER;
    if (cek(gZtvQuad))       return KVK_QUAD;
    if (cek(gZtvBmx))        return KVK_BMX;
    if (cek(gZtvBike))       return KVK_BIKE;
    if (cek(gZtvBoat))       return KVK_BOAT;
    if (cek(gZtvHeli))       return KVK_HELI;
    if (cek(gZtvPlane))      return KVK_PLANE;
    if (cek(gZtvTrain))      return KVK_TRAIN;
    if (cek(gZtvAutomobile)) return KVK_AUTO;
    if (cek(gZtvVehicle))    return KVK_AUTO;
    return KVK_AUTO;
}

static const char* namaJenisKendaraanKamui(int kind)
{
    switch (kind)
    {
        case KVK_AUTO:    return "Auto";
        case KVK_BIKE:    return "Bike";
        case KVK_BMX:     return "BMX";
        case KVK_MONSTER: return "Monster";
        case KVK_TRAILER: return "Trailer";
        case KVK_QUAD:    return "Quad";
        case KVK_BOAT:    return "Boat";
        case KVK_HELI:    return "Heli";
        case KVK_PLANE:   return "Plane";
        case KVK_TRAIN:   return "Train";
        default:          return "None";
    }
}

static inline bool apakahKendaraanNonTanahKamui(int kind)
{
    return (kind == KVK_BOAT || kind == KVK_HELI || kind == KVK_PLANE || kind == KVK_TRAIN);
}

static void batasOffsetKendaraan(int kind, float* outDef, float* outMin, float* outMax)
{
    float d = 1.00f, mn = 0.45f, mx = 1.90f;
    switch (kind)
    {
        case KVK_BMX:     d = 0.80f; mn = 0.45f; mx = 1.35f; break;
        case KVK_BIKE:    d = 0.85f; mn = 0.45f; mx = 1.45f; break;
        case KVK_QUAD:    d = 0.90f; mn = 0.45f; mx = 1.55f; break;
        case KVK_MONSTER: d = 1.65f; mn = 0.90f; mx = 3.10f; break;
        case KVK_TRAILER: d = 1.30f; mn = 0.55f; mx = 2.70f; break;
        case KVK_BOAT:    d = 1.15f; mn = 0.50f; mx = 3.00f; break;
        case KVK_HELI:    d = 1.35f; mn = 0.55f; mx = 3.20f; break;
        case KVK_PLANE:   d = 1.50f; mn = 0.60f; mx = 3.60f; break;
        case KVK_TRAIN:   d = 1.60f; mn = 0.70f; mx = 3.50f; break;
        default:          d = 1.00f; mn = 0.45f; mx = 2.10f; break;
    }
    if (outDef != nullptr) *outDef = d;
    if (outMin != nullptr) *outMin = mn;
    if (outMax != nullptr) *outMax = mx;
}

static bool apakahKoordValidKamui(const CVector& p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
           std::fabs(p.x) < 12000.0f && std::fabs(p.y) < 12000.0f && std::fabs(p.z) < 6000.0f;
}

static bool bacaPosisiEntityAman(void* ent, CVector* outPos)
{
    if (ent == nullptr || outPos == nullptr) return false;
    std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ent);

    CVector bc = { 0.0f, 0.0f, 0.0f };
    bool punyaBc = false;
    if (gFnGetBoundCentre != nullptr)
    {
        gFnGetBoundCentre(ent, &bc);
        if (apakahKoordValidKamui(bc)) punyaBc = true;
    }

    auto cocokBc = [&](const CVector& p) -> bool {
        if (!punyaBc) return true;
        float dx = p.x - bc.x;
        float dy = p.y - bc.y;
        float dz = p.z - bc.z;
        return (dx * dx + dy * dy + dz * dz) < (16.0f * 16.0f);
    };

    std::uintptr_t matRaw = 0;
    if (bacaMemAman(addr + 0x18, &matRaw, sizeof(matRaw)))
    {
        std::uintptr_t cleanMat = stripTbiPtr(matRaw);
        if (cleanMat > 0x10000ULL && (cleanMat & 7u) == 0)
        {
            CVector matPos = { 0.0f, 0.0f, 0.0f };
            if (bacaMemAman(cleanMat + 0x30, &matPos, sizeof(matPos)) &&
                apakahKoordValidKamui(matPos) && cocokBc(matPos))
            {
                *outPos = matPos;
                return true;
            }
        }
    }

    CVector plcPos = { 0.0f, 0.0f, 0.0f };
    if (bacaMemAman(addr + 0x08, &plcPos, sizeof(plcPos)) &&
        apakahKoordValidKamui(plcPos) && cocokBc(plcPos))
    {
        *outPos = plcPos;
        return true;
    }

    if (punyaBc)
    {
        *outPos = bc;
        return true;
    }
    return false;
}

// Menulis Z langsung ke m_matrix / m_placement hanya bila cocok dengan posisi referensi
static bool tulisPosisiZEntityAman(void* ent, const CVector& posRef, float targetZ, float tol = 0.20f)
{
    if (ent == nullptr || !std::isfinite(targetZ)) return false;
    std::uintptr_t entAddr = reinterpret_cast<std::uintptr_t>(ent);

    auto dekat = [tol](const CVector& a, const CVector& b) -> bool {
        return std::fabs(a.x - b.x) < tol &&
               std::fabs(a.y - b.y) < tol &&
               std::fabs(a.z - b.z) < tol;
    };

    bool updated = false;
    std::uintptr_t matRaw = 0;
    if (bacaMemAman(entAddr + 0x18, &matRaw, sizeof(matRaw)))
    {
        std::uintptr_t cleanMat = stripTbiPtr(matRaw);
        if (cleanMat > 0x10000ULL && (cleanMat & 7u) == 0)
        {
            CVector matPos = { 0.0f, 0.0f, 0.0f };
            if (bacaMemAman(cleanMat + 0x30, &matPos, sizeof(matPos)) && dekat(matPos, posRef))
            {
                *reinterpret_cast<float*>(cleanMat + 0x38) = targetZ;
                updated = true;
            }
        }
    }

    CVector plcPos = { 0.0f, 0.0f, 0.0f };
    if (bacaMemAman(entAddr + 0x08, &plcPos, sizeof(plcPos)) && dekat(plcPos, posRef))
    {
        *reinterpret_cast<float*>(entAddr + 0x10) = targetZ;
        updated = true;
    }

    return updated;
}

static bool tulisPosisiZCJAman(void* cj, const CVector& posRef, float targetZ)
{
    return tulisPosisiZEntityAman(cj, posRef, targetZ, 0.15f);
}

static float hitungBottomOffsetKendaraan(void* veh, int kind, bool* outFromColModel = nullptr)
{
    float defOff = 1.00f, minOff = 0.45f, maxOff = 2.10f;
    batasOffsetKendaraan(kind, &defOff, &minOff, &maxOff);
    if (outFromColModel != nullptr) *outFromColModel = false;

    if (veh == nullptr || gFnGetColModel == nullptr) return defOff;

    void* colModel = gFnGetColModel(veh);
    std::uintptr_t cmAddr = stripTbiPtr(reinterpret_cast<std::uintptr_t>(colModel));
    if (cmAddr <= 0x10000ULL || (cmAddr & 7u) != 0) return defOff;

    KamuiColBox box = {};
    if (!bacaMemAman(cmAddr, &box, sizeof(box))) return defOff;

    bool valid =
        std::isfinite(box.m_vecMin.x) && std::isfinite(box.m_vecMin.y) && std::isfinite(box.m_vecMin.z) &&
        std::isfinite(box.m_vecMax.x) && std::isfinite(box.m_vecMax.y) && std::isfinite(box.m_vecMax.z) &&
        box.m_vecMax.x > box.m_vecMin.x &&
        box.m_vecMax.y > box.m_vecMin.y &&
        box.m_vecMax.z > box.m_vecMin.z &&
        (box.m_vecMax.x - box.m_vecMin.x) < 16.0f &&
        (box.m_vecMax.y - box.m_vecMin.y) < 32.0f &&
        box.m_vecMin.z < -0.15f && box.m_vecMin.z > -5.5f &&
        box.m_vecMax.z > 0.15f  && box.m_vecMax.z < 9.0f;

    if (!valid) return defOff;

    if (outFromColModel != nullptr) *outFromColModel = true;
    return batasiFloat(-box.m_vecMin.z, minOff, maxOff);
}

static bool cekPasanganPointerTrailer(void* veh, void* cand, int offTrailer, int offTractor)
{
    if (veh == nullptr || cand == nullptr || veh == cand) return false;
    if (offTrailer < 0 || offTractor < 0 || offTrailer == offTractor) return false;

    std::uintptr_t pTrl = 0, pTrac = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(veh) + static_cast<std::size_t>(offTrailer), &pTrl, sizeof(pTrl)))
        return false;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(cand) + static_cast<std::size_t>(offTractor), &pTrac, sizeof(pTrac)))
        return false;

    return stripTbiPtr(pTrl)  == stripTbiPtr(reinterpret_cast<std::uintptr_t>(cand)) &&
           stripTbiPtr(pTrac) == stripTbiPtr(reinterpret_cast<std::uintptr_t>(veh));
}

// Deteksi otomatis trailer / mobil yang sedang diderek (tanpa tebak offset hardcoded)
static void* cariTrailerTerhubungAman(void* veh, const CVector& vehPos, double sekarang)
{
    if (veh == nullptr) return nullptr;

    void* cachedTrl = gKamuiTrailerPtr.load();
    if (cachedTrl != nullptr && gKamuiOffTrailerCache >= 0 && gKamuiOffTractorCache >= 0)
    {
        if (apakahKendaraanKamuiAman(cachedTrl) &&
            cekPasanganPointerTrailer(veh, cachedTrl, gKamuiOffTrailerCache, gKamuiOffTractorCache))
        {
            return cachedTrl;
        }
        // Trailer sudah dilepas atau berganti
        gKamuiTrailerPtr.store(nullptr);
        gKamuiTrlKind.store(KVK_NONE);
        gKamuiTrlHoldGround.store(false);
        gKamuiTrlAdaGroundZ = false;
        gKamuiTrlCalibFromGround = false;
        tulisLogTombol("KAMUI_VEH_TRAILER: dilepas");
    }

    if (gFnFindObjectsInRange == nullptr) return nullptr;
    if (sekarang - gKamuiLastTrlScan < kKamuiTrlScanInterval) return gKamuiTrailerPtr.load();
    gKamuiLastTrlScan = sekarang;

    void* daftar[8] = {};
    short jumlah = 0;
    gFnFindObjectsInRange(&vehPos, 18.0f, false, &jumlah, 8, daftar,
                          false, true, false, false, false);
    if (jumlah <= 0) return nullptr;
    if (jumlah > 8) jumlah = 8;

    static constexpr std::size_t kScanStart = 0x300;
    static constexpr std::size_t kScanSize  = 0x800; // 0x300 .. 0xB00
    std::uint8_t bufVeh[kScanSize];
    bool sudahBacaVeh = false;

    std::uintptr_t vehClean = stripTbiPtr(reinterpret_cast<std::uintptr_t>(veh));

    for (int i = 0; i < jumlah; ++i)
    {
        void* cand = daftar[i];
        if (cand == nullptr || cand == veh) continue;
        if (!apakahKendaraanKamuiAman(cand)) continue;

        if (gKamuiOffTrailerCache >= 0 && gKamuiOffTractorCache >= 0 &&
            cekPasanganPointerTrailer(veh, cand, gKamuiOffTrailerCache, gKamuiOffTractorCache))
        {
            return cand;
        }

        if (!sudahBacaVeh)
        {
            if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(veh) + kScanStart, bufVeh, kScanSize))
                return nullptr;
            sudahBacaVeh = true;
        }

        std::uintptr_t candClean = stripTbiPtr(reinterpret_cast<std::uintptr_t>(cand));
        int ketemuOffTrl = -1;
        for (std::size_t off = 0; off + 8 <= kScanSize; off += 8)
        {
            std::uintptr_t val = 0;
            std::memcpy(&val, bufVeh + off, sizeof(val));
            if (stripTbiPtr(val) == candClean)
            {
                ketemuOffTrl = static_cast<int>(kScanStart + off);
                // Periksa pasangan bersebelahan (+8 / -8 byte = m_pTractor / m_pTrailer)
                std::uintptr_t backP = 0, backM = 0;
                bool okM = (ketemuOffTrl >= 8) &&
                           bacaMemAman(reinterpret_cast<std::uintptr_t>(cand) + static_cast<std::size_t>(ketemuOffTrl - 8), &backM, sizeof(backM)) &&
                           stripTbiPtr(backM) == vehClean;
                bool okP = bacaMemAman(reinterpret_cast<std::uintptr_t>(cand) + static_cast<std::size_t>(ketemuOffTrl + 8), &backP, sizeof(backP)) &&
                           stripTbiPtr(backP) == vehClean;
                if (okM || okP)
                {
                    gKamuiOffTrailerCache = ketemuOffTrl;
                    gKamuiOffTractorCache = okM ? (ketemuOffTrl - 8) : (ketemuOffTrl + 8);
                    return cand;
                }
            }
        }
    }
    return nullptr;
}

static bool apakahKontakLantaiWalkable(const CColPoint* cp, const CVector& cjPos, bool normalDariCJ)
{
    if (cp == nullptr) return false;
    float nz = normalDariCJ ? cp->m_vecNormal.z : -cp->m_vecNormal.z;
    if (!std::isfinite(nz) || !std::isfinite(cp->m_vecPoint.z)) return false;

    bool isWalkableNormal = (nz > kKamuiFloorNormalMinZ);
    bool isBelowWaist     = (cp->m_vecPoint.z < (cjPos.z + kKamuiPointMaxRelZ));
    return isWalkableNormal && isBelowWaist;
}

static bool apakahKontakLantaiKendaraan(const CColPoint* cp, const CVector& vehPos, float bottomOff, bool normalDariVeh)
{
    if (cp == nullptr) return false;
    float nz = normalDariVeh ? cp->m_vecNormal.z : -cp->m_vecNormal.z;
    if (!std::isfinite(nz) || !std::isfinite(cp->m_vecPoint.z)) return false;

    float vehBottomZ = vehPos.z - bottomOff;
    bool isDrivableNormal = (nz > kKamuiFloorNormalMinZ);
    bool isNearWheels     = (cp->m_vecPoint.z < (vehBottomZ + kKamuiVehFloorBand));
    return isDrivableNormal && isNearWheels;
}

static int filterWallColPoints(void* cj, CColPoint* colPoints, int count, bool selfIsCj)
{
    if (colPoints == nullptr || count <= 0) return 0;
    if (count > 32) count = 32;

    CVector cjPos = { 0.0f, 0.0f, 0.0f };
    bool punyaPos = (cj != nullptr && gFnFindPlayerCoors != nullptr);
    if (punyaPos)
    {
        cjPos = gFnFindPlayerCoors(0);
        if (!std::isfinite(cjPos.x) || !std::isfinite(cjPos.y) || !std::isfinite(cjPos.z))
            punyaPos = false;
    }

    int kept = 0;
    for (int i = 0; i < count; ++i)
    {
        const CColPoint& cp = colPoints[i];
        float nz = selfIsCj ? cp.m_vecNormal.z : -cp.m_vecNormal.z;
        bool isWalkableNormal = std::isfinite(nz) && (nz > kKamuiFloorNormalMinZ);
        bool isBelowWaist = (!punyaPos) || (std::isfinite(cp.m_vecPoint.z) &&
                                            cp.m_vecPoint.z < (cjPos.z + kKamuiPointMaxRelZ));
        if (isWalkableNormal && isBelowWaist)
        {
            if (kept != i) colPoints[kept] = cp;
            ++kept;
        }
    }
    return kept;
}

static int filterWallColPointsVeh(const CVector& vehPos, float bottomOff, CColPoint* colPoints, int count, bool selfIsVeh)
{
    if (colPoints == nullptr || count <= 0) return 0;
    if (count > 32) count = 32;

    bool punyaPos = apakahKoordValidKamui(vehPos);
    float maxFloorZ = (vehPos.z - bottomOff) + kKamuiVehFloorBand;

    int kept = 0;
    for (int i = 0; i < count; ++i)
    {
        const CColPoint& cp = colPoints[i];
        float nz = selfIsVeh ? cp.m_vecNormal.z : -cp.m_vecNormal.z;
        bool isDrivableNormal = std::isfinite(nz) && (nz > kKamuiFloorNormalMinZ);
        bool isNearWheels = (!punyaPos) || (std::isfinite(cp.m_vecPoint.z) && cp.m_vecPoint.z < maxFloorZ);
        if (isDrivableNormal && isNearWheels)
        {
            if (kept != i) colPoints[kept] = cp;
            ++kept;
        }
    }
    return kept;
}

static void resetStateKendaraanKamui()
{
    gKamuiVehiclePtr.store(nullptr);
    gKamuiTrailerPtr.store(nullptr);
    gKamuiVehKind.store(KVK_NONE);
    gKamuiTrlKind.store(KVK_NONE);
    gKamuiHoldGround.store(false);
    gKamuiTrlHoldGround.store(false);
    gKamuiVehCalibFromGround = false;
    gKamuiTrlCalibFromGround = false;
    gKamuiTrlAdaGroundZ      = false;
    gKamuiTrlLastGroundZ     = 0.0f;
}

static void inisialisasiKendaraanKamui(void* veh, double sekarang, const char* tagLog)
{
    if (veh == nullptr) return;

    int kind = klasifikasiKendaraanKamui(veh);
    bool fromCm = false;
    float bottomOff = hitungBottomOffsetKendaraan(veh, kind, &fromCm);

    gKamuiVehiclePtr.store(veh);
    gKamuiVehKind.store(kind);
    gKamuiVehBottomOff.store(bottomOff);
    gKamuiHoldGround.store(false);
    gKamuiAdaGroundZ = false;
    gKamuiLastGroundZ = 0.0f;
    gKamuiVehCalibFromGround = false;

    CVector pos = { 0.0f, 0.0f, 0.0f };
    if (bacaPosisiEntityAman(veh, &pos))
    {
        gKamuiVehPosX.store(pos.x);
        gKamuiVehPosY.store(pos.y);
        gKamuiVehPosZ.store(pos.z);

        if (!apakahKendaraanNonTanahKamui(kind) && gFnFindGroundZ3D != nullptr)
        {
            bool adaTanah = false;
            void* entTanah = nullptr;
            float gz = gFnFindGroundZ3D(pos.x, pos.y, pos.z + kKamuiVehRayUp, &adaTanah, &entTanah);
            bool entKend = (entTanah != nullptr) && apakahKendaraanKamuiAman(entTanah);
            if (adaTanah && std::isfinite(gz) && gz > kKamuiVoidMinZ && !entKend)
            {
                float defOff = 1.0f, minOff = 0.45f, maxOff = 2.1f;
                batasOffsetKendaraan(kind, &defOff, &minOff, &maxOff);
                float liveRide = pos.z - gz;
                if (liveRide >= minOff && liveRide <= maxOff)
                {
                    bottomOff = liveRide;
                    gKamuiVehBottomOff.store(bottomOff);
                    gKamuiVehCalibFromGround = true;
                }
                gKamuiLastGroundZ = gz;
                gKamuiAdaGroundZ  = true;
            }
        }
        if (!gKamuiAdaGroundZ && !apakahKendaraanNonTanahKamui(kind))
        {
            gKamuiLastGroundZ = pos.z - bottomOff;
            gKamuiAdaGroundZ  = true;
        }

        // Cek apakah kendaraan ini menarik trailer / derek
        void* trl = cariTrailerTerhubungAman(veh, pos, sekarang);
        if (trl != nullptr)
        {
            int trlKind = klasifikasiKendaraanKamui(trl);
            float trlOff = hitungBottomOffsetKendaraan(trl, trlKind, nullptr);
            gKamuiTrailerPtr.store(trl);
            gKamuiTrlKind.store(trlKind);
            gKamuiTrlBottomOff.store(trlOff);
            CVector trlPos = { 0.0f, 0.0f, 0.0f };
            if (bacaPosisiEntityAman(trl, &trlPos))
            {
                gKamuiTrlPosX.store(trlPos.x);
                gKamuiTrlPosY.store(trlPos.y);
                gKamuiTrlPosZ.store(trlPos.z);
                gKamuiTrlLastGroundZ = trlPos.z - trlOff;
                gKamuiTrlAdaGroundZ  = true;
            }
        }
    }

    char buf[180];
    std::snprintf(buf, sizeof(buf),
        "%s: kind=%s bOff=%.2f(cm=%d,g=%d) nonTanah=%d trl=%d",
        tagLog != nullptr ? tagLog : "KAMUI_VEH",
        namaJenisKendaraanKamui(kind), bottomOff,
        fromCm ? 1 : 0, gKamuiVehCalibFromGround ? 1 : 0,
        apakahKendaraanNonTanahKamui(kind) ? 1 : 0,
        gKamuiTrailerPtr.load() != nullptr ? 1 : 0);
    tulisLogTombol(buf);
}

static void simpanKeExitVehGrace(void* oldVeh, void* oldTrl)
{
    if (oldVeh == nullptr) return;
    gKamuiExitVehPtr.store(oldVeh);
    gKamuiExitVehKind.store(gKamuiVehKind.load());
    gKamuiExitVehBottomOff.store(gKamuiVehBottomOff.load());
    gKamuiExitVehPosX.store(gKamuiVehPosX.load());
    gKamuiExitVehPosY.store(gKamuiVehPosY.load());
    gKamuiExitVehPosZ.store(gKamuiVehPosZ.load());
    gKamuiExitVehAdaGroundZ  = gKamuiAdaGroundZ;
    gKamuiExitVehLastGroundZ = gKamuiLastGroundZ;
    gKamuiExitVehHoldGround.store(false);
    gKamuiExitVehCalibFromGround = gKamuiVehCalibFromGround;
    gKamuiExitAirPhasingOn.store(gKamuiAirPhasingOn.load());
    

    if (oldTrl != nullptr)
    {
        gKamuiExitTrlPtr.store(oldTrl);
        gKamuiExitTrlKind.store(gKamuiTrlKind.load());
        gKamuiExitTrlBottomOff.store(gKamuiTrlBottomOff.load());
        gKamuiExitTrlPosX.store(gKamuiTrlPosX.load());
        gKamuiExitTrlPosY.store(gKamuiTrlPosY.load());
        gKamuiExitTrlPosZ.store(gKamuiTrlPosZ.load());
        gKamuiExitTrlAdaGroundZ  = gKamuiTrlAdaGroundZ;
        gKamuiExitTrlLastGroundZ = gKamuiTrlLastGroundZ;
        gKamuiExitTrlHoldGround.store(false);
        gKamuiExitTrlCalibFromGround = gKamuiTrlCalibFromGround;
    }
    else
    {
        gKamuiExitTrlPtr.store(nullptr);
    }
    gKamuiExitVehGrace.store(kKamuiExitVehGraceFrames);
}

static void SetKamuiState(bool enable, void* player, const char* alasan = nullptr, bool forceResetSegera = false)
{
    bool prev = gKamuiActive.load();
    if (prev == enable)
    {
        if (!enable)
        {
            gKamuiHoldGround.store(false);
            gKamuiTrlHoldGround.store(false);
            gKamuiPlayerPtr.store(nullptr);
            if (forceResetSegera)
            {
                gKamuiTransitionGrace.store(0);
                gKamuiExitVehGrace.store(0);
                gKamuiExitVehPtr.store(nullptr);
                gKamuiExitTrlPtr.store(nullptr);
                gKamuiInVehicle.store(false);
                resetStateKendaraanKamui();
                gKamuiAdaGroundZ  = false;
                gKamuiLastGroundZ = 0.0f;
            }
        }
        return;
    }

    if (enable && player == nullptr) return;

    gKamuiActive.store(enable);
    gKamuiHoldGround.store(false);
    gKamuiTrlHoldGround.store(false);

    if (enable)
    {
        gKamuiTransitionGrace.store(0);
        gKamuiVehGraceElapsed = 0;
        gKamuiVehQuietFrames  = 0;
        gKamuiLastOverlapFrame.store(-100);
        gKamuiPlayerPtr.store(player);

        void* veh = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
        bool inVeh = (veh != nullptr);
        gKamuiInVehicle.store(inVeh);
        gKamuiAdaGroundZ  = false;
        gKamuiLastGroundZ = 0.0f;

        if (inVeh)
        {
            if (veh == gKamuiExitVehPtr.load())
            {
                gKamuiExitVehGrace.store(0);
                gKamuiExitVehPtr.store(nullptr);
                gKamuiExitTrlPtr.store(nullptr);
            }
            inisialisasiKendaraanKamui(veh, waktuSekarangDetik(), "KAMUI_VEH_ON");
            tulisLogTombol(alasan != nullptr ? alasan : "KAMUI v4: ON [KENDARAAN] (Floor-Guard + Anti-Dmg + 1-Way)");
        }
        else
        {
            resetStateKendaraanKamui();
            if (gFnFindPlayerCoors != nullptr)
            {
                CVector pos = gFnFindPlayerCoors(0);
                if (std::isfinite(pos.z))
                {
                    bool seedDariRay = false;
                    if (gFnFindGroundZ3D != nullptr)
                    {
                        bool adaTanah = false;
                        void* entTanah = nullptr;
                        float gz = gFnFindGroundZ3D(pos.x, pos.y, pos.z + kKamuiRayUp, &adaTanah, &entTanah);
                        bool entKend = (entTanah != nullptr) && apakahKendaraanKamuiAman(entTanah);
                        if (adaTanah && std::isfinite(gz) && gz > kKamuiVoidMinZ && !entKend &&
                            (gz + kKamuiPedCenterOffset) <= pos.z + 0.40f)
                        {
                            gKamuiLastGroundZ = gz;
                            gKamuiAdaGroundZ  = true;
                            seedDariRay = true;
                        }
                    }
                    if (!seedDariRay)
                    {
                        gKamuiLastGroundZ = pos.z - kKamuiPedCenterOffset;
                        gKamuiAdaGroundZ  = true;
                    }
                }
            }
            tulisLogTombol(alasan != nullptr ? alasan : "KAMUI v4: ON [JALAN KAKI] (Floor-Guard + Anti-Hit-Reaction + 1-Way)");
        }
    }
    else
    {
        if (forceResetSegera)
        {
            gKamuiTransitionGrace.store(0);
            gKamuiExitVehGrace.store(0);
            gKamuiExitVehPtr.store(nullptr);
            gKamuiExitTrlPtr.store(nullptr);
            gKamuiInVehicle.store(false);
            gKamuiPlayerPtr.store(nullptr);
            resetStateKendaraanKamui();
            gKamuiAdaGroundZ  = false;
            gKamuiLastGroundZ = 0.0f;
            tulisLogTombol(alasan != nullptr ? alasan : "KAMUI v4: FORCE OFF");
            return;
        }

        if (gKamuiInVehicle.load() && gKamuiVehiclePtr.load() != nullptr)
        {
            // Transisi aman khusus kendaraan: angkat jika tenggelam di bawah aspal & tahan grace panjang
            void* veh = gKamuiVehiclePtr.load();
            int kind = gKamuiVehKind.load();
            float bOff = gKamuiVehBottomOff.load();
            CVector pos = { 0.0f, 0.0f, 0.0f };
            if (!apakahKendaraanNonTanahKamui(kind) &&
                bacaPosisiEntityAman(veh, &pos) && gFnFindGroundZ3D != nullptr)
            {
                bool adaTanah = false;
                void* entTanah = nullptr;
                float gz = gFnFindGroundZ3D(pos.x, pos.y, pos.z + kKamuiVehRayUp, &adaTanah, &entTanah);
                if (adaTanah && std::isfinite(gz) && gz > kKamuiVoidMinZ &&
                    (entTanah == nullptr || !apakahKendaraanKamuiAman(entTanah)))
                {
                    float minZ = gz + bOff;
                    if (pos.z < minZ - kKamuiVehSinkTolerance)
                    {
                        if ((pos.z < minZ - kKamuiVehHardDropSnap) && gFnTeleportEntity != nullptr)
                        {
                            CVector pFix = { pos.x, pos.y, minZ + 0.05f };
                            gFnTeleportEntity(veh, pFix, 0);
                        }
                        else if (!tulisPosisiZEntityAman(veh, pos, minZ, 0.25f) && gFnTeleportEntity != nullptr)
                        {
                            CVector pFix = { pos.x, pos.y, minZ };
                            gFnTeleportEntity(veh, pFix, 0);
                        }
                    }
                }
            }

            gKamuiVehGraceElapsed = 0;
            gKamuiVehQuietFrames  = 0;
            gKamuiLastOverlapFrame.store(-100);
            gKamuiTransitionGrace.store(kKamuiVehGraceBase);
            gKamuiPlayerPtr.store(nullptr);
            tulisLogTombol(alasan != nullptr ? alasan : "KAMUI v4: OFF [KENDARAAN] (Transisi grace aman aktif)");
            return;
        }

        // Jalan kaki: koreksi posisi anti-tenggelam instan sebelum kolisi penuh pulih
        void* cj = (player != nullptr) ? player : ambilCJAktifKamui();
        if (cj != nullptr && gFnFindPlayerCoors != nullptr && gFnFindGroundZ3D != nullptr)
        {
            CVector pos = gFnFindPlayerCoors(0);
            bool adaTanah = false;
            void* entTanah = nullptr;
            float gz = gFnFindGroundZ3D(pos.x, pos.y, pos.z + 1.0f, &adaTanah, &entTanah);
            if (adaTanah && std::isfinite(gz) && gz > kKamuiVoidMinZ &&
                (entTanah == nullptr || !apakahKendaraanKamuiAman(entTanah)))
            {
                float minZ = gz + kKamuiPedCenterOffset;
                if (pos.z < minZ - kKamuiSinkTolerance)
                {
                    if ((pos.z < minZ - kKamuiHardDropSnap) && gFnTeleport != nullptr)
                    {
                        CVector pFix = { pos.x, pos.y, minZ };
                        gFnTeleport(cj, pFix, 0);
                    }
                    else if (!tulisPosisiZCJAman(cj, pos, minZ) && gFnTeleport != nullptr)
                    {
                        CVector pFix = { pos.x, pos.y, minZ };
                        gFnTeleport(cj, pFix, 0);
                    }
                }
            }
        }

        gKamuiTransitionGrace.store(kKamuiPedGraceFrames);
        gKamuiPlayerPtr.store(nullptr);
        tulisLogTombol(alasan != nullptr ? alasan : "KAMUI v4: OFF (Kolisi normal dipulihkan)");
    }
}

static void OnKamuiButtonTap(double nowSec, void* player)
{
    if (nowSec - gLastKamuiToggle < 0.06) return;
    gLastKamuiToggle = nowSec;

    if (!gKamui.aktif)
    {
        SetKamuiState(false, nullptr, "KAMUI: FORCE OFF (nonaktif di INI)", true);
        return;
    }
    SetKamuiState(!gKamuiActive.load(), player);
}

static void jagaBatasZKamui(void* cj, double sekarang)
{
    if (cj == nullptr || gFnFindPlayerCoors == nullptr) return;
    CVector pos = gFnFindPlayerCoors(0);
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))
    {
        SetKamuiState(false, nullptr, "KAMUI: FORCE OFF (koordinat tidak valid)", true);
        return;
    }

    bool adaTanah = false;
    void* entTanah = nullptr;
    float gz = 0.0f;
    bool groundValid = false;
    bool alasanLoncat = false;
    bool alasanDrop = false;

    if (gFnFindGroundZ3D != nullptr)
    {
        gz = gFnFindGroundZ3D(pos.x, pos.y, pos.z + kKamuiRayUp, &adaTanah, &entTanah);
        if (adaTanah && std::isfinite(gz) && gz > kKamuiVoidMinZ)
        {
            bool entKendaraan = (entTanah != nullptr) && apakahKendaraanKamuiAman(entTanah);
            alasanLoncat = (gKamuiAdaGroundZ &&
                            gz > gKamuiLastGroundZ + kKamuiStepUpMax &&
                            (gz + kKamuiPedCenterOffset) > pos.z + 0.85f);
            alasanDrop = (gKamuiAdaGroundZ &&
                          (gKamuiLastGroundZ - gz) > kKamuiDropVoidMax &&
                          (entTanah == nullptr || gz <= -2.0f));
            if (!entKendaraan && !alasanLoncat && !alasanDrop)
            {
                groundValid = true;
            }
        }
    }

    if (!groundValid && gFnFindGroundZ2D != nullptr && gKamuiAdaGroundZ &&
        pos.z < gKamuiLastGroundZ - 0.35f)
    {
        float gz2 = gFnFindGroundZ2D(pos.x, pos.y);
        if (std::isfinite(gz2) && gz2 > kKamuiVoidMinZ &&
            gz2 >= gKamuiLastGroundZ - 3.0f && gz2 <= gKamuiLastGroundZ + 1.5f)
        {
            gz = gz2;
            groundValid = true;
        }
    }

    if (groundValid)
    {
        gKamuiLastGroundZ = gz;
        gKamuiAdaGroundZ  = true;
    }
    else if (gKamuiAdaGroundZ)
    {
        gz = gKamuiLastGroundZ;
    }
    else
    {
        gz = pos.z - kKamuiPedCenterOffset;
        gKamuiLastGroundZ = gz;
        gKamuiAdaGroundZ  = true;
    }

    float minZ = gz + kKamuiPedCenterOffset;
    bool tenggelam = (pos.z < minZ - kKamuiSinkTolerance);
    bool daruratVoid = (pos.z < kKamuiVoidMinZ) || (pos.z < minZ - kKamuiHardDropSnap);

    bool tahanGravitasi = tenggelam || (!groundValid && pos.z <= minZ + 0.08f);
    gKamuiHoldGround.store(tahanGravitasi);

    int tulisOk = -1;
    if (tenggelam || daruratVoid)
    {
        bool langsungTulisOk = (!daruratVoid) && tulisPosisiZCJAman(cj, pos, minZ);
        tulisOk = langsungTulisOk ? 1 : 0;
        bool bolehTp = (sekarang - gKamuiLastEmergencyTp >= kKamuiEmergencyTpCd);

        if (!langsungTulisOk && daruratVoid && bolehTp && gFnTeleport != nullptr)
        {
            gKamuiLastEmergencyTp = sekarang;
            CVector pFix = { pos.x, pos.y, minZ + 0.05f };
            gFnTeleport(cj, pFix, 0);
            tulisLogTombol("KAMUI_FIX: emergency Teleport keluar dari void");
        }
        else if (!langsungTulisOk && !daruratVoid)
        {
            if (!tulisPosisiZCJAman(cj, pos, minZ) && bolehTp && gFnTeleport != nullptr)
            {
                gKamuiLastEmergencyTp = sekarang;
                CVector pFix = { pos.x, pos.y, minZ };
                gFnTeleport(cj, pFix, 0);
            }
        }
    }

    if ((!groundValid || tenggelam) && (sekarang - gKamuiLastDiagLog >= 0.5))
    {
        gKamuiLastDiagLog = sekarang;
        char dBuf[176];
        std::snprintf(dBuf, sizeof(dBuf),
            "KAMUI_DIAG z=%.2f minZ=%.2f lastGz=%.2f valid=%d sink=%d hold=%d w=%d l=%d d=%d",
            pos.z, minZ, gKamuiLastGroundZ, groundValid ? 1 : 0,
            tenggelam ? 1 : 0, tahanGravitasi ? 1 : 0, tulisOk,
            alasanLoncat ? 1 : 0, alasanDrop ? 1 : 0);
        tulisLogTombol(dBuf);
    }
}

static void jagaBatasZKamuiVeh(void* veh, int kind,
                               std::atomic<float>& posXAtom, std::atomic<float>& posYAtom, std::atomic<float>& posZAtom,
                               std::atomic<float>& bottomOffAtom, std::atomic<bool>& holdAtom,
                               bool& adaGroundZ, float& lastGroundZ, bool& calibFromGround,
                               double& lastTpTime, double sekarang, bool isTrailer, bool logDiag)
{
    if (veh == nullptr) return;
    CVector pos = { 0.0f, 0.0f, 0.0f };
    if (!bacaPosisiEntityAman(veh, &pos))
        return;

    posXAtom.store(pos.x);
    posYAtom.store(pos.y);
    posZAtom.store(pos.z);

    // Perahu, Heli, Pesawat, Kereta: jangan pernah dipaksa menempel tanah; lindungi dari void saja
        // Perahu, Heli, Pesawat, Kereta: jangan pernah dipaksa menempel tanah; lindungi dari void
    if (apakahKendaraanNonTanahKamui(kind))
    {
        holdAtom.store(false);

        // Deteksi status terbang (Air-Phasing penuh) khusus Heli & Plane tanpa offset memori
        if (!isTrailer && (kind == KVK_HELI || kind == KVK_PLANE))
        {
            if (gKamuiPrevVehPosValid && (sekarang - gKamuiPrevVehPosTime) > 0.005)
            {
                float dx = pos.x - gKamuiPrevVehPos.x;
                float dy = pos.y - gKamuiPrevVehPos.y;
                float dz = pos.z - gKamuiPrevVehPos.z;
                float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                float dt = static_cast<float>(sekarang - gKamuiPrevVehPosTime);
                if (dist < 40.0f && dt < 0.5f)
                    gKamuiVehEstSpeed = dist / dt;
            }
            gKamuiPrevVehPos      = pos;
            gKamuiPrevVehPosTime  = sekarang;
            gKamuiPrevVehPosValid = true;

            // Saat terbang cepat/bergerak: aktifkan Air-Phasing penuh (atap, pohon datar, billboard, aspal ikut tembus)
            bool bergerakCepat = (gKamuiVehEstSpeed >= kKamuiAirMoveSpeedMin);
            if (bergerakCepat) gKamuiVehLastMoveTime = sekarang;

            bool airAktif = bergerakCepat || ((sekarang - gKamuiVehLastMoveTime) < kKamuiAirHoldAfterMove);
            // Bila belum bergerak namun sudah jauh di atas groundZ saat awal ON, anggap sedang terbang
            if (!airAktif && gFnFindGroundZ2D != nullptr)
            {
                float gz2 = gFnFindGroundZ2D(pos.x, pos.y);
                if (std::isfinite(gz2) && gz2 > kKamuiVoidMinZ &&
                    pos.z > gz2 + bottomOffAtom.load() + kKamuiAirGroundClearMin)
                {
                    airAktif = true;
                }
            }
            bool prevAir = gKamuiAirPhasingOn.exchange(airAktif);
            if (prevAir != airAktif || (logDiag && (sekarang - gKamuiLastAirDiagLog >= 2.0)))
            {
                gKamuiLastAirDiagLog = sekarang;
                char aBuf[160];
                std::snprintf(aBuf, sizeof(aBuf),
                    "KAMUI_AIR_MODE [%s] airPhasing=%d spd=%.1f z=%.2f",
                    namaJenisKendaraanKamui(kind), airAktif ? 1 : 0, gKamuiVehEstSpeed, pos.z);
                tulisLogTombol(aBuf);
            }
        }

        if (pos.z < kKamuiVoidMinZ)
        {
            float safeZ = kKamuiVoidMinZ + 2.5f;
            if (!tulisPosisiZEntityAman(veh, pos, safeZ, 0.35f) &&
                (sekarang - lastTpTime >= kKamuiEmergencyTpCd) && gFnTeleportEntity != nullptr)
            {
                lastTpTime = sekarang;
                CVector pFix = { pos.x, pos.y, safeZ };
                gFnTeleportEntity(veh, pFix, 0);
                tulisLogTombol("KAMUI_VEH_FIX: non-tanah keluar dari void");
            }
            posZAtom.store(safeZ);
        }
        return;
    }

    float defOff = 1.0f, minOff = 0.45f, maxOff = 2.1f;
    batasOffsetKendaraan(kind, &defOff, &minOff, &maxOff);
    float bOff = batasiFloat(bottomOffAtom.load(), minOff, maxOff);

    bool adaTanah = false;
    void* entTanah = nullptr;
    float gz = 0.0f;
    bool groundValid = false;
    bool alasanLoncat = false;
    bool alasanDrop = false;

    if (gFnFindGroundZ3D != nullptr)
    {
        gz = gFnFindGroundZ3D(pos.x, pos.y, pos.z + kKamuiVehRayUp, &adaTanah, &entTanah);
        if (adaTanah && std::isfinite(gz) && gz > kKamuiVoidMinZ)
        {
            bool entKendaraan = (entTanah != nullptr) && apakahKendaraanKamuiAman(entTanah);
            alasanLoncat = (adaGroundZ &&
                            gz > lastGroundZ + kKamuiVehStepUpMax &&
                            (gz + bOff) > pos.z + 1.0f);
            alasanDrop = (adaGroundZ &&
                          (lastGroundZ - gz) > kKamuiDropVoidMax &&
                          (entTanah == nullptr || gz <= -2.0f));
            if (!entKendaraan && !alasanLoncat && !alasanDrop)
            {
                groundValid = true;
            }
        }
    }

    if (!groundValid && gFnFindGroundZ2D != nullptr && adaGroundZ && pos.z < lastGroundZ - 0.35f)
    {
        float gz2 = gFnFindGroundZ2D(pos.x, pos.y);
        if (std::isfinite(gz2) && gz2 > kKamuiVoidMinZ &&
            gz2 >= lastGroundZ - 3.5f && gz2 <= lastGroundZ + 2.0f)
        {
            gz = gz2;
            groundValid = true;
        }
    }

    if (groundValid)
    {
        lastGroundZ = gz;
        adaGroundZ  = true;

        float liveRide = pos.z - gz;
        if (liveRide >= minOff && liveRide <= maxOff)
        {
            if (!calibFromGround)
            {
                bOff = liveRide;
                calibFromGround = true;
                bottomOffAtom.store(bOff);
            }
            else if (std::fabs(liveRide - bOff) < 0.35f)
            {
                bOff = bOff * 0.85f + liveRide * 0.15f;
                bottomOffAtom.store(bOff);
            }
        }
    }
    else if (adaGroundZ)
    {
        gz = lastGroundZ;
    }
    else
    {
        gz = pos.z - bOff;
        lastGroundZ = gz;
        adaGroundZ  = true;
    }

    float minZ = gz + bOff;
    bool tenggelam   = (pos.z < minZ - kKamuiVehSinkTolerance);
    bool daruratVoid = (pos.z < kKamuiVoidMinZ) || (pos.z < minZ - kKamuiVehHardDropSnap);

    bool tahanGravitasi = tenggelam || (!groundValid && pos.z <= minZ + 0.12f);
    holdAtom.store(tahanGravitasi);

    int tulisOk = -1;
    if (tenggelam || daruratVoid)
    {
        bool langsungTulisOk = (!daruratVoid) && tulisPosisiZEntityAman(veh, pos, minZ, 0.25f);
        tulisOk = langsungTulisOk ? 1 : 0;
        bool bolehTp = (sekarang - lastTpTime >= kKamuiEmergencyTpCd);

        if (!langsungTulisOk && daruratVoid && bolehTp && gFnTeleportEntity != nullptr)
        {
            lastTpTime = sekarang;
            CVector pFix = { pos.x, pos.y, minZ + 0.08f };
            gFnTeleportEntity(veh, pFix, 0);
            posZAtom.store(minZ + 0.08f);
            tulisLogTombol(isTrailer ? "KAMUI_TRL_FIX: emergency TpEntity" : "KAMUI_VEH_FIX: emergency TpEntity");
        }
        else if (langsungTulisOk)
        {
            posZAtom.store(minZ);
        }
        else if (!daruratVoid && bolehTp && gFnTeleportEntity != nullptr)
        {
            lastTpTime = sekarang;
            CVector pFix = { pos.x, pos.y, minZ };
            gFnTeleportEntity(veh, pFix, 0);
            posZAtom.store(minZ);
        }
    }

    if (logDiag && (!groundValid || tenggelam) && (sekarang - gKamuiLastVehDiagLog >= 0.5))
    {
        gKamuiLastVehDiagLog = sekarang;
        char dBuf[200];
        std::snprintf(dBuf, sizeof(dBuf),
            "KAMUI_VEH_DIAG [%s%s] z=%.2f minZ=%.2f gz=%.2f bOff=%.2f v=%d s=%d h=%d w=%d l=%d d=%d",
            namaJenisKendaraanKamui(kind), isTrailer ? ":TRL" : "",
            pos.z, minZ, lastGroundZ, bOff,
            groundValid ? 1 : 0, tenggelam ? 1 : 0, tahanGravitasi ? 1 : 0,
            tulisOk, alasanLoncat ? 1 : 0, alasanDrop ? 1 : 0);
        tulisLogTombol(dBuf);
    }
}

// --- Hook Kekebalan Satu Arah (CJ + Kendaraan Aktif + Trailer) ---
static void Hook_GenerateDamageEvent(void* victim, void* creator, int weaponType,
                                     int damageFactor, int pedPiece, int direction)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetKamui(victim))
        return;
    if (Orig_GenerateDamageEvent != nullptr)
        Orig_GenerateDamageEvent(victim, creator, weaponType, damageFactor, pedPiece, direction);
}

static bool Hook_CanPhysicalBeDamaged(void* thisPhys, int weaponType, std::uint8_t* specialFlag)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetKamui(thisPhys))
        return false;
    return (Orig_CanPhysicalBeDamaged != nullptr)
        ? Orig_CanPhysicalBeDamaged(thisPhys, weaponType, specialFlag)
        : true;
}

static bool Hook_CanVehicleBeDamaged(void* thisVeh, void* damager, int weaponType, std::uint8_t* specialFlag)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("CanVehBeDamaged");
        return false;
    }
    return (Orig_CanVehicleBeDamaged != nullptr)
        ? Orig_CanVehicleBeDamaged(thisVeh, damager, weaponType, specialFlag)
        : true;
}

static void Hook_VehicleInflictDamage(void* thisVeh, void* damager, int weaponType, float intensity, CVector coords)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("VehInflictDmg");
        return;
    }
    if (Orig_VehicleInflictDamage != nullptr)
        Orig_VehicleInflictDamage(thisVeh, damager, weaponType, intensity, coords);
}

static void Hook_AutoVehicleDamage(void* thisVeh, float intensity, std::uint16_t component,
                                   void* damager, CVector* colCoors, CVector* colDir, int weaponType)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("AutoVehDmg");
        return;
    }
    if (Orig_AutoVehicleDamage != nullptr)
        Orig_AutoVehicleDamage(thisVeh, intensity, component, damager, colCoors, colDir, weaponType);
}

static void Hook_BikeVehicleDamage(void* thisVeh, float intensity, std::uint16_t component,
                                   void* damager, CVector* colCoors, CVector* colDir, int weaponType)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("BikeVehDmg");
        return;
    }
    if (Orig_BikeVehicleDamage != nullptr)
        Orig_BikeVehicleDamage(thisVeh, intensity, component, damager, colCoors, colDir, weaponType);
}

static void Hook_VehVehicleDamage(void* thisVeh, float intensity, std::uint16_t component,
                                  void* damager, CVector* colCoors, CVector* colDir, int weaponType)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("VehBaseDmg");
        return;
    }
    if (Orig_VehVehicleDamage != nullptr)
        Orig_VehVehicleDamage(thisVeh, intensity, component, damager, colCoors, colDir, weaponType);
}

static bool Hook_DamageKnockOffRider(void* veh, float intensity, std::uint16_t component,
                                     void* damager, CVector* colPoint, CVector* colDir)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(veh))
    {
        catatKamuiV3Hit("KnockOffRider");
        return false;
    }
    return (Orig_DamageKnockOffRider != nullptr)
        ? Orig_DamageKnockOffRider(veh, intensity, component, damager, colPoint, colDir)
        : false;
}

static void Hook_KillPedWithCar(void* thisPed, void* car, float damageIntensity, bool playScream)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(car))
    {
        catatKamuiV3Hit("KillPedWithCar");
        return;
    }
    if (Orig_KillPedWithCar != nullptr)
        Orig_KillPedWithCar(thisPed, car, damageIntensity, playScream);
}

static bool Hook_FightHitCar(void* thisTask, void* attacker, void* veh,
                             void* hitPos, void* hitDir, short nTime, std::uint8_t arg)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(veh))
    {
        catatKamuiV3Hit("FightHitCar");
        return false;
    }
    return (Orig_FightHitCar != nullptr)
        ? Orig_FightHitCar(thisTask, attacker, veh, hitPos, hitDir, nTime, arg)
        : false;
}

static void Hook_DoBladeCollision(void* thisVeh, CVector bladePos, void* matrix,
                                  short bladeNum, float angle, float radius)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("DoBladeCol");
        return;
    }
    if (Orig_DoBladeCollision != nullptr)
        Orig_DoBladeCollision(thisVeh, bladePos, matrix, bladeNum, angle, radius);
}

// --- Kamui v3/v4: Anti-Hit-Reaction & Efek Tembakan Tembus (1-Way) ---
static void Hook_DoBulletImpact(void* thisWeapon, void* firingEntity, void* collideEntity,
                                CVector* startPos, CVector* endPos, CColPoint* colPoint, int incrementalHit)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetKamui(collideEntity))
    {
        catatKamuiV3Hit("DoBulletImpact");
        return;
    }
    if (Orig_DoBulletImpact != nullptr)
        Orig_DoBulletImpact(thisWeapon, firingEntity, collideEntity, startPos, endPos, colPoint, incrementalHit);
}

static bool Hook_TaskBeHit_ProcessPed(void* thisTask, void* ped)
{
    if (apakahKamuiPhasingAktif() && apakahTargetCJ(ped))
    {
        catatKamuiV3Hit("BeHitTask");
        return true;
    }
    return (Orig_TaskBeHit_ProcessPed != nullptr)
        ? Orig_TaskBeHit_ProcessPed(thisTask, ped)
        : true;
}

static bool Hook_TaskBeHitMoving_ProcessPed(void* thisTask, void* ped)
{
    if (apakahKamuiPhasingAktif() && apakahTargetCJ(ped))
    {
        catatKamuiV3Hit("BeHitMoving");
        return true;
    }
    return (Orig_TaskBeHitMoving_ProcessPed != nullptr)
        ? Orig_TaskBeHitMoving_ProcessPed(thisTask, ped)
        : true;
}

static bool Hook_FightHitPed(void* thisTask, void* attacker, void* victim,
                             void* hitPos, void* hitDir, short nTime)
{
    if (apakahKamuiPhasingAktif() && apakahTargetCJ(victim))
    {
        catatKamuiV3Hit("FightHitPed");
        return false;
    }
    return (Orig_FightHitPed != nullptr)
        ? Orig_FightHitPed(thisTask, attacker, victim, hitPos, hitDir, nTime)
        : false;
}

static bool Hook_BeHitWhileBlocking(void* thisTask, void* ped, void* attacker,
                                    int arg1, int arg2)
{
    if (apakahKamuiPhasingAktif() && apakahTargetCJ(ped))
    {
        catatKamuiV3Hit("BeHitWhileBlocking");
        return false;
    }
    return (Orig_BeHitWhileBlocking != nullptr)
        ? Orig_BeHitWhileBlocking(thisTask, ped, attacker, arg1, arg2)
        : false;
}

// --- ProcessCollisionSectorList tetap diteruskan agar bIsStanding & lantai terjaga ---
static bool Hook_ProcessCollisionSectorList(void* thisPhys, int sectorX, int sectorY)
{
    return (Orig_ProcessCollisionSector != nullptr)
        ? Orig_ProcessCollisionSector(thisPhys, sectorX, sectorY)
        : false;
}

// --- ProcessShiftSectorList: cegah overlap dinding mendorong CJ/kendaraan balik ---
static bool Hook_ProcessShiftSectorList(void* thisPhys, int sectorX, int sectorY)
{
    if (kKamuiSkipProcShift && apakahKamuiAdaAktivitasHook() && apakahTargetKamui(thisPhys))
    {
        catatOverlapVehGrace(thisPhys);
        return false;
    }
    return (Orig_ProcessShiftSector != nullptr)
        ? Orig_ProcessShiftSector(thisPhys, sectorX, sectorY)
        : false;
}

// --- Hybrid Normal-Filter untuk ApplyCollision / ApplyFriction / ApplySoftCollision ---
static bool harusAbaikanKolisiKamui(void* thisPhys, void* otherEnt, const void* colPoint)
{
    if (!apakahKamuiAdaAktivitasHook()) return false;

    bool thisIsCj  = apakahTargetCJ(thisPhys);
    bool otherIsCj = apakahTargetCJ(otherEnt);

    CVector thisVehPos = { 0.0f, 0.0f, 0.0f }, otherVehPos = { 0.0f, 0.0f, 0.0f };
    float   thisVehOff = 1.0f, otherVehOff = 1.0f;
    bool    thisGraceTrk = false, otherGraceTrk = false;
    bool    thisIsVeh  = ambilInfoVehTarget(thisPhys, &thisVehPos, &thisVehOff, &thisGraceTrk);
    bool    otherIsVeh = ambilInfoVehTarget(otherEnt, &otherVehPos, &otherVehOff, &otherGraceTrk);

    bool thisIsTarget  = thisIsCj || thisIsVeh;
    bool otherIsTarget = otherIsCj || otherIsVeh;
    if (!thisIsTarget && !otherIsTarget) return false;

    // Interaksi internal milik sendiri (CJ <-> kendaraan sendiri, truk <-> trailer sendiri) jangan diputus
    if (thisIsTarget && otherIsTarget) return false;

    bool isVehCase    = thisIsVeh || otherIsVeh;
    bool targetIsThis = isVehCase ? thisIsVeh : thisIsCj;
    void* targetEnt   = targetIsThis ? thisPhys : otherEnt;
    void* lawan       = targetIsThis ? otherEnt : thisPhys;
   
 // KAMUI v5: Heli & Plane saat terbang abaikan 100% kolisi gedung/atap/pohon/billboard/aspal
    if (isVehCase && apakahAirVehAktifKamui(targetEnt))
    {
        if ((targetIsThis && thisGraceTrk) || (!targetIsThis && otherGraceTrk))
            catatOverlapVehGrace(targetEnt);
        catatKamuiV3Hit("AirColSkip");
        return true;
    }
    
    if (apakahKendaraanKamui(lawan) || apakahPedKamui(lawan))
    {
        if (isVehCase && ((targetIsThis && thisGraceTrk) || (!targetIsThis && otherGraceTrk)))
            catatOverlapVehGrace(targetEnt);
        return true;
    }

    if (isVehCase && apakahObjekKamui(lawan))
    {
        if ((targetIsThis && thisGraceTrk) || (!targetIsThis && otherGraceTrk))
            catatOverlapVehGrace(targetEnt);
        return true;
    }

    if (colPoint == nullptr) return false;
    const CColPoint* cp = static_cast<const CColPoint*>(colPoint);

    if (isVehCase)
    {
        CVector livePos = { 0.0f, 0.0f, 0.0f };
        const CVector& refPos = bacaPosisiEntityAman(targetEnt, &livePos)
            ? livePos
            : (targetIsThis ? thisVehPos : otherVehPos);
        float vOff = targetIsThis ? thisVehOff : otherVehOff;
        if (!apakahKoordValidKamui(refPos)) return false;

        bool abaikan = !apakahKontakLantaiKendaraan(cp, refPos, vOff, targetIsThis);
        if (abaikan && ((targetIsThis && thisGraceTrk) || (!targetIsThis && otherGraceTrk)))
            catatOverlapVehGrace(targetEnt);
        return abaikan;
    }

    if (gFnFindPlayerCoors == nullptr) return false;
    CVector cjPos = gFnFindPlayerCoors(0);
    if (!std::isfinite(cjPos.z)) return false;
    return !apakahKontakLantaiWalkable(cp, cjPos, targetIsThis);
}

static bool Hook_ApplyCollisionEnt(void* thisPhys, void* otherEnt, void* colPoint, float* impulse)
{
    if (harusAbaikanKolisiKamui(thisPhys, otherEnt, colPoint)) return false;
    return (Orig_ApplyCollisionEnt != nullptr)
        ? Orig_ApplyCollisionEnt(thisPhys, otherEnt, colPoint, impulse)
        : false;
}

static bool Hook_ApplyCollisionPhys(void* thisPhys, void* otherPhys, void* colPoint, float* f1, float* f2)
{
    if (harusAbaikanKolisiKamui(thisPhys, otherPhys, colPoint)) return false;
    return (Orig_ApplyCollisionPhys != nullptr)
        ? Orig_ApplyCollisionPhys(thisPhys, otherPhys, colPoint, f1, f2)
        : false;
}

static bool Hook_ApplyCollisionAlt(void* thisPhys, void* otherEnt, void* colPoint,
                                   float* impulse, CVector* moveSpeed, CVector* turnSpeed)
{
    if (harusAbaikanKolisiKamui(thisPhys, otherEnt, colPoint)) return false;
    return (Orig_ApplyCollisionAlt != nullptr)
        ? Orig_ApplyCollisionAlt(thisPhys, otherEnt, colPoint, impulse, moveSpeed, turnSpeed)
        : false;
}

static void Hook_ApplyGravity(void* thisPhys)
{
    if (thisPhys != nullptr && apakahKamuiAdaAktivitasHook())
    {
        if (apakahKamuiPhasingAktif())
        {
            if (!gKamuiInVehicle.load() && gKamuiHoldGround.load() && thisPhys == ambilCJAktifKamui())
                return;
            if (gKamuiHoldGround.load() && thisPhys == gKamuiVehiclePtr.load())
                return;
            if (gKamuiTrlHoldGround.load() && thisPhys == gKamuiTrailerPtr.load())
                return;
        }
        if (gKamuiExitVehGrace.load() > 0)
        {
            if (gKamuiExitVehHoldGround.load() && thisPhys == gKamuiExitVehPtr.load())
                return;
            if (gKamuiExitTrlHoldGround.load() && thisPhys == gKamuiExitTrlPtr.load())
                return;
        }
    }
    if (Orig_ApplyGravity != nullptr) Orig_ApplyGravity(thisPhys);
}

static bool Hook_PositionPedOutOfCollision(void* thisPed)
{
    if (apakahKamuiPhasingAktif() && !gKamuiInVehicle.load() && apakahTargetCJ(thisPed))
    {
        return false;
    }
    return (Orig_PositionPedOutOfCollision != nullptr)
        ? Orig_PositionPedOutOfCollision(thisPed)
        : false;
}

static bool Hook_ApplyFrictionEnt(void* thisPhys, float fSpringForce, void* colPoint)
{
    if (harusAbaikanKolisiKamui(thisPhys, nullptr, colPoint))
        return false;
    return (Orig_ApplyFrictionEnt != nullptr)
        ? Orig_ApplyFrictionEnt(thisPhys, fSpringForce, colPoint)
        : false;
}

static bool Hook_ApplyFrictionPhys(void* thisPhys, void* otherPhys, float fSpringForce, void* colPoint)
{
    if (harusAbaikanKolisiKamui(thisPhys, otherPhys, colPoint))
        return false;
    return (Orig_ApplyFrictionPhys != nullptr)
        ? Orig_ApplyFrictionPhys(thisPhys, otherPhys, fSpringForce, colPoint)
        : false;
}

static bool Hook_ApplySoftColEnt(void* thisPhys, void* otherEnt, void* colPoint, float* f)
{
    if (harusAbaikanKolisiKamui(thisPhys, otherEnt, colPoint))
        return false;
    return (Orig_ApplySoftColEnt != nullptr)
        ? Orig_ApplySoftColEnt(thisPhys, otherEnt, colPoint, f)
        : false;
}

static bool Hook_ApplySoftColPhys(void* thisPhys, void* otherPhys, void* colPoint, float* f1, float* f2)
{
    if (harusAbaikanKolisiKamui(thisPhys, otherPhys, colPoint))
        return false;
    return (Orig_ApplySoftColPhys != nullptr)
        ? Orig_ApplySoftColPhys(thisPhys, otherPhys, colPoint, f1, f2)
        : false;
}

static bool Hook_ProcessShift(void* thisPhys)
{
    if (kKamuiSkipProcShift && apakahKamuiAdaAktivitasHook() && apakahTargetKamui(thisPhys))
    {
        catatOverlapVehGrace(thisPhys);
        return false;
    }
    return (Orig_ProcessShift != nullptr)
        ? Orig_ProcessShift(thisPhys)
        : false;
}

static bool Hook_PosPedOutOfColVeh(void* thisPed, int idx, void* veh, bool bFlag)
{
    if (apakahKamuiPhasingAktif() && !gKamuiInVehicle.load() && apakahTargetCJ(thisPed))
    {
        return false;
    }
    return (Orig_PosPedOutOfColVeh != nullptr)
        ? Orig_PosPedOutOfColVeh(thisPed, idx, veh, bFlag)
        : false;
}

// Hentikan pose jatuh (CTaskSimpleFall) hanya saat CJ ditahan di lantai virtual/void
static bool Hook_TaskFall_ProcessPed(void* thisTask, void* ped)
{
    if (gKamuiActive.load() && !gKamuiInVehicle.load() && gKamuiHoldGround.load() &&
        ped != nullptr && ped == ambilCJAktifKamui())
    {
        return true;
    }
    return (Orig_TaskFall_ProcessPed != nullptr)
        ? Orig_TaskFall_ProcessPed(thisTask, ped)
        : false;
}

// --- Hybrid Filter Terpadu pada ProcessEntityCollision (CJ + Semua Kelas Kendaraan + Trailer) ---
static int tanganiEntityProcessCol(FnEntityProcessCollision origFn, void* self, void* other, CColPoint* colPoints)
{
    if (origFn == nullptr) return 0;

    if (apakahKamuiAdaAktivitasHook())
    {
        bool selfIsCj  = apakahTargetCJ(self);
        bool otherIsCj = apakahTargetCJ(other);

        CVector selfVehPos = { 0.0f, 0.0f, 0.0f }, otherVehPos = { 0.0f, 0.0f, 0.0f };
        float   selfVehOff = 1.0f, otherVehOff = 1.0f;
        bool    selfGraceTrk = false, otherGraceTrk = false;
        bool    selfIsVeh  = ambilInfoVehTarget(self, &selfVehPos, &selfVehOff, &selfGraceTrk);
        bool    otherIsVeh = ambilInfoVehTarget(other, &otherVehPos, &otherVehOff, &otherGraceTrk);

        bool selfIsTarget  = selfIsCj || selfIsVeh;
        bool otherIsTarget = otherIsCj || otherIsVeh;

        // Jika dua-duanya target sendiri (mis. CJ <-> kendaraan sendiri, truk <-> trailer sendiri): teruskan normal
        if (selfIsTarget != otherIsTarget)
        {
            bool isVehCase    = selfIsVeh || otherIsVeh;
            bool targetIsSelf = isVehCase ? selfIsVeh : selfIsCj;
            void* targetEnt   = targetIsSelf ? self : other;
            void* lawan       = targetIsSelf ? other : self;

            // KAMUI v5: Heli & Plane saat air-phasing tidak memproses kolisi sama sekali (atap/pohon/tanah ikut tembus)
            if (isVehCase && apakahAirVehAktifKamui(targetEnt))
            {
                if ((targetIsSelf && selfGraceTrk) || (!targetIsSelf && otherGraceTrk))
                    catatOverlapVehGrace(targetEnt);
                catatKamuiV3Hit("AirColSkip");
                return 0;
            }
            
            if (apakahPedKamui(lawan) || apakahKendaraanKamui(lawan))
            {
                if (isVehCase && ((targetIsSelf && selfGraceTrk) || (!targetIsSelf && otherGraceTrk)))
                    catatOverlapVehGrace(targetEnt);
                return 0;
            }

            if (isVehCase && apakahObjekKamui(lawan))
            {
                if ((targetIsSelf && selfGraceTrk) || (!targetIsSelf && otherGraceTrk))
                    catatOverlapVehGrace(targetEnt);
                return 0;
            }

            int count = origFn(self, other, colPoints);
            if (count <= 0 || colPoints == nullptr) return count;

            CVector livePos = { 0.0f, 0.0f, 0.0f };
            const CVector& vehRef = isVehCase
                ? (bacaPosisiEntityAman(targetEnt, &livePos) ? livePos : (targetIsSelf ? selfVehPos : otherVehPos))
                : selfVehPos;

            int kept = isVehCase
                ? filterWallColPointsVeh(vehRef,
                                         targetIsSelf ? selfVehOff : otherVehOff,
                                         colPoints, count, targetIsSelf)
                : filterWallColPoints(targetEnt, colPoints, count, targetIsSelf);

            if (kept < count && isVehCase &&
                ((targetIsSelf && selfGraceTrk) || (!targetIsSelf && otherGraceTrk)))
            {
                catatOverlapVehGrace(targetEnt);
            }
            return kept;
        }
    }
    return origFn(self, other, colPoints);
}

static int Hook_PedProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_PedProcessEntCol, self, other, cp);
}
static int Hook_PhysProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_PhysProcessEntCol, self, other, cp);
}
static int Hook_AutoProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_AutoProcessEntCol, self, other, cp);
}
static int Hook_BikeProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_BikeProcessEntCol, self, other, cp);
}
static int Hook_MonsterProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_MonsterProcessEntCol, self, other, cp);
}
static int Hook_TrailerProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_TrailerProcessEntCol, self, other, cp);
}
static int Hook_VehProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_VehProcessEntCol, self, other, cp);
}
static int Hook_BoatProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_BoatProcessEntCol, self, other, cp);
}
static int Hook_HeliProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_HeliProcessEntCol, self, other, cp);
}
static int Hook_PlaneProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_PlaneProcessEntCol, self, other, cp);
}
static int Hook_BmxProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_BmxProcessEntCol, self, other, cp);
}
static int Hook_QuadProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_QuadProcessEntCol, self, other, cp);
}
static int Hook_TrainProcessEntCol(void* self, void* other, CColPoint* cp)
{
    return tanganiEntityProcessCol(Orig_TrainProcessEntCol, self, other, cp);
}

// === KAMUI v5: Hook CPlane Damage, ReduceVehicleDamage, ControlColCheck, MovingCol, Explosion ===
static void Hook_PlaneVehicleDamage(void* thisVeh, float intensity, std::uint16_t component,
                                    void* damager, CVector* colCoors, CVector* colDir, int weaponType)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("PlaneVehDmg");
        return;
    }
    if (Orig_PlaneVehicleDamage != nullptr)
        Orig_PlaneVehicleDamage(thisVeh, intensity, component, damager, colCoors, colDir, weaponType);
}

static void Hook_ReduceVehicleDamage(void* thisVeh, float* damage)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        if (damage != nullptr) *damage = 0.0f;
        catatKamuiV3Hit("ReduceVehDmg");
        return;
    }
    if (Orig_ReduceVehicleDamage != nullptr)
        Orig_ReduceVehicleDamage(thisVeh, damage);
}

static void Hook_AutoProcCtrlColCheck(void* thisVeh, bool applySpeed)
{
    if (apakahAirVehAktifKamui(thisVeh))
    {
        catatOverlapVehGrace(thisVeh);
        catatKamuiV3Hit("CtrlColCheck");
        return;
    }
    if (Orig_AutoProcCtrlColCheck != nullptr)
        Orig_AutoProcCtrlColCheck(thisVeh, applySpeed);
}

static void Hook_VehProcCtrlColCheck(void* thisVeh, bool applySpeed)
{
    if (apakahAirVehAktifKamui(thisVeh))
    {
        catatOverlapVehGrace(thisVeh);
        catatKamuiV3Hit("CtrlColCheck");
        return;
    }
    if (Orig_VehProcCtrlColCheck != nullptr)
        Orig_VehProcCtrlColCheck(thisVeh, applySpeed);
}

static void Hook_BikeProcCtrlColCheck(void* thisVeh, bool applySpeed)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh) && !apakahAirVehAktifKamui(thisVeh))
    {
        // Untuk motor/darat tetap diteruskan bila tidak air-phasing agar roda & lantai tetap normal
        if (Orig_BikeProcCtrlColCheck != nullptr)
            Orig_BikeProcCtrlColCheck(thisVeh, applySpeed);
        return;
    }
    if (Orig_BikeProcCtrlColCheck != nullptr)
        Orig_BikeProcCtrlColCheck(thisVeh, applySpeed);
}

static void Hook_AutoUpdateMovingCol(void* thisVeh, float angle)
{
    if (apakahAirVehAktifKamui(thisVeh))
    {
        catatOverlapVehGrace(thisVeh);
        catatKamuiV3Hit("UpdMovCol");
        return;
    }
    if (Orig_AutoUpdateMovingCol != nullptr)
        Orig_AutoUpdateMovingCol(thisVeh, angle);
}

static void Hook_VehAddMovingColSpeed(void* thisVeh, CVector* outSpeed)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("AddMovColSpd");
        return;
    }
    if (Orig_VehAddMovingColSpeed != nullptr)
        Orig_VehAddMovingColSpeed(thisVeh, outSpeed);
}

static void Hook_AutoAddMovingColSpeed(void* thisVeh, CVector* outSpeed)
{
    if (apakahKamuiAdaAktivitasHook() && apakahTargetVehAktif(thisVeh))
    {
        catatKamuiV3Hit("AddMovColSpd");
        return;
    }
    if (Orig_AutoAddMovingColSpeed != nullptr)
        Orig_AutoAddMovingColSpeed(thisVeh, outSpeed);
}

static bool Hook_AddExplosion(void* victim, void* creator, int explosionType,
                              CVector pos, std::uint32_t time, std::uint8_t bMakeSound,
                              float camShake, std::uint8_t bNoDamage)
{
    if (apakahKamuiAdaAktivitasHook())
    {
        void* activeVeh = gKamuiVehiclePtr.load();
        bool kenaTarget = apakahTargetKamui(victim) ||
                          (activeVeh != nullptr && (victim == activeVeh || creator == activeVeh));
        if (kenaTarget)
        {
            catatKamuiV3Hit("AddExplosion");
            return false;
        }
    }
    return (Orig_AddExplosion != nullptr)
        ? Orig_AddExplosion(victim, creator, explosionType, pos, time, bMakeSound, camShake, bNoDamage)
        : false;
}

static int scanKamuiV3SymCallback(struct dl_phdr_info* info, size_t, void*)
{
    if (info == nullptr || info->dlpi_name == nullptr) return 0;
    if (std::strstr(info->dlpi_name, "libGTASA.so") == nullptr) return 0;
    if (info->dlpi_phdr == nullptr || info->dlpi_phnum == 0) return 1;

    struct RentangMem { std::uintptr_t awal; std::uintptr_t akhir; };
    RentangMem seg[16] = {};
    int jmlSeg = 0;
    std::uintptr_t baseAddr = static_cast<std::uintptr_t>(info->dlpi_addr);
    std::uintptr_t dynAddr  = 0;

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

    if (dynAddr == 0 || !dalamRentang(dynAddr, sizeof(ElfW(Dyn)))) return 1;

    std::uintptr_t symtabRaw = 0, strtabRaw = 0, hashRaw = 0, gnuHashRaw = 0;
    std::size_t strSz = 0;
    const ElfW(Dyn)* dyn = reinterpret_cast<const ElfW(Dyn)*>(dynAddr);
    for (std::size_t k = 0; k < 256; ++k)
    {
        if (!dalamRentang(dynAddr + k * sizeof(ElfW(Dyn)), sizeof(ElfW(Dyn)))) break;
        if (dyn[k].d_tag == DT_NULL) break;
        switch (dyn[k].d_tag)
        {
            case DT_SYMTAB:   symtabRaw  = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_STRTAB:   strtabRaw  = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_STRSZ:    strSz      = static_cast<std::size_t>(dyn[k].d_un.d_val);    break;
            case DT_HASH:     hashRaw    = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            case DT_GNU_HASH: gnuHashRaw = static_cast<std::uintptr_t>(dyn[k].d_un.d_ptr); break;
            default: break;
        }
    }

    std::uintptr_t symtabAddr  = fixAddr(symtabRaw);
    std::uintptr_t strtabAddr  = fixAddr(strtabRaw);
    std::uintptr_t hashAddr    = fixAddr(hashRaw);
    std::uintptr_t gnuHashAddr = fixAddr(gnuHashRaw);
    if (symtabAddr == 0 || strtabAddr == 0 || strSz == 0) return 1;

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
    if (jmlSym == 0 || jmlSym > 200000u) return 1;

    const char* kCari[] = {
        "FightHitPed", "BeHitWhileBlocking", "CTaskSimpleBeHit",
        "DoBulletImpact", "FightStrike", "ProcessLineOfSight", "Climb",
        "CMonsterTruck", "CTrailer", "CQuadBike",
        "CBoat", "CHeli", "CPlane", "CBmx", "CTrain", "BlowUp", "ReduceVehicleDamage", "ProcessControlCollisionCheck", "UpdateMovingCollision", "AddMovingCollisionSpeed", "ProcessFlying"
    };
    const int kJumlahCari = static_cast<int>(sizeof(kCari) / sizeof(kCari[0]));
    int dicetak = 0;
    for (std::uint32_t i = 0; i < jmlSym && dicetak < 260; ++i)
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

        for (int k = 0; k < kJumlahCari; ++k)
        {
            if (std::strstr(nama, kCari[k]) != nullptr)
            {
                if (k >= 7 && std::strstr(nama, "ProcessEntityCollision") == nullptr &&
                    std::strstr(nama, "_ZTV") == nullptr &&
                    std::strstr(nama, "VehicleDamage") == nullptr)
                {
                    continue;
                }
                char buf[320];
                std::snprintf(buf, sizeof(buf), "KAMUI_V4_SYM %s", nama);
                tulisLogTombol(buf);
                ++dicetak;
                break;
            }
        }
    }
    return 1;
}

template <typename TFn>
static bool pasangSatuHookKamui(void* handle, const char* label,
                                const char* const* kandidat, int jumlah,
                                TFn fungsiHook, TFn* outOrig)
{
    std::uintptr_t addr = 0;
    const char* cocok = nullptr;
    for (int i = 0; i < jumlah; ++i)
    {
        addr = cariSimbolGTASA(handle, kandidat[i]);
        if (addr != 0) { cocok = kandidat[i]; break; }
    }
    if (addr == 0)
    {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "KAMUI_HOOK [NO ] %s", label);
        tulisLogTombol(buf);
        return false;
    }

    bool ok = aml->Hook(
        reinterpret_cast<void*>(addr),
        reinterpret_cast<void*>(fungsiHook),
        reinterpret_cast<void**>(outOrig)
    );
    if (ok && outOrig != nullptr && *outOrig != nullptr)
    {
        char buf[220];
        std::snprintf(buf, sizeof(buf), "KAMUI_HOOK [OK ] %s -> %s", label, cocok);
        tulisLogTombol(buf);
        return true;
    }
    if (outOrig != nullptr) *outOrig = nullptr;
    char buf[220];
    std::snprintf(buf, sizeof(buf), "KAMUI_HOOK [ERR] %s -> %s", label, cocok);
    tulisLogTombol(buf);
    return false;
}

static void pasangSemuaHookKamui(void* handle)
{
    const char* sDmg[] = {
        "_ZN7CWeapon19GenerateDamageEventEP4CPedP7CEntity11eWeaponTypei14ePedPieceTypesi",
        "_ZN7CWeapon19GenerateDamageEventEP4CPedP7CEntity11eWeaponTypej14ePedPieceTypesi"
    };
    const char* sCanDmg[]  = { "_ZN9CPhysical20CanPhysicalBeDamagedE11eWeaponTypePh" };
    const char* sSector[]  = { "_ZN9CPhysical26ProcessCollisionSectorListEii" };
    const char* sShift[]   = { "_ZN9CPhysical22ProcessShiftSectorListEii" };
    const char* sColEnt[]  = { "_ZN9CPhysical14ApplyCollisionEP7CEntityR9CColPointRf" };
    const char* sColPhys[] = { "_ZN9CPhysical14ApplyCollisionEPS_R9CColPointRfS3_" };
    const char* sColAlt[]  = { "_ZN9CPhysical17ApplyCollisionAltEP7CEntityR9CColPointRfR7CVectorS6_" };
    const char* sGrav[]    = { "_ZN9CPhysical12ApplyGravityEv" };
    const char* sPedOut[]  = { "_ZN4CPed28PositionAnyPedOutOfCollisionEv" };
    const char* sPedCol[]  = { "_ZN4CPed22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sPhysCol[] = { "_ZN9CPhysical22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sAutoCol[] = { "_ZN11CAutomobile22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sBikeCol[] = { "_ZN5CBike22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sMonCol[]  = { "_ZN13CMonsterTruck22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sTrlCol[]  = { "_ZN8CTrailer22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sVehCol[]  = { "_ZN8CVehicle22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sBoatCol[] = { "_ZN5CBoat22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sHeliCol[] = { "_ZN5CHeli22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sPlnCol[]  = { "_ZN6CPlane22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sBmxCol[]  = { "_ZN4CBmx22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sQuadCol[] = { "_ZN9CQuadBike22ProcessEntityCollisionEP7CEntityP9CColPoint" };
    const char* sTrnCol[]  = { "_ZN6CTrain22ProcessEntityCollisionEP7CEntityP9CColPoint" };

    // Kamui v3: Anti-Hit-Reaction & Efek Tembakan Tembus
    const char* sBulletImp[] = {
        "_ZN7CWeapon14DoBulletImpactEP7CEntityS1_P7CVectorS3_P9CColPointi",
        "_ZN7CWeapon14DoBulletImpactEP7CEntityS1_PK7CVectorS4_P9CColPointi",
        "_ZN7CWeapon14DoBulletImpactEP7CEntityS1_P7CVectorS3_P9CColPointj"
    };
    const char* sBeHit[]       = { "_ZN16CTaskSimpleBeHit10ProcessPedEP4CPed" };
    const char* sBeHitMoving[] = { "_ZN27CTaskSimpleBeHitWhileMoving10ProcessPedEP4CPed" };
    const char* sFightHitPed[] = {
        "_ZN16CTaskSimpleFight11FightHitPedEP4CPedS1_R7CVectorS3_s",
        "_ZN16CTaskSimpleFight11FightHitPedEP4CPedS1_P7CVectorS3_s",
        "_ZN16CTaskSimpleFight11FightHitPedEP4CPedS1_R7CVectorS3_i"
    };
    const char* sBeHitBlk[] = {
        "_ZN16CTaskSimpleFight18BeHitWhileBlockingEP4CPedS1_cc",
        "_ZN16CTaskSimpleFight18BeHitWhileBlockingEP4CPedS1_aa",
        "_ZN16CTaskSimpleFight18BeHitWhileBlockingEP4CPedS1_hh",
        "_ZN16CTaskSimpleFight18BeHitWhileBlockingEP4CPedS1_ii"
    };
    const char* sFricEnt[]   = { "_ZN9CPhysical13ApplyFrictionEfR9CColPoint" };
    const char* sFricPhys[]  = { "_ZN9CPhysical13ApplyFrictionEPS_fR9CColPoint" };
    const char* sSoftEnt[]   = { "_ZN9CPhysical18ApplySoftCollisionEP7CEntityR9CColPointRf" };
    const char* sSoftPhys[]  = { "_ZN9CPhysical18ApplySoftCollisionEPS_R9CColPointRfS3_" };
    const char* sProcShift[] = { "_ZN9CPhysical12ProcessShiftEv" };
    const char* sPedOutVeh[] = { "_ZN4CPed25PositionPedOutOfCollisionEiP8CVehicleb" };
    const char* sTaskFall[]  = { "_ZN15CTaskSimpleFall10ProcessPedEP4CPed" };

    // Kamui v4 Kendaraan: Anti-Damage, Anti-KnockOff, Anti-KillPed, Anti-Blade
    const char* sCanVehDmg[]  = { "_ZN8CVehicle19CanVehicleBeDamagedEP7CEntity11eWeaponTypePh" };
    const char* sVehInflict[] = { "_ZN8CVehicle13InflictDamageEP7CEntity11eWeaponTypef7CVector" };
    const char* sAutoDmg[]    = { "_ZN11CAutomobile13VehicleDamageEftP7CEntityP7CVectorS3_11eWeaponType" };
    const char* sBikeDmg[]    = { "_ZN5CBike13VehicleDamageEftP7CEntityP7CVectorS3_11eWeaponType" };
    const char* sVehDmg[]     = { "_ZN8CVehicle13VehicleDamageEftP7CEntityP7CVectorS3_11eWeaponType" };
    const char* sKnockOff[]   = { "_ZN5CBike19DamageKnockOffRiderEP8CVehicleftP7CEntityR7CVectorS5_" };
    const char* sKillPedCar[] = { "_ZN4CPed14KillPedWithCarEP8CVehiclefb" };
    const char* sFightHitCar[]= { "_ZN16CTaskSimpleFight11FightHitCarEP4CPedP8CVehicleR7CVectorS5_sh" };
    const char* sBladeCol[]   = { "_ZN8CVehicle16DoBladeCollisionE7CVectorR7CMatrixsff" };

    pasangSatuHookKamui(handle, "ApplyFriction(Ent)",  sFricEnt,   1, Hook_ApplyFrictionEnt,    &Orig_ApplyFrictionEnt);
    pasangSatuHookKamui(handle, "ApplyFriction(Phys)", sFricPhys,  1, Hook_ApplyFrictionPhys,   &Orig_ApplyFrictionPhys);
    pasangSatuHookKamui(handle, "ApplySoftCol(Ent)",   sSoftEnt,   1, Hook_ApplySoftColEnt,     &Orig_ApplySoftColEnt);
    pasangSatuHookKamui(handle, "ApplySoftCol(Phys)",  sSoftPhys,  1, Hook_ApplySoftColPhys,    &Orig_ApplySoftColPhys);
    pasangSatuHookKamui(handle, "ProcessShift",        sProcShift, 1, Hook_ProcessShift,        &Orig_ProcessShift);
    pasangSatuHookKamui(handle, "PosPedOutOfCol(Veh)", sPedOutVeh, 1, Hook_PosPedOutOfColVeh,   &Orig_PosPedOutOfColVeh);
    pasangSatuHookKamui(handle, "TaskFallProcPed",     sTaskFall,  1, Hook_TaskFall_ProcessPed, &Orig_TaskFall_ProcessPed);

    dl_iterate_phdr(scanKamuiV3SymCallback, nullptr);

    pasangSatuHookKamui(handle, "GenerateDamageEvent",  sDmg,         2, Hook_GenerateDamageEvent,        &Orig_GenerateDamageEvent);
    pasangSatuHookKamui(handle, "CanPhysicalBeDamaged", sCanDmg,      1, Hook_CanPhysicalBeDamaged,       &Orig_CanPhysicalBeDamaged);
    pasangSatuHookKamui(handle, "CanVehBeDamaged",      sCanVehDmg,   1, Hook_CanVehicleBeDamaged,        &Orig_CanVehicleBeDamaged);
    pasangSatuHookKamui(handle, "VehInflictDamage",     sVehInflict,  1, Hook_VehicleInflictDamage,       &Orig_VehicleInflictDamage);
    pasangSatuHookKamui(handle, "AutoVehDamage",        sAutoDmg,     1, Hook_AutoVehicleDamage,          &Orig_AutoVehicleDamage);
    pasangSatuHookKamui(handle, "BikeVehDamage",        sBikeDmg,     1, Hook_BikeVehicleDamage,          &Orig_BikeVehicleDamage);
    pasangSatuHookKamui(handle, "VehBaseDamage",        sVehDmg,      1, Hook_VehVehicleDamage,           &Orig_VehVehicleDamage);
    pasangSatuHookKamui(handle, "DamageKnockOff",       sKnockOff,    1, Hook_DamageKnockOffRider,        &Orig_DamageKnockOffRider);
    pasangSatuHookKamui(handle, "KillPedWithCar",       sKillPedCar,  1, Hook_KillPedWithCar,             &Orig_KillPedWithCar);
    pasangSatuHookKamui(handle, "FightHitCar",          sFightHitCar, 1, Hook_FightHitCar,                &Orig_FightHitCar);
    pasangSatuHookKamui(handle, "DoBladeCollision",     sBladeCol,    1, Hook_DoBladeCollision,           &Orig_DoBladeCollision);

      // Kamui v5: CPlane Damage + ReduceDamage + Air-Phasing Control Checks + MovingColSpeed + Explosion
    const char* sPlaneDmg[]      = { "_ZN6CPlane13VehicleDamageEftP7CEntityP7CVectorS3_11eWeaponType" };
    const char* sReduceVehDmg[]  = { "_ZN8CVehicle19ReduceVehicleDamageERf" };
    const char* sAutoCtrlCol[]   = { "_ZN11CAutomobile28ProcessControlCollisionCheckEb" };
    const char* sVehCtrlCol[]    = { "_ZN8CVehicle28ProcessControlCollisionCheckEb" };
    const char* sBikeCtrlCol[]   = { "_ZN5CBike28ProcessControlCollisionCheckEb" };
    const char* sAutoUpdMovCol[] = { "_ZN11CAutomobile21UpdateMovingCollisionEf" };
    const char* sVehAddMovSpd[]  = { "_ZN8CVehicle23AddMovingCollisionSpeedER7CVector" };
    const char* sAutoAddMovSpd[] = { "_ZN11CAutomobile23AddMovingCollisionSpeedER7CVector" };
    const char* sAddExpl[]       = { "_ZN10CExplosion12AddExplosionEP7CEntityS1_14eExplosionType7CVectorjhfh" };

    pasangSatuHookKamui(handle, "PlaneVehDamage",    sPlaneDmg,      1, Hook_PlaneVehicleDamage,    &Orig_PlaneVehicleDamage);
    pasangSatuHookKamui(handle, "ReduceVehDamage",   sReduceVehDmg,  1, Hook_ReduceVehicleDamage,   &Orig_ReduceVehicleDamage);
    pasangSatuHookKamui(handle, "AutoCtrlColCheck",  sAutoCtrlCol,   1, Hook_AutoProcCtrlColCheck,  &Orig_AutoProcCtrlColCheck);
    pasangSatuHookKamui(handle, "VehCtrlColCheck",   sVehCtrlCol,    1, Hook_VehProcCtrlColCheck,   &Orig_VehProcCtrlColCheck);
    pasangSatuHookKamui(handle, "BikeCtrlColCheck",  sBikeCtrlCol,   1, Hook_BikeProcCtrlColCheck,  &Orig_BikeProcCtrlColCheck);
    pasangSatuHookKamui(handle, "AutoUpdMovCol",     sAutoUpdMovCol, 1, Hook_AutoUpdateMovingCol,   &Orig_AutoUpdateMovingCol);
    pasangSatuHookKamui(handle, "VehAddMovColSpd",   sVehAddMovSpd,  1, Hook_VehAddMovingColSpeed,  &Orig_VehAddMovingColSpeed);
    pasangSatuHookKamui(handle, "AutoAddMovColSpd",  sAutoAddMovSpd, 1, Hook_AutoAddMovingColSpeed, &Orig_AutoAddMovingColSpeed);
    pasangSatuHookKamui(handle, "AddExplosion",      sAddExpl,       1, Hook_AddExplosion,          &Orig_AddExplosion);

    pasangSatuHookKamui(handle, "DoBulletImpact",       sBulletImp,   3, Hook_DoBulletImpact,             &Orig_DoBulletImpact);
    pasangSatuHookKamui(handle, "TaskBeHitProcPed",     sBeHit,       1, Hook_TaskBeHit_ProcessPed,       &Orig_TaskBeHit_ProcessPed);
    pasangSatuHookKamui(handle, "TaskBeHitMovProcPed",  sBeHitMoving, 1, Hook_TaskBeHitMoving_ProcessPed, &Orig_TaskBeHitMoving_ProcessPed);
    pasangSatuHookKamui(handle, "FightHitPed",          sFightHitPed, 3, Hook_FightHitPed,                &Orig_FightHitPed);
    pasangSatuHookKamui(handle, "BeHitWhileBlocking",   sBeHitBlk,    4, Hook_BeHitWhileBlocking,         &Orig_BeHitWhileBlocking);
    pasangSatuHookKamui(handle, "ProcessColSectorList", sSector,      1, Hook_ProcessCollisionSectorList, &Orig_ProcessCollisionSector);
    pasangSatuHookKamui(handle, "ProcessShiftSecList",  sShift,       1, Hook_ProcessShiftSectorList,     &Orig_ProcessShiftSector);
    pasangSatuHookKamui(handle, "ApplyCollision(Ent)",  sColEnt,      1, Hook_ApplyCollisionEnt,          &Orig_ApplyCollisionEnt);
    pasangSatuHookKamui(handle, "ApplyCollision(Phys)", sColPhys,     1, Hook_ApplyCollisionPhys,         &Orig_ApplyCollisionPhys);
    pasangSatuHookKamui(handle, "ApplyCollisionAlt",    sColAlt,      1, Hook_ApplyCollisionAlt,          &Orig_ApplyCollisionAlt);
    pasangSatuHookKamui(handle, "ApplyGravity",         sGrav,        1, Hook_ApplyGravity,               &Orig_ApplyGravity);
    pasangSatuHookKamui(handle, "PosPedOutOfCol",       sPedOut,      1, Hook_PositionPedOutOfCollision,  &Orig_PositionPedOutOfCollision);
    pasangSatuHookKamui(handle, "PedProcEntCol",        sPedCol,      1, Hook_PedProcessEntCol,           &Orig_PedProcessEntCol);
    pasangSatuHookKamui(handle, "PhysProcEntCol",       sPhysCol,     1, Hook_PhysProcessEntCol,          &Orig_PhysProcessEntCol);
    pasangSatuHookKamui(handle, "AutoProcEntCol",       sAutoCol,     1, Hook_AutoProcessEntCol,          &Orig_AutoProcessEntCol);
    pasangSatuHookKamui(handle, "BikeProcEntCol",       sBikeCol,     1, Hook_BikeProcessEntCol,          &Orig_BikeProcessEntCol);
    pasangSatuHookKamui(handle, "MonsterProcEntCol",    sMonCol,      1, Hook_MonsterProcessEntCol,       &Orig_MonsterProcessEntCol);
    pasangSatuHookKamui(handle, "TrailerProcEntCol",    sTrlCol,      1, Hook_TrailerProcessEntCol,       &Orig_TrailerProcessEntCol);
    pasangSatuHookKamui(handle, "VehProcEntCol",        sVehCol,      1, Hook_VehProcessEntCol,           &Orig_VehProcessEntCol);
    pasangSatuHookKamui(handle, "BoatProcEntCol",       sBoatCol,     1, Hook_BoatProcessEntCol,          &Orig_BoatProcessEntCol);
    pasangSatuHookKamui(handle, "HeliProcEntCol",       sHeliCol,     1, Hook_HeliProcessEntCol,          &Orig_HeliProcessEntCol);
    pasangSatuHookKamui(handle, "PlaneProcEntCol",      sPlnCol,      1, Hook_PlaneProcessEntCol,         &Orig_PlaneProcessEntCol);
    pasangSatuHookKamui(handle, "BmxProcEntCol",        sBmxCol,      1, Hook_BmxProcessEntCol,           &Orig_BmxProcessEntCol);
    pasangSatuHookKamui(handle, "QuadProcEntCol",       sQuadCol,     1, Hook_QuadProcessEntCol,          &Orig_QuadProcessEntCol);
    pasangSatuHookKamui(handle, "TrainProcEntCol",      sTrnCol,      1, Hook_TrainProcessEntCol,         &Orig_TrainProcessEntCol);
}

static void* ambilClumpCJAman(void* cj, bool catatLog)
{
    if (cj == nullptr) return nullptr;

    std::uintptr_t clumpAddr = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(cj) + 0x20, &clumpAddr, sizeof(clumpAddr)))
    {
        if (catatLog) tulisLogTombol("ANIM_SKIP: gagal baca cj+0x20");
        return nullptr;
    }

    unsigned char hdr[4] = {};
    if ((clumpAddr & 7u) != 0 ||
        (clumpAddr & 0x00FFFFFFFFFFFFFFULL) <= 0x10000ULL ||
        !bacaMemAman(clumpAddr, hdr, sizeof(hdr)) ||
        hdr[0] != 2 || hdr[1] != 0)
    {
        if (catatLog) tulisLogTombol("ANIM_SKIP: pointer cj+0x20 bukan RpClump valid");
        return nullptr;
    }

    void* clump = reinterpret_cast<void*>(clumpAddr);
    if (gFnRpAnimClumpIsInit != nullptr && gFnRpAnimClumpIsInit(clump) == 0)
    {
        if (catatLog) tulisLogTombol("ANIM_SKIP: RpClump belum terinisialisasi");
        return nullptr;
    }
    return clump;
}

static float gAnimFadeDelta = -6.0f;

static void mainkanAnimJikaJalanKaki(void* cj, const char* namaBlok, const char* namaAnim,
                                     double durTahanOverride = 0.0, float fadeDelta = -6.0f)

{
    if (cj == nullptr || namaBlok == nullptr || namaAnim == nullptr) return;
    if (gFnGetAnimBlock == nullptr || gFnGetAnimFromBlock == nullptr || gFnBlendAnimHier == nullptr)
        return;

    void* veh = (gFnFindPlayerVehicle != nullptr)
        ? gFnFindPlayerVehicle(0, false)
        : nullptr;
    if (veh != nullptr) return;

    void* clump = ambilClumpCJAman(cj, true);
    if (clump == nullptr) return;

    void* blk = gFnGetAnimBlock(namaBlok);
    if (blk == nullptr)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "ANIM_SKIP: blok '%s' NULL", namaBlok);
        tulisLogTombol(buf);
        return;
    }

    unsigned char bLoaded = 0;
    if (!bacaMemAman(reinterpret_cast<std::uintptr_t>(blk) + 0x10, &bLoaded, 1) || bLoaded == 0)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "ANIM_SKIP: blok '%s' belum loaded", namaBlok);
        tulisLogTombol(buf);
        return;
    }

    void* hier = gFnGetAnimFromBlock(namaAnim, blk);
    if (hier == nullptr)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "ANIM_SKIP: %s/%s NULL", namaBlok, namaAnim);
        tulisLogTombol(buf);
        return;
    }

    // Bersihkan animasi partial lama jika masih aktif agar tidak menumpuk
    if (gAnimJutsuAktif && gFnRpAnimRemoveAssoc != nullptr)
    {
        gFnRpAnimRemoveAssoc(clump, 0x10u);
        gAnimJutsuAktif = false;
        gAnimSudahFade  = false;
        gAnimAktifNama  = nullptr;
    }

    if (gFnUncompressAnim != nullptr)
    {
        gFnUncompressAnim(hier);
    }

    float durasi = 0.0f;
    unsigned char rawDur[4] = {};
    if (bacaMemAman(reinterpret_cast<std::uintptr_t>(hier) + 0x18, rawDur, 4))
    {
        std::memcpy(&durasi, rawDur, 4);
    }

    constexpr int kFlagsAnim = 0x10;
    constexpr float kBlendDelta = 12.0f;
    void* assoc = gFnBlendAnimHier(clump, hier, kFlagsAnim, kBlendDelta);

    double durTahanLog = 0.0;
    if (assoc != nullptr)
    {
        double skrg = waktuSekarangDetik();
        double durTahan = (durasi >= 0.10f && durasi <= 2.50f)
            ? (static_cast<double>(durasi) * 0.80)
            : 0.35;
        if (durTahanOverride > 0.0) durTahan = durTahanOverride;
        durTahanLog = durTahan;
        gAnimJutsuAktif = true;
        gAnimSudahFade = false;
        gAnimAktifNama = namaAnim;
        gAnimFadeDelta = fadeDelta;
        gAnimWaktuFade = skrg + durTahan;
        gAnimWaktuHapus = gAnimWaktuFade + 0.24;
    }

    char buf[192];
    std::snprintf(buf, sizeof(buf),
                  "ANIM_PLAY %s/%s dur=%.2fs fadeAt=%.2fs assoc=0x%llX flags=0x%X",
                  namaBlok, namaAnim, durasi, durTahanLog,
                  static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(assoc)),
                  kFlagsAnim);
    tulisLogTombol(buf);

}

static void prosesStopAnimJutsu(double sekarang)
{
    if (!gAnimJutsuAktif) return;
    if (!gAnimSudahFade && sekarang < gAnimWaktuFade) return;

    void* cj = (gFnFindPlayerPed != nullptr) ? gFnFindPlayerPed(0) : nullptr;
    void* clump = ambilClumpCJAman(cj, false);
    if (clump == nullptr)
    {
        gAnimJutsuAktif = false;
        gAnimSudahFade  = false;
        gAnimAktifNama  = nullptr;
        return;
    }

    void* cekAssoc = (gFnRpAnimClumpGetAssoc != nullptr && gAnimAktifNama != nullptr)
        ? gFnRpAnimClumpGetAssoc(clump, gAnimAktifNama)
        : nullptr;

    if (cekAssoc == nullptr)
    {
        gAnimJutsuAktif = false;
        gAnimSudahFade  = false;
        gAnimAktifNama  = nullptr;
        tulisLogTombol("ANIM_STOP: sudah selesai/batal sendiri");
        return;
    }

    if (!gAnimSudahFade)
    {
        gAnimSudahFade = true;
        if (gFnRpAnimSetBlendDeltas != nullptr)
        {
            gFnRpAnimSetBlendDeltas(clump, 0x10u, gAnimFadeDelta);
            char fadeBuf[96];
            std::snprintf(fadeBuf, sizeof(fadeBuf), "ANIM_STOP: mulai fade-out (0x10, %.1f)", gAnimFadeDelta);
            tulisLogTombol(fadeBuf);

            return;
        }
        gAnimWaktuHapus = sekarang;
    }

    if (sekarang >= gAnimWaktuHapus)
    {
        if (gFnRpAnimRemoveAssoc != nullptr)
        {
            gFnRpAnimRemoveAssoc(clump, 0x10u);
        }
        void* cekAkhir = (gFnRpAnimClumpGetAssoc != nullptr && gAnimAktifNama != nullptr)
            ? gFnRpAnimClumpGetAssoc(clump, gAnimAktifNama)
            : nullptr;

        char buf[160];
        std::snprintf(buf, sizeof(buf), "ANIM_STOP: removed 0x10 (cek=0x%llX)",
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(cekAkhir)));
        tulisLogTombol(buf);

        gAnimJutsuAktif = false;
        gAnimSudahFade  = false;
        gAnimAktifNama  = nullptr;
    }
}

static bool  gDragWasDown[5] = {};
static int   gDragPointerIdx = -1;
static int   gDragBtnIdx = -1;
static float gDragStartTouchX = 0.0f;
static float gDragStartTouchY = 0.0f;
static int   gDragStartBtnX = 0;
static int   gDragStartBtnY = 0;
static bool  gDragSudahLogNull = false;

static bool dalamKotakDrag(float x, float y, const KotakTombol& k)
{
    if (!k.siap.load()) return false;
    float p = k.pad.load();
    if (p < 24.0f) p = 24.0f;
    return (x >= (k.x1.load() - p) && x <= (k.x2.load() + p) &&
            y >= (k.y1.load() - p) && y <= (k.y2.load() + p));
}

static void prosesDragTombol()
{
    if (!gTombolDibuat.load() || !gDragModeAktif.load()) return;
    if (gFnTouchIsDown == nullptr || gFnTouchGetPos == nullptr)
    {
        if (!gDragSudahLogNull)
        {
            gDragSudahLogNull = true;
            tulisLogTombol("DRAG GAGAL: simbol CTouchInterface tidak ditemukan.");
        }
        return;
    }

    int mask = gMaskTombolAktif.load();
    int uPx = gUkuranBtnPx.load();
    int maxX = (gLayarW.load() > uPx) ? (gLayarW.load() - uPx) : 0;
    int maxY = (gLayarH.load() > uPx) ? (gLayarH.load() - uPx) : 0;

    if (gDragPointerIdx >= 0 && gDragBtnIdx >= 0)
    {
        bool stillDown = gFnTouchIsDown(gDragPointerIdx);
        if (stillDown)
        {
            JutsuVec2 pos = gFnTouchGetPos(gDragPointerIdx);
            int nx = batasiInt(gDragStartBtnX + static_cast<int>(std::lround(pos.x - gDragStartTouchX)), 0, maxX);
            int ny = batasiInt(gDragStartBtnY + static_cast<int>(std::lround(pos.y - gDragStartTouchY)), 0, maxY);
            if (nx != gPosBtnX[gDragBtnIdx].load() || ny != gPosBtnY[gDragBtnIdx].load())
            {
                gPosBtnX[gDragBtnIdx].store(nx);
                gPosBtnY[gDragBtnIdx].store(ny);
                gPerluUpdatePosMask.fetch_or(1 << gDragBtnIdx);
                float fU = static_cast<float>(uPx);
                setKotakTombolIdx(gDragBtnIdx, static_cast<float>(nx), static_cast<float>(ny),
                                  static_cast<float>(nx) + fU, static_cast<float>(ny) + fU, fU * 0.18f);
            }
        }
        else
        {
            int k = gDragBtnIdx;
            int fx = gPosBtnX[k].load();
            int fy = gPosBtnY[k].load();
            bool berubah = (std::abs(fx - gDragStartBtnX) >= 2 || std::abs(fy - gDragStartBtnY) >= 2);
            if (berubah)
            {
                gTombol.posX[k] = fx;
                gTombol.posY[k] = fy;
                gPerluUpdatePosMask.fetch_or(1 << k);
                simpanConfigKeIni();
                if (gBisaDoVibro) aml->DoVibro(15);

                char buf[128];
                std::snprintf(buf, sizeof(buf), "DRAG_SIMPAN [%s] PosX=%d PosY=%d", gLabelSiap[k], fx, fy);
                tulisLogTombol(buf);
            }
            gDragPointerIdx = -1;
            gDragBtnIdx = -1;
            gSedangDragAtomic.store(false);
        }
    }
    else
    {
        const KotakTombol* semuaKotak[JUMLAH_JUTSU] = { &gKotakSHN, &gKotakSNR, &gKotakKTN, &gKotakKMU };
        for (int i = 0; i < 5; ++i)
        {
            bool down = gFnTouchIsDown(i);
            if (down && !gDragWasDown[i])
            {
                JutsuVec2 pos = gFnTouchGetPos(i);
                int hitIdx = -1;
                float bestDist2 = 1e30f;
                for (int k = 0; k < JUMLAH_JUTSU; ++k)
                {
                    if ((mask & (1 << k)) == 0) continue;
                    if (!dalamKotakDrag(pos.x, pos.y, *semuaKotak[k])) continue;
                    float cx = 0.5f * (semuaKotak[k]->x1.load() + semuaKotak[k]->x2.load());
                    float cy = 0.5f * (semuaKotak[k]->y1.load() + semuaKotak[k]->y2.load());
                    float ddx = pos.x - cx;
                    float ddy = pos.y - cy;
                    float dist2 = ddx * ddx + ddy * ddy;
                    if (dist2 < bestDist2) { bestDist2 = dist2; hitIdx = k; }
                }
                if (hitIdx >= 0)
                {
                    gDragPointerIdx = i;
                    gDragBtnIdx = hitIdx;
                    gDragStartTouchX = pos.x;
                    gDragStartTouchY = pos.y;
                    gDragStartBtnX = gPosBtnX[hitIdx].load();
                    gDragStartBtnY = gPosBtnY[hitIdx].load();
                    gSedangDragAtomic.store(true);
                    if (gBisaDoVibro) aml->DoVibro(10);

                    char buf[128];
                    std::snprintf(buf, sizeof(buf), "DRAG_MULAI [%s] ptr=%d btnAwal=(%d,%d)",
                                  gLabelSiap[hitIdx], i, gDragStartBtnX, gDragStartBtnY);
                    tulisLogTombol(buf);
                    break;
                }
            }
        }
    }

    for (int i = 0; i < 5; ++i) gDragWasDown[i] = gFnTouchIsDown(i);
}

static void prosesProbeTouch(double sekarang)
{
    if (!gTombolDibuat.load() || gDragModeAktif.load()) return;
    if (gFnTouchIsDown == nullptr || gFnTouchGetPos == nullptr) return;
    if (gFnFindPlayerPed == nullptr || gFnFindPlayerPed(0) == nullptr) return;

    std::int64_t sekarangMs = static_cast<std::int64_t>(std::llround(sekarang * 1000.0));
    int nPtr = (gFnOSPointerNum != nullptr) ? gFnOSPointerNum() : -1;
    if (!gTouchInitLogged)
    {
        gTouchInitLogged = true;
        char initBuf[96];
        std::snprintf(initBuf, sizeof(initBuf), "TOUCH_INIT nPtr=%d", nPtr);
        tulisLogTombol(initBuf);
    }

    int mask = gMaskTombolAktif.load();
    for (int i = 0; i < 5; ++i)
    {
        bool down = gFnTouchIsDown(i);
        if (down && !gTouchWasDown[i])
        {
            JutsuVec2 pos = gFnTouchGetPos(i);
            if (gTouchLogCount < 60)
            {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "TOUCH_DOWN idx=%d x=%.1f y=%.1f nPtr=%d",
                              i, pos.x, pos.y, nPtr);
                tulisLogTombol(buf);
                ++gTouchLogCount;
            }

            int hitIdx = -1;
            float bestDist2 = 1e30f;
            const KotakTombol* semuaKotak[JUMLAH_JUTSU] = { &gKotakSHN, &gKotakSNR, &gKotakKTN, &gKotakKMU };

            for (int k = 0; k < JUMLAH_JUTSU; ++k)
            {
                if ((mask & (1 << k)) == 0) continue;
                if (!dalamKotak(pos.x, pos.y, *semuaKotak[k])) continue;
                float cx = 0.5f * (semuaKotak[k]->x1.load() + semuaKotak[k]->x2.load());
                float cy = 0.5f * (semuaKotak[k]->y1.load() + semuaKotak[k]->y2.load());
                float ddx = pos.x - cx;
                float ddy = pos.y - cy;
                float dist2 = ddx * ddx + ddy * ddy;
                if (dist2 < bestDist2) { bestDist2 = dist2; hitIdx = k; }
            }

                        if (hitIdx >= 0)
            {
                if (hitIdx == 3)
                {
                    if (sekarang - gWaktuTouchTombol[3] >= 0.06)
                    {
                        gWaktuTouchTombol[3] = sekarang;
                        gKamuiLastTouchHitMs.store(sekarangMs);
                        gJumlahKetuk[3].fetch_add(1);
                        if (gBisaDoVibro) aml->DoVibro(25);
                        tulisLogTombol("TOUCH_HIT: KMU (multi-touch)");
                        gMintaToggleKamui.store(true);
                    }
                }
                else
                {
                    double cd = ambilCooldownJutsu(hitIdx);
                    double jedaMin = (cd > 0.06) ? cd : 0.06;
                    if (sekarangMs >= gCooldownSampaiMs[hitIdx].load() &&
                        sekarang - gWaktuTouchTombol[hitIdx] >= jedaMin)
                    {
                        std::int64_t cdMs = (cd > 0.0) ? static_cast<std::int64_t>(std::llround(cd * 1000.0)) : 0;
                        gWaktuTouchTombol[hitIdx] = sekarang;
                        gCooldownSampaiMs[hitIdx].store(sekarangMs + cdMs);
                        gJumlahKetuk[hitIdx].fetch_add(1);
                        if (gBisaDoVibro) aml->DoVibro(25);

                        if (hitIdx == 0)      { tulisLogTombol("TOUCH_HIT: SHN (multi-touch)"); gMintaShunshin.store(true); }
                        else if (hitIdx == 1) { tulisLogTombol("TOUCH_HIT: SNR (multi-touch)"); gMintaShinra.store(true); }
                        else if (hitIdx == 2) { tulisLogTombol("TOUCH_HIT: KTN (multi-touch)"); gMintaKaton.store(true); }
                    }
                }
            }
        }
        gTouchWasDown[i] = down;
    }
}

static void jalankanShunshin()
{
    if (!gShunshin.aktif) return;
    if (!gFnFindPlayerPed || !gFnFindPlayerCoors || !gFnFindPlayerHeading || !gFnTeleport)
    {
        tulisLogTombol("SHUNSHIN GAGAL: simbol dasar belum lengkap.");
        return;
    }

    void* cj = gFnFindPlayerPed(0);
    if (cj == nullptr) return;

    void* veh = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
    CVector posAwal = gFnFindPlayerCoors(0);
    float arah = gFnFindPlayerHeading(0);
    float dx = -std::sin(arah);
    float dy = std::cos(arah);
    float jarak = batasiFloat(gShunshin.jarak, 2.0f, 80.0f);

    float tx = posAwal.x + dx * jarak;
    float ty = posAwal.y + dy * jarak;

    if (veh != nullptr)
    {
        if (apakahKereta(veh))
        {
            tulisLogTombol("SHUNSHIN skip: kereta (CTrain) tidak diteleport.");
            return;
        }
        if (apakahVtable(veh, gZtvPlane))
        {
            tulisLogTombol("SHUNSHIN skip: pesawat (CPlane) agar tidak stall.");
            return;
        }
        if (gFnTeleportEntity == nullptr)
        {
            tulisLogTombol("SHUNSHIN GAGAL: TpEntity belum dimuat.");
            return;
        }

        bool isBoat = apakahVtable(veh, gZtvBoat);
        bool isHeli = apakahVtable(veh, gZtvHeli);
        float tz = (isBoat || isHeli) ? (posAwal.z + 0.15f) : (hitungZTanah(tx, ty, posAwal.z) + 0.9f);
        CVector posAkhir = { tx, ty, tz };
        gFnTeleportEntity(veh, posAkhir, 0);
        if (gKamuiActive.load())
        {
            if (!isBoat && !isHeli)
            {
                gKamuiLastGroundZ = tz - 0.9f;
                gKamuiAdaGroundZ  = true;
            }
            gKamuiVehPosX.store(posAkhir.x);
            gKamuiVehPosY.store(posAkhir.y);
            gKamuiVehPosZ.store(posAkhir.z);
            gKamuiHoldGround.store(false);
            gKamuiTrlAdaGroundZ = false;
            gKamuiTrlHoldGround.store(false);
        }

        char logBuf[160];
        std::snprintf(logBuf, sizeof(logBuf),
            "SHUNSHIN VEH OK: (%.1f,%.1f,%.1f) -> (%.1f,%.1f,%.1f) boat=%d heli=%d",
            posAwal.x, posAwal.y, posAwal.z, posAkhir.x, posAkhir.y, posAkhir.z, isBoat ? 1 : 0, isHeli ? 1 : 0);
        tulisLogTombol(logBuf);
        return;
    }

    // Jalan kaki (tinggi pusat tubuh CJ ~1.0m di atas permukaan tanah)
    float gzBaru = hitungZTanah(tx, ty, posAwal.z);
    float tz = gzBaru + 1.05f;
    CVector posAkhir = { tx, ty, tz };
    gFnTeleport(cj, posAkhir, 0);
    if (gKamuiActive.load())
    {
        gKamuiLastGroundZ = gzBaru;
        gKamuiAdaGroundZ  = true;
        gKamuiHoldGround.store(false);
    }
    mainkanAnimJikaJalanKaki(cj, "bomber", "BOM_Plant_Crouch_Out", 0.45, -5.5f);


    char logBuf[160];
    std::snprintf(logBuf, sizeof(logBuf),
        "SHUNSHIN OK: (%.1f,%.1f,%.1f) -> (%.1f,%.1f,%.1f)",
        posAwal.x, posAwal.y, posAwal.z, posAkhir.x, posAkhir.y, posAkhir.z);
    tulisLogTombol(logBuf);
}

static float hitungZTanah(float x, float y, float zRef)
{
    bool adaTanah = false;
    void* entTanah = nullptr;
    if (gFnFindGroundZ3D != nullptr)
    {
        float gz = gFnFindGroundZ3D(x, y, zRef + 2.5f, &adaTanah, &entTanah);
        if (adaTanah && std::fabs(gz - zRef) <= 15.0f)
            return gz;
    }
    if (gFnFindGroundZ2D != nullptr)
    {
        float gz2 = gFnFindGroundZ2D(x, y);
        if (std::fabs(gz2 - zRef) <= 10.0f)
            return gz2;
    }
    return zRef;
}

static bool munculkanAsapGelombang(const CVector& pos)
{
    if (gPtrFxMan == nullptr || gFnCreateFxSystem == nullptr)
        return false;
    CVector p = pos;
    void* fx = gFnCreateFxSystem(gPtrFxMan, "cement", &p, nullptr, 1);
    if (fx == nullptr)
        fx = gFnCreateFxSystem(gPtrFxMan, "wallbust", &p, nullptr, 1);
    if (fx == nullptr)
        fx = gFnCreateFxSystem(gPtrFxMan, "riot_smoke", &p, nullptr, 1);
    if (fx == nullptr)
        fx = gFnCreateFxSystem(gPtrFxMan, "prt_smokeII_3_expand", &p, nullptr, 1);
    if (fx == nullptr)
        return false;

    if (gFnFxRate != nullptr) gFnFxRate(fx, 2.2f);
    if (gFnFxPlay != nullptr)
    {
        gFnFxPlay(fx);
        if (gShinraFxJumlah < 24)
        {
            gShinraFxAktif[gShinraFxJumlah++] = fx;
            gShinraFxWaktuHapus = waktuSekarangDetik() + 0.45;
        }
        return true;
    }
    if (gFnPlayAndKill != nullptr)
    {
        gFnPlayAndKill(fx);
        return true;
    }
    return false;
}

static void prosesHapusAsapShinra(double sekarang)
{
    if (gShinraFxJumlah <= 0) return;
    if (sekarang < gShinraFxWaktuHapus) return;
    for (int i = 0; i < gShinraFxJumlah; ++i)
    {
        void* fx = gShinraFxAktif[i];
        if (fx != nullptr)
        {
            if (gFnFxStop != nullptr) gFnFxStop(fx);
            if (gFnFxKill != nullptr) gFnFxKill(fx);
            if (gFnFxDestroy != nullptr && gPtrFxMan != nullptr) gFnFxDestroy(gPtrFxMan, fx);
            gShinraFxAktif[i] = nullptr;
        }
    }
    gShinraFxJumlah = 0;
}

static bool apakahKereta(void* ent)
{
    if (ent == nullptr) return false;
    std::uintptr_t vptr = *reinterpret_cast<std::uintptr_t*>(ent);
    if (gZtvTrain != 0 && vptr > gZtvTrain && vptr <= gZtvTrain + 0x40)
        return true;
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(vptr), &info) != 0 && info.dli_sname != nullptr)
    {
        if (std::strcmp(info.dli_sname, "_ZTV6CTrain") == 0)
            return true;
    }
    return false;
}

static bool hitungArahRadial(void* ent, const CVector& pusat, float radiusBatas, float fallbackSudut,
                             float* outAx, float* outAy, float* outJarak, CVector* outPos)
{
    float ax = std::cos(fallbackSudut);
    float ay = std::sin(fallbackSudut);
    float jarak = radiusBatas * 0.5f;
    bool dapat = false;

    if (gFnGetBoundCentre != nullptr)
    {
        CVector pe = { pusat.x, pusat.y, pusat.z };
        gFnGetBoundCentre(ent, &pe);
        float dx = pe.x - pusat.x;
        float dy = pe.y - pusat.y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len <= radiusBatas + 6.0f)
        {
            if (outPos != nullptr) *outPos = pe;
            if (len > 0.05f)
            {
                ax = dx / len;
                ay = dy / len;
                jarak = len;
                dapat = true;
            }
            else if (gFnFindPlayerHeading != nullptr)
            {
                // Berimpit dengan CJ -> dorong lurus ke depan arah hadap CJ
                float arah = gFnFindPlayerHeading(0);
                ax = -std::sin(arah);
                ay = std::cos(arah);
                jarak = 0.2f;
                dapat = true;
            }
        }
    }

    if (outAx != nullptr) *outAx = ax;
    if (outAy != nullptr) *outAy = ay;
    if (outJarak != nullptr) *outJarak = jarak;
    return dapat;
}

static void jalankanShinra()
{
    if (!gShinra.aktif) return;
    if (!gFnFindPlayerPed || !gFnFindPlayerCoors)
    {
        tulisLogTombol("SHINRA GAGAL: simbol dasar belum lengkap.");
        return;
    }

    void* cj = gFnFindPlayerPed(0);
    if (cj == nullptr) return;
    void* vehPlayer = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
    mainkanAnimJikaJalanKaki(cj, "riot", "RIOT_ANGRY", 0.60, -6.0f);
    
    CVector posAwal = gFnFindPlayerCoors(0);
    float radius = batasiFloat(gShinra.radius, 2.0f, 80.0f);
    float kekuatan = batasiFloat(gShinra.kekuatan, 1.0f, 150.0f);
// Di luar /* ... */ (misalnya di atas blok dorongan / sebelum snprintf SHINRA OK)
constexpr float kPi = 3.14159265f;
int fxOk = 0;
int totalTitikFx = 0;
    
/*
    // Efek gelombang asap melingkar (tambah cincin luar jika radius besar)
    int fxOk = 0;
    int totalTitikFx = 0;
    constexpr float kPi = 3.14159265f;
    auto spawnCincin = [&](float rCincin, int jumlahTitik)
    {
        for (int s = 0; s < jumlahTitik; ++s)
        {
            float sudut = (2.0f * kPi * static_cast<float>(s)) / static_cast<float>(jumlahTitik);
            float tx = posAwal.x + std::cos(sudut) * rCincin;
            float ty = posAwal.y + std::sin(sudut) * rCincin;
            CVector pFx = { tx, ty, hitungZTanah(tx, ty, posAwal.z) + 0.35f };
            if (munculkanAsapGelombang(pFx)) ++fxOk;
            ++totalTitikFx;
        }
    };
    spawnCincin(batasiFloat(radius * 0.25f, 2.2f, 4.0f), 8);
    if (radius >= 18.0f)
    {
        spawnCincin(batasiFloat(radius * 0.45f, 6.0f, 12.0f), 8);
    }
*/
    int kenaPed = 0;
    int kenaVeh = 0;
    int skipTrain = 0;
    int kenaObj = 0;
    int modeArah = 0;

    if (gFnFindObjectsInRange != nullptr)
    {
        // 1) NPC (bPeds=true) -> angkat tipis + WEAPON_EXPLOSION + dorong
        void* daftarPed[64] = {};
        short jumlahPed = 0;
        gFnFindObjectsInRange(&posAwal, radius, false, &jumlahPed, 64, daftarPed, false, false, true, false, false);
        if (jumlahPed > 64) jumlahPed = 64;

        for (int i = 0; i < static_cast<int>(jumlahPed); ++i)
        {
            void* ent = daftarPed[i];
            if (ent == nullptr || ent == cj) continue;

            float ax = 0.0f, ay = 0.0f, jarak = 0.0f;
            CVector pe = { posAwal.x, posAwal.y, posAwal.z };
            float sudutFb = (2.0f * kPi * static_cast<float>(i)) /
                static_cast<float>(jumlahPed > 0 ? jumlahPed : 1);
            bool dapatArah = hitungArahRadial(ent, posAwal, radius, sudutFb, &ax, &ay, &jarak, &pe);
            if (dapatArah) modeArah = 1;

            float skalaJarak = batasiFloat(1.15f - (jarak / radius) * 0.45f, 0.65f, 1.15f);

            // Angkat tipis sebelum ApplyMoveForce agar ground-stick ped terlepas
            if (dapatArah && gFnTeleport != nullptr)
            {
                CVector angkat = { pe.x, pe.y, pe.z + 0.45f };
                gFnTeleport(ent, angkat, 0);
            }
            if (gFnGenerateDamageEvent != nullptr)
            {
                // WEAPON_EXPLOSION (51), damage 55, torso (3) -> picu reaksi terpental
                gFnGenerateDamageEvent(ent, cj, 51, 55, 3, 0);
            }
            if (gFnApplyMoveForce != nullptr)
            {
                float fPed = kekuatan * 1.15f * skalaJarak;
                CVector gaya = { ax * fPed, ay * fPed, fPed * 0.78f };
                gFnApplyMoveForce(ent, gaya);
            }
            ++kenaPed;
        }

        // 2) Kendaraan (bVehicles=true) -> lepas dari rel traffic (STATUS_DRIVING -> STATUS_PHYSICS),
        //    angkat roda dari aspal (Z lebih kuat agar rem/handbrake tidak menahan), lalu dorong + torsi putar
        void* daftarVeh[48] = {};
        short jumlahVeh = 0;
        gFnFindObjectsInRange(&posAwal, radius, false, &jumlahVeh, 48, daftarVeh, false, true, false, false, false);
        if (jumlahVeh > 48) jumlahVeh = 48;

        for (int i = 0; i < static_cast<int>(jumlahVeh); ++i)
        {
            void* ent = daftarVeh[i];
            if (ent == nullptr || ent == vehPlayer) continue;
            if (apakahKereta(ent))
            {
                ++skipTrain;
                continue;
            }

            // Bebaskan kendaraan traffic yang sedang berjalan atau baru ngerem dari mode rel (CCarCtrl)
            if (gFnSwitchVehPhysics != nullptr)
                gFnSwitchVehPhysics(ent);
            if (gFnAddToMovingList != nullptr)
                gFnAddToMovingList(ent);

            float ax = 0.0f, ay = 0.0f, jarak = 0.0f;
            float sudutFb = (2.0f * kPi * static_cast<float>(i)) /
                static_cast<float>(jumlahVeh > 0 ? jumlahVeh : 1);
            if (hitungArahRadial(ent, posAwal, radius, sudutFb, &ax, &ay, &jarak, nullptr))
                modeArah = 1;

            float skalaJarak = batasiFloat(1.15f - (jarak / radius) * 0.45f, 0.65f, 1.15f);

            if (gFnApplyMoveForce != nullptr)
            {
                float kVeh = kekuatan * 46.0f * skalaJarak;
                CVector gaya = { ax * kVeh, ay * kVeh, kekuatan * 38.0f * skalaJarak };
                gFnApplyMoveForce(ent, gaya);

                if (gFnApplyTurnForce != nullptr)
                {
                    CVector torsi = { ax * (kVeh * 0.28f), ay * (kVeh * 0.28f), 0.0f };
                    CVector titik = { 0.0f, 0.0f, 0.65f };
                    gFnApplyTurnForce(ent, torsi, titik);
                }
            }
            ++kenaVeh;
        }

        // 3) Objek dinamis (bObjects=true: kotak, tong, kerucut, properti pecah, dll.)
        void* daftarObj[64] = {};
        short jumlahObj = 0;
        gFnFindObjectsInRange(&posAwal, radius, false, &jumlahObj, 64, daftarObj, false, false, false, true, false);
        if (jumlahObj > 64) jumlahObj = 64;

        for (int i = 0; i < static_cast<int>(jumlahObj); ++i)
        {
            void* ent = daftarObj[i];
            if (ent == nullptr) continue;

            float ax = 0.0f, ay = 0.0f, jarak = 0.0f;
            float sudutFb = (2.0f * kPi * static_cast<float>(i)) /
                static_cast<float>(jumlahObj > 0 ? jumlahObj : 1);
            if (hitungArahRadial(ent, posAwal, radius, sudutFb, &ax, &ay, &jarak, nullptr))
                modeArah = 1;

            float skalaJarak = batasiFloat(1.15f - (jarak / radius) * 0.45f, 0.65f, 1.15f);

            if (gFnApplyMoveForce != nullptr)
            {
                float kObj = kekuatan * 5.5f * skalaJarak;
                CVector gaya = { ax * kObj, ay * kObj, kekuatan * 2.8f * skalaJarak };
                gFnApplyMoveForce(ent, gaya);

                if (gFnApplyTurnForce != nullptr)
                {
                    CVector torsi = { ax * (kObj * 0.30f), ay * (kObj * 0.30f), 0.0f };
                    CVector titik = { 0.0f, 0.0f, 0.4f };
                    gFnApplyTurnForce(ent, torsi, titik);
                }
            }
            ++kenaObj;
        }
    }

    // 1 gelombang dorongan susulan (t+0.04s) untuk NPC & kendaraan yang baru berpindah ke STATUS_PHYSICS
    gShinraPusat = posAwal;
    gShinraRadiusAktif = radius;
    gShinraKekuatanAktif = kekuatan;
    gShinraSisaGelombang = 1;
    gShinraWaktuBerikut = waktuSekarangDetik() + 0.04;

    char logBuf[180];
    std::snprintf(logBuf, sizeof(logBuf),
        "SHINRA OK: r=%.1f f=%.1f ped=%d veh=%d(sw=%d,skipTr=%d) obj=%d fx=%d/%d radial=%d",
        radius, kekuatan, kenaPed, kenaVeh, (gFnSwitchVehPhysics != nullptr) ? 1 : 0, skipTrain, kenaObj, fxOk, totalTitikFx, modeArah);
    tulisLogTombol(logBuf);
}

static void prosesGelombangShinra(double sekarang)
{
    if (gShinraSisaGelombang <= 0) return;
    if (sekarang < gShinraWaktuBerikut) return;
    if (!gFnFindPlayerPed || !gFnFindObjectsInRange || !gFnApplyMoveForce)
    {
        gShinraSisaGelombang = 0;
        return;
    }

    void* cj = gFnFindPlayerPed(0);
    void* vehPlayer = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
    constexpr float kPi = 3.14159265f;

    // 1) Gelombang susulan NPC (tanpa double damage)
    void* daftarPed[64] = {};
    short jumlahPed = 0;
    gFnFindObjectsInRange(&gShinraPusat, gShinraRadiusAktif, false, &jumlahPed, 64, daftarPed, false, false, true, false, false);
    if (jumlahPed > 64) jumlahPed = 64;

    for (int i = 0; i < static_cast<int>(jumlahPed); ++i)
    {
        void* ent = daftarPed[i];
        if (ent == nullptr || ent == cj) continue;

        float ax = 0.0f, ay = 0.0f, jarak = 0.0f;
        float sudutFb = (2.0f * kPi * static_cast<float>(i)) /
            static_cast<float>(jumlahPed > 0 ? jumlahPed : 1);
        hitungArahRadial(ent, gShinraPusat, gShinraRadiusAktif, sudutFb, &ax, &ay, &jarak, nullptr);

        float skalaJarak = batasiFloat(1.1f - (jarak / gShinraRadiusAktif) * 0.45f, 0.55f, 1.1f);
        float fSusulan = gShinraKekuatanAktif * 0.85f * skalaJarak;
        CVector gaya = { ax * fSusulan, ay * fSusulan, fSusulan * 0.55f };
        gFnApplyMoveForce(ent, gaya);
    }

    // 2) Gelombang susulan kendaraan setelah keluar dari rel CCarCtrl
    void* daftarVeh[48] = {};
    short jumlahVeh = 0;
    gFnFindObjectsInRange(&gShinraPusat, gShinraRadiusAktif + 2.0f, false, &jumlahVeh, 48, daftarVeh, false, true, false, false, false);
    if (jumlahVeh > 48) jumlahVeh = 48;

    for (int i = 0; i < static_cast<int>(jumlahVeh); ++i)
    {
        void* ent = daftarVeh[i];
        if (ent == nullptr || ent == vehPlayer || apakahKereta(ent)) continue;

        if (gFnSwitchVehPhysics != nullptr)
            gFnSwitchVehPhysics(ent);

        float ax = 0.0f, ay = 0.0f, jarak = 0.0f;
        float sudutFb = (2.0f * kPi * static_cast<float>(i)) /
            static_cast<float>(jumlahVeh > 0 ? jumlahVeh : 1);
        hitungArahRadial(ent, gShinraPusat, gShinraRadiusAktif, sudutFb, &ax, &ay, &jarak, nullptr);

        float skalaJarak = batasiFloat(1.1f - (jarak / gShinraRadiusAktif) * 0.45f, 0.55f, 1.1f);
        float kVeh2 = gShinraKekuatanAktif * 26.0f * skalaJarak;
        CVector gaya2 = { ax * kVeh2, ay * kVeh2, gShinraKekuatanAktif * 18.0f * skalaJarak };
        gFnApplyMoveForce(ent, gaya2);
    }

    --gShinraSisaGelombang;
    gShinraWaktuBerikut = sekarang + 0.04;
}


static void mulaiKaton(double sekarang)
{
    if (!gKaton.aktif) return;
    if (!gFnFindPlayerPed || !gFnFindPlayerCoors || !gFnFindPlayerHeading || !gFnAddExplosion)
    {
        tulisLogTombol("KATON GAGAL: simbol dasar/AddExplosion belum lengkap.");
        return;
    }

    void* cj = gFnFindPlayerPed(0);
    if (cj == nullptr) return;

    CVector posAwal = gFnFindPlayerCoors(0);
    float arah = gFnFindPlayerHeading(0);

    gKatonAwal = posAwal;
    gKatonDx = -std::sin(arah);
    gKatonDy = std::cos(arah);
    gKatonLangkah = 0;
    gKatonTotal = batasiInt(gKaton.jumlahLedakan, 1, 10);
    gKatonJarakAntar = batasiFloat(gKaton.jarakAntar, 1.5f, 10.0f);
    gKatonWaktuBerikut = sekarang + 0.35;
    gKatonAktifJalan = true;
    mainkanAnimJikaJalanKaki(cj, "fight_c", "FightC_G", 0.55, -6.0f);
    
    char logBuf[140];
    std::snprintf(logBuf, sizeof(logBuf),
        "KATON MULAI: %d ledakan, jarak=%.1f, dir=(%.2f,%.2f)",
        gKatonTotal, gKatonJarakAntar, gKatonDx, gKatonDy);
    tulisLogTombol(logBuf);
}

static void prosesRantaiKaton(double sekarang)
{
    if (!gKatonAktifJalan) return;
    if (sekarang < gKatonWaktuBerikut) return;

    if (!gFnFindPlayerPed || !gFnAddExplosion)
    {
        gKatonAktifJalan = false;
        return;
    }
    void* cj = gFnFindPlayerPed(0);
    if (cj == nullptr)
    {
        gKatonAktifJalan = false;
        return;
    }

    float jarak = 5.5f + static_cast<float>(gKatonLangkah) * gKatonJarakAntar;
    float lx = gKatonAwal.x + gKatonDx * jarak;
    float ly = gKatonAwal.y + gKatonDy * jarak;
    float lz = hitungZTanah(lx, ly, gKatonAwal.z) + 0.6f;
    CVector posLedak = { lx, ly, lz };

    // 1 = EXPLOSION_MOLOTOV (api menyebar), ledakan terakhir 2 = EXPLOSION_ROCKET (bola api besar)
    int tipe = (gKatonLangkah == gKatonTotal - 1) ? 2 : 1;
    gFnAddExplosion(nullptr, cj, tipe, posLedak, 0u, 1, 0.4f, 0);

    ++gKatonLangkah;
    if (gKatonLangkah >= gKatonTotal)
    {
        gKatonAktifJalan = false;
        tulisLogTombol("KATON SELESAI!");
    }
    else
    {
        gKatonWaktuBerikut = sekarang + 0.12;
    }
}


static int gPrevKotak[JUMLAH_JUTSU][4] = {
    { -1, -1, -1, -1 },
    { -1, -1, -1, -1 },
    { -1, -1, -1, -1 },
    { -1, -1, -1, -1 }
};
static bool gSudahLogDecor = false;

static void sinkronKotakTombolDiUI(JNIEnv* env)
{
    if (env == nullptr || !gTombolDibuat.load()) return;

    static bool sSudahCariViewMid = false;
    static jmethodID sMidLocScreen = nullptr;
    static jmethodID sMidLocWin = nullptr;
    static jmethodID sMidGetW = nullptr;
    static jmethodID sMidGetH = nullptr;
    static jmethodID sMidActWin = nullptr;
    static jmethodID sMidGetDecor = nullptr;

    if (!sSudahCariViewMid)
    {
        sSudahCariViewMid = true;
        jclass clsView = env->FindClass("android/view/View");
        if (!cekErrorJNI(env, "FindClass View") && clsView != nullptr)
        {
            sMidLocScreen = env->GetMethodID(clsView, "getLocationOnScreen", "([I)V");
            if (cekErrorJNI(env, "get getLocationOnScreen")) sMidLocScreen = nullptr;
            sMidLocWin = env->GetMethodID(clsView, "getLocationInWindow", "([I)V");
            if (cekErrorJNI(env, "get getLocationInWindow")) sMidLocWin = nullptr;
            sMidGetW = env->GetMethodID(clsView, "getWidth", "()I");
            if (cekErrorJNI(env, "get getWidth")) sMidGetW = nullptr;
            sMidGetH = env->GetMethodID(clsView, "getHeight", "()I");
            if (cekErrorJNI(env, "get getHeight")) sMidGetH = nullptr;
            env->DeleteLocalRef(clsView);
        }
        if (gActivityRef != nullptr)
        {
            jclass clsAct = env->GetObjectClass(gActivityRef);
            if (!cekErrorJNI(env, "GetObjectClass act") && clsAct != nullptr)
            {
                sMidActWin = env->GetMethodID(clsAct, "getWindow", "()Landroid/view/Window;");
                if (cekErrorJNI(env, "get getWindow")) sMidActWin = nullptr;
                env->DeleteLocalRef(clsAct);
            }
        }
        jclass clsWin = env->FindClass("android/view/Window");
        if (!cekErrorJNI(env, "FindClass Window") && clsWin != nullptr)
        {
            sMidGetDecor = env->GetMethodID(clsWin, "getDecorView", "()Landroid/view/View;");
            if (cekErrorJNI(env, "get getDecorView")) sMidGetDecor = nullptr;
            env->DeleteLocalRef(clsWin);
        }
    }

    if (sMidLocScreen == nullptr || sMidGetW == nullptr || sMidGetH == nullptr) return;

    jintArray arr = env->NewIntArray(2);
    if (arr == nullptr || cekErrorJNI(env, "NewIntArray(2)")) return;

    if (!gSudahLogDecor && gActivityRef != nullptr && sMidActWin != nullptr && sMidGetDecor != nullptr)
    {
        jobject win = env->CallObjectMethod(gActivityRef, sMidActWin);
        if (!cekErrorJNI(env, "getWindow") && win != nullptr)
        {
            jobject decor = env->CallObjectMethod(win, sMidGetDecor);
            if (!cekErrorJNI(env, "getDecorView") && decor != nullptr)
            {
                jint dw = env->CallIntMethod(decor, sMidGetW);
                jint dh = env->CallIntMethod(decor, sMidGetH);
                if (!cekErrorJNI(env, "decor size") && dw > 0 && dh > 0)
                {
                    gSudahLogDecor = true;
                    gLayarW.store((dw >= dh) ? static_cast<int>(dw) : static_cast<int>(dh));
                    gLayarH.store((dw < dh) ? static_cast<int>(dw) : static_cast<int>(dh));
                    jint dScr[2] = { 0, 0 };
                    jint dWin[2] = { 0, 0 };
                    env->CallVoidMethod(decor, sMidLocScreen, arr);
                    if (!cekErrorJNI(env, "decor locScreen")) env->GetIntArrayRegion(arr, 0, 2, dScr);
                    if (sMidLocWin != nullptr)
                    {
                        env->CallVoidMethod(decor, sMidLocWin, arr);
                        if (!cekErrorJNI(env, "decor locWin")) env->GetIntArrayRegion(arr, 0, 2, dWin);
                    }
                    char dBuf[160];
                    std::snprintf(dBuf, sizeof(dBuf),
                                  "DECOR_UI size=%dx%d scr=(%d,%d) win=(%d,%d)",
                                  static_cast<int>(dw), static_cast<int>(dh),
                                  static_cast<int>(dScr[0]), static_cast<int>(dScr[1]),
                                  static_cast<int>(dWin[0]), static_cast<int>(dWin[1]));
                    tulisLogTombol(dBuf);
                }
                env->DeleteLocalRef(decor);
            }
            env->DeleteLocalRef(win);
        }
    }

    if (gSedangDragAtomic.load())
    {
        env->DeleteLocalRef(arr);
        return;
    }

    for (int i = 0; i < JUMLAH_JUTSU; ++i)
    {
        jobject btn = gBtnRef[i];
        if (btn == nullptr) continue;

        jint w = env->CallIntMethod(btn, sMidGetW);
        jint h = env->CallIntMethod(btn, sMidGetH);
        if (cekErrorJNI(env, "btn size") || w <= 0 || h <= 0) continue;

        jint scr[2] = { 0, 0 };
        env->CallVoidMethod(btn, sMidLocScreen, arr);
        if (cekErrorJNI(env, "btn locScreen")) continue;
        env->GetIntArrayRegion(arr, 0, 2, scr);

        if (scr[0] != gPrevKotak[i][0] || scr[1] != gPrevKotak[i][1] ||
            w != gPrevKotak[i][2] || h != gPrevKotak[i][3])
        {
            gPrevKotak[i][0] = static_cast<int>(scr[0]);
            gPrevKotak[i][1] = static_cast<int>(scr[1]);
            gPrevKotak[i][2] = static_cast<int>(w);
            gPrevKotak[i][3] = static_cast<int>(h);

            jint wloc[2] = { 0, 0 };
            if (sMidLocWin != nullptr)
            {
                env->CallVoidMethod(btn, sMidLocWin, arr);
                if (!cekErrorJNI(env, "btn locWin")) env->GetIntArrayRegion(arr, 0, 2, wloc);
            }

            float x1 = static_cast<float>(scr[0]);
            float y1 = static_cast<float>(scr[1]);
            float x2 = static_cast<float>(scr[0] + w);
            float y2 = static_cast<float>(scr[1] + h);
            float minDim = static_cast<float>((w < h) ? w : h);
            float padPx = minDim * 0.18f;
            setKotakTombolIdx(i, x1, y1, x2, y2, padPx);

            char kBuf[192];
            std::snprintf(kBuf, sizeof(kBuf),
                          "KOTAK_REAL[%d] scr=(%d,%d) win=(%d,%d) sz=%dx%d -> x=%.0f..%.0f y=%.0f..%.0f pad=%.0f",
                          i, static_cast<int>(scr[0]), static_cast<int>(scr[1]),
                          static_cast<int>(wloc[0]), static_cast<int>(wloc[1]),
                          static_cast<int>(w), static_cast<int>(h),
                          x1, x2, y1, y2, (padPx < 12.0f) ? 12.0f : padPx);
            tulisLogTombol(kBuf);
        }
    }

    env->DeleteLocalRef(arr);
}

static void pollTombolDiUI(void* /*data*/)
{
    LepasTaskGuard lepas;
    if (aml == nullptr || !gTombolDibuat.load()) return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (env == nullptr || !gMidIsChecked || !gMidSetChecked) return;

    // 1) Terapkan perpindahan posisi dari prosesDragTombol()
    int updMask = gPerluUpdatePosMask.exchange(0);
    if (updMask != 0)
    {
        for (int i = 0; i < JUMLAH_JUTSU; ++i)
        {
            if ((updMask & (1 << i)) == 0 || gBtnRef[i] == nullptr) continue;
            int nx = gPosBtnX[i].load();
            int ny = gPosBtnY[i].load();
            if (gPakaiWindowManager && gWmRef != nullptr && gBtnWmParamsRef[i] != nullptr &&
                gFidLpX != nullptr && gFidLpY != nullptr && gMidWmUpdateLayout != nullptr)
            {
                env->SetIntField(gBtnWmParamsRef[i], gFidLpX, nx);
                env->SetIntField(gBtnWmParamsRef[i], gFidLpY, ny);
                env->CallVoidMethod(gWmRef, gMidWmUpdateLayout, gBtnRef[i], gBtnWmParamsRef[i]);
                cekErrorJNI(env, "wm.updateViewLayout drag");
            }
            else if (gMidGetLP != nullptr && gMidSetLP != nullptr && gMidFlpSetMargins != nullptr)
            {
                jobject flp = env->CallObjectMethod(gBtnRef[i], gMidGetLP);
                if (flp != nullptr && !cekErrorJNI(env, "getLayoutParams"))
                {
                    env->CallVoidMethod(flp, gMidFlpSetMargins, nx, ny, 0, 0);
                    env->CallVoidMethod(gBtnRef[i], gMidSetLP, flp);
                    cekErrorJNI(env, "setLayoutParams");
                    env->DeleteLocalRef(flp);
                }
            }
        }
    }

    sinkronKotakTombolDiUI(env);

    // 2) Cek tombol "SIMPAN" saat ModeGeser=1
    if (gDragModeAktif.load() && gSaveBtnRef != nullptr)
    {
        jboolean sDicek = env->CallBooleanMethod(gSaveBtnRef, gMidIsChecked);
        if (cekErrorJNI(env, "save isChecked")) sDicek = JNI_FALSE;
        jboolean sTekan = JNI_FALSE;
        if (gMidIsPressed != nullptr)
        {
            sTekan = env->CallBooleanMethod(gSaveBtnRef, gMidIsPressed);
            if (cekErrorJNI(env, "save isPressed")) sTekan = JNI_FALSE;
        }
        bool klikSimpan = (sTekan == JNI_TRUE && !gSaveWasPressed) || (sDicek == JNI_TRUE);
        gSaveWasPressed = (sTekan == JNI_TRUE);
        if (sDicek == JNI_TRUE)
        {
            env->CallVoidMethod(gSaveBtnRef, gMidSetChecked, JNI_FALSE);
            cekErrorJNI(env, "save setChecked(false)");
        }
        if (klikSimpan)
        {
            gDragModeAktif.store(false);
            terapkanModeGeserDiUI(env, false);
            gMintaKunciModeGeser.store(true);
            gSaveWasPressed = false;
            if (gBisaDoVibro) aml->DoVibro(30);
            if (gBisaShowToast) aml->ShowToast(false, "Posisi tombol tersimpan & terkunci!");
        }
        return;
    }

    // 3) Poll normal (rising-edge agar tahan tombol saat CD=0.0s tidak spam 35x)
    std::int64_t sekarangMs = waktuSekarangMs();
    float cooldownJutsu[JUMLAH_JUTSU] = { gShunshin.cooldown, gShinra.cooldown, gKaton.cooldown, 0.0f };

    for (int i = 0; i < JUMLAH_JUTSU; ++i)
    {
        jobject btn = gBtnRef[i];
        if (btn == nullptr) continue;

        jboolean dicek = env->CallBooleanMethod(btn, gMidIsChecked);
        if (cekErrorJNI(env, "isChecked")) continue;

        jboolean ditekan = JNI_FALSE;
        if (gMidIsPressed != nullptr)
        {
            ditekan = env->CallBooleanMethod(btn, gMidIsPressed);
            if (cekErrorJNI(env, "isPressed")) ditekan = JNI_FALSE;
        }

        bool picu = false;
        if (ditekan == JNI_TRUE)
        {
            if (!gBtnWasPressed[i])
            {
                gBtnWasPressed[i] = true;
                gBtnFiredWhileHeld[i] = true;
                picu = true;
            }
        }
        else
        {
            if (dicek == JNI_TRUE && !gBtnFiredWhileHeld[i])
            {
                picu = true;
            }
            gBtnWasPressed[i] = false;
            gBtnFiredWhileHeld[i] = false;
        }

        if (dicek == JNI_TRUE)
        {
            env->CallVoidMethod(btn, gMidSetChecked, JNI_FALSE);
            cekErrorJNI(env, "setChecked(false)");
        }

        if (i == 3)
        {
            // Hindari echo rilis ToggleButton jika sentuhan jari sudah diproses oleh prosesProbeTouch
            bool hanyaEchoRilis = (ditekan != JNI_TRUE && dicek == JNI_TRUE &&
                                   (sekarangMs - gKamuiLastTouchHitMs.load() < 350));
            if (picu && !hanyaEchoRilis)
            {
                int noKetuk = gJumlahKetuk[3].fetch_add(1) + 1;
                if (gBisaDoVibro) aml->DoVibro(25);
                gMintaToggleKamui.store(true);

                char buf[120];
                std::snprintf(buf, sizeof(buf), "TOMBOL DIKETUK: Kamui (toggle #%d)", noKetuk);
                tulisLogTombol(buf);
            }

            int stateSekarang = gKamuiActive.load() ? 1 : 0;
            if (stateSekarang != gKamuiVisualStateUi)
            {
                terapkanVisualKamuiDiUI(env, stateSekarang == 1);
            }
            continue;
        }

        if (picu && sekarangMs >= gCooldownSampaiMs[i].load())
        {
            std::int64_t cdMs = (cooldownJutsu[i] > 0.0f)
                ? static_cast<std::int64_t>(std::llround(static_cast<double>(cooldownJutsu[i]) * 1000.0))
                : 0;
            gCooldownSampaiMs[i].store(sekarangMs + cdMs);
            int noKetuk = gJumlahKetuk[i].fetch_add(1) + 1;

            if (gBisaDoVibro) aml->DoVibro(25);

            if (i == 0)      gMintaShunshin.store(true);
            else if (i == 1) gMintaShinra.store(true);
            else if (i == 2) gMintaKaton.store(true);

            char buf[140];
            std::snprintf(buf, sizeof(buf), "TOMBOL DIKETUK: %s (total #%d, CD=%.1fs)",
                gNamaJutsu[i], noKetuk, cooldownJutsu[i]);
            tulisLogTombol(buf);
        }

        double sisa = static_cast<double>(gCooldownSampaiMs[i].load() - sekarangMs) / 1000.0;
        int detikTampil = (sisa >= 0.5) ? static_cast<int>(std::ceil(sisa)) : 0;
        if (detikTampil != gDetikTerakhir[i])
        {
            gDetikTerakhir[i] = detikTampil;
            if (detikTampil > 0)
            {
                char labelCd[16];
                std::snprintf(labelCd, sizeof(labelCd), "%ds", detikTampil);
                setTeksTombol(env, btn, labelCd);
                if (gMidSetAlpha) env->CallVoidMethod(btn, gMidSetAlpha, static_cast<jfloat>(gAlphaSiap * 0.45f));
            }
            else
            {
                setTeksTombol(env, btn, gLabelSiap[i]);
                if (gMidSetAlpha) env->CallVoidMethod(btn, gMidSetAlpha, static_cast<jfloat>(gAlphaSiap));

            }
        }
    }
}

// =======================================================
// 6. HOOK CGame::Process() (DETAK JANTUNG GAME)
// =======================================================
static bool gSudahProbeStream = false;

static void probeBlokStreaming()
{
    if (gSudahProbeStream) return;
    if (gFnFindPlayerPed == nullptr || gFnFindPlayerPed(0) == nullptr) return;
    gSudahProbeStream = true;

    void* handle = (aml != nullptr) ? aml->GetLibHandle("libGTASA.so") : nullptr;
    if (handle == nullptr) handle = dlopen("libGTASA.so", RTLD_NOLOAD);
    if (handle == nullptr)
    {
        tulisLogTombol("STREAM_LOAD GAGAL: handle libGTASA.so NULL");
        return;
    }

    auto ambilSym = [handle](const char* s) -> std::uintptr_t {
        std::uintptr_t addr = (aml != nullptr) ? aml->GetSym(handle, s) : 0;
        if (addr == 0) addr = reinterpret_cast<std::uintptr_t>(dlsym(handle, s));
        return addr;
    };

    using FnGetBlkIdx = int (*)(const char*);
    using FnGetBlk    = void* (*)(const char*);
    using FnGetRefs   = int (*)(int);
    using FnAddRef    = void (*)(int);
    using FnReqModel  = void (*)(int, int);
    using FnLoadAll   = void (*)(bool);

    auto fnGetBlkIdx = reinterpret_cast<FnGetBlkIdx>(ambilSym("_ZN12CAnimManager22GetAnimationBlockIndexEPKc"));
    auto fnGetBlk    = reinterpret_cast<FnGetBlk>(ambilSym("_ZN12CAnimManager17GetAnimationBlockEPKc"));
    auto fnGetRefs   = reinterpret_cast<FnGetRefs>(ambilSym("_ZN12CAnimManager21GetNumRefsToAnimBlockEi"));
    auto fnAddRef    = reinterpret_cast<FnAddRef>(ambilSym("_ZN12CAnimManager15AddAnimBlockRefEi"));
    auto fnReqModel  = reinterpret_cast<FnReqModel>(ambilSym("_ZN10CStreaming12RequestModelEii"));
    auto fnLoadAll   = reinterpret_cast<FnLoadAll>(ambilSym("_ZN10CStreaming22LoadAllRequestedModelsEb"));
    auto pNumBlk     = reinterpret_cast<int*>(ambilSym("_ZN12CAnimManager16ms_numAnimBlocksE"));
    std::uintptr_t infoBase = ambilSym("_ZN10CStreaming16ms_aInfoForModelE");

    int numBlk = -1;
    if (pNumBlk != nullptr) bacaMemAman(reinterpret_cast<std::uintptr_t>(pNumBlk), &numBlk, sizeof(numBlk));

    std::uint32_t reqOp[4] = {};
    if (fnReqModel != nullptr && bacaMemAman(reinterpret_cast<std::uintptr_t>(fnReqModel), reqOp, sizeof(reqOp)))
    {
        char dBuf[160];
        std::snprintf(dBuf, sizeof(dBuf),
                      "STREAM_DIAG numBlk=%d infoBase=0x%llX req=%d load=%d reqOp=%08X,%08X,%08X,%08X",
                      numBlk, static_cast<unsigned long long>(infoBase),
                      (fnReqModel != nullptr) ? 1 : 0, (fnLoadAll != nullptr) ? 1 : 0,
                      static_cast<unsigned>(reqOp[0]), static_cast<unsigned>(reqOp[1]),
                      static_cast<unsigned>(reqOp[2]), static_cast<unsigned>(reqOp[3]));
        tulisLogTombol(dBuf);
    }
    else
    {
        char dBuf[128];
        std::snprintf(dBuf, sizeof(dBuf),
                      "STREAM_DIAG numBlk=%d infoBase=0x%llX req=%d load=%d",
                      numBlk, static_cast<unsigned long long>(infoBase),
                      (fnReqModel != nullptr) ? 1 : 0, (fnLoadAll != nullptr) ? 1 : 0);
        tulisLogTombol(dBuf);
    }
    // Resolver universal: baca ms_aInfoForModel live (GOT) + cari base ID IFP dinamis
    const char* infoSrc = "sym";
    std::uintptr_t setDelAddr = ambilSym("_ZN10CStreaming19SetModelIsDeletableEi");
    if (setDelAddr != 0)
    {
        std::uintptr_t cleanSetDel = setDelAddr & 0x00FFFFFFFFFFFFFFULL;
        std::uint32_t op[4] = {};
        if (bacaMemAman(cleanSetDel, op, sizeof(op)) &&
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
                    static_cast<std::int64_t>(cleanSetDel & ~static_cast<std::uintptr_t>(0xFFFu)) + (imm << 12));
                std::uintptr_t ldrOff = static_cast<std::uintptr_t>((op[1] >> 10) & 0xFFFu) * 8u;
                std::uintptr_t ptrVal = 0;
                if (bacaMemAman(page + ldrOff, &ptrVal, sizeof(ptrVal)))
                {
                    std::uintptr_t cleanPtr = ptrVal & 0x00FFFFFFFFFFFFFFULL;
                    if (cleanPtr > 0x10000ULL && (cleanPtr & 3u) == 0u)
                    {
                        unsigned char r400[20] = {}, r411[20] = {};
                        bool ok400 = bacaMemAman(cleanPtr + 400u * 20u, r400, 20);
                        bool ok411 = bacaMemAman(cleanPtr + 411u * 20u, r411, 20);
                        std::uint32_t cd400 = 0, cd411 = 0;
                        if (ok400) std::memcpy(&cd400, r400 + 12, 4);
                        if (ok411) std::memcpy(&cd411, r411 + 12, 4);
                        if ((ok400 && cd400 > 0 && cd400 < 50000u && r400[7] < 16u && r400[16] <= 4u) ||
                            (ok411 && cd411 > 0 && cd411 < 50000u && r411[7] < 16u && r411[16] <= 4u))
                        {
                            infoBase = cleanPtr;
                            infoSrc = "got";
                        }
                    }
                }
            }
        }
    }

    int iPed = (fnGetBlkIdx != nullptr) ? fnGetBlkIdx("ped") : -1;
    int iBom = (fnGetBlkIdx != nullptr) ? fnGetBlkIdx("bomber") : -1;
    int iFtc = (fnGetBlkIdx != nullptr) ? fnGetBlkIdx("fight_c") : -1;
    int iRio = (fnGetBlkIdx != nullptr) ? fnGetBlkIdx("riot") : -1;

    int scanBlk = (numBlk > 0) ? ((numBlk <= 512) ? numBlk : 512) : 160;
    if (iBom >= scanBlk) scanBlk = iBom + 1;
    if (iFtc >= scanBlk) scanBlk = iFtc + 1;
    if (iRio >= scanBlk) scanBlk = iRio + 1;
    if (scanBlk > 512) scanBlk = 512;

    static unsigned char blkLoaded[512];
    bool blkStrideOk = false;
    if (fnGetBlk != nullptr && iPed == 0 && iBom > 0 && iFtc > 0 && iRio > 0)
    {
        std::uintptr_t pPed = reinterpret_cast<std::uintptr_t>(fnGetBlk("ped")) & 0x00FFFFFFFFFFFFFFULL;
        std::uintptr_t pBom = reinterpret_cast<std::uintptr_t>(fnGetBlk("bomber")) & 0x00FFFFFFFFFFFFFFULL;
        std::uintptr_t pFtc = reinterpret_cast<std::uintptr_t>(fnGetBlk("fight_c")) & 0x00FFFFFFFFFFFFFFULL;
        std::uintptr_t pRio = reinterpret_cast<std::uintptr_t>(fnGetBlk("riot")) & 0x00FFFFFFFFFFFFFFULL;
        if (pPed != 0 && pBom > pPed && pFtc > pPed && pRio > pPed &&
            (pBom - pPed) == static_cast<std::uintptr_t>(iBom) * 32u &&
            (pFtc - pPed) == static_cast<std::uintptr_t>(iFtc) * 32u &&
            (pRio - pPed) == static_cast<std::uintptr_t>(iRio) * 32u)
        {
            blkStrideOk = true;
            for (int k = 0; k < scanBlk; ++k)
            {
                unsigned char ld = 0;
                blkLoaded[k] = bacaMemAman(pPed + static_cast<std::uintptr_t>(k) * 32u + 0x10u, &ld, 1)
                    ? static_cast<unsigned char>(ld ? 1 : 0) : 255u;
            }
        }
    }

    int bestBase = -1, bestScore = -1, secondScore = -1;
    int bestNz = 0, bestLm = 0, bestMm = 0, bestExCd = 0, bestPed0 = 0, bestPrev = 0;

    auto evalBase = [&](const unsigned char* basePtr,
                        int* outNz, int* outLm, int* outMm,
                        int* outExCd, int* outPed0, int* outPrev) -> int {
        const unsigned char* eB = basePtr + static_cast<std::size_t>(iBom) * 20u;
        const unsigned char* eF = basePtr + static_cast<std::size_t>(iFtc) * 20u;
        const unsigned char* eR = basePtr + static_cast<std::size_t>(iRio) * 20u;
        std::uint32_t cdB = 0, cdF = 0, cdR = 0;
        std::memcpy(&cdB, eB + 12, 4);
        std::memcpy(&cdF, eF + 12, 4);
        std::memcpy(&cdR, eR + 12, 4);
        if (cdB == 0 || cdB >= 50000u || eB[7] >= 16u || eB[16] > 4u) return -1;
        if (cdF == 0 || cdF >= 50000u || eF[7] >= 16u || eF[16] > 4u) return -1;
        if (cdR == 0 || cdR >= 50000u || eR[7] >= 16u || eR[16] > 4u) return -1;
        if (eB[7] != eF[7] || eF[7] != eR[7]) return -1;
        unsigned char tImg = eB[7];

        int nonzero = 0, loadedMatch = 0, mismatch = 0;
        for (int k = 1; k < scanBlk; ++k)
        {
            const unsigned char* ek = basePtr + static_cast<std::size_t>(k) * 20u;
            std::uint32_t cdk = 0;
            std::memcpy(&cdk, ek + 12, 4);
            if (cdk > 0 && cdk < 50000u && ek[7] == tImg && ek[16] <= 4u) ++nonzero;
            if (blkStrideOk && blkLoaded[k] <= 1u)
            {
                bool infoLoaded = (ek[16] == 1);
                bool animLoaded = (blkLoaded[k] == 1);
                if (infoLoaded != animLoaded) ++mismatch;
                else if (animLoaded) ++loadedMatch;
            }
        }
        int minNonzero = (scanBlk > 4) ? ((scanBlk * 3) / 4) : 1;
        if (nonzero < minNonzero || mismatch > 2) return -1;

        int exactCd = ((cdB == 13u) ? 1 : 0) + ((cdF == 43u) ? 1 : 0) + ((cdR == 33u) ? 1 : 0);
        std::uint32_t cdPed = 0;
        if (iPed >= 0) std::memcpy(&cdPed, basePtr + static_cast<std::size_t>(iPed) * 20u + 12, 4);
        int pedCd0 = (iPed >= 0 && cdPed == 0) ? 1 : 0;

        const unsigned char* ePrev = basePtr - 20u;
        std::uint32_t cdPrev = 0;
        std::memcpy(&cdPrev, ePrev + 12, 4);
        int prevDiff = (cdPrev == 0 || ePrev[7] != tImg) ? 1 : 0;

        *outNz = nonzero;
        *outLm = loadedMatch;
        *outMm = mismatch;
        *outExCd = exactCd;
        *outPed0 = pedCd0;
        *outPrev = prevDiff;
        return exactCd * 1000 + loadedMatch * 25 + nonzero * 2 + pedCd0 * 20 + prevDiff * 15 - mismatch * 100;
    };

    if (infoBase != 0 && iBom >= 0 && iFtc >= 0 && iRio >= 0 &&
        iBom < scanBlk && iFtc < scanBlk && iRio < scanBlk)
    {
        constexpr int kScanStart = 25000;
        constexpr int kMaxScan   = 20000;
        constexpr int kChunk     = 256;
        constexpr int kWinCap    = 1024;
        static unsigned char win[kWinCap * 20u];

        int curWinId = kScanStart;
        int winLen = 0;
        bool eof = false;

        while (!eof && curWinId < kScanStart + kMaxScan)
        {
            while (winLen < kWinCap && curWinId + winLen < kScanStart + kMaxScan && !eof)
            {
                int toRead = kWinCap - winLen;
                if (toRead > kChunk) toRead = kChunk;
                int remainScan = (kScanStart + kMaxScan) - (curWinId + winLen);
                if (toRead > remainScan) toRead = remainScan;
                std::uintptr_t addr = infoBase + static_cast<std::uintptr_t>(curWinId + winLen) * 20u;
                unsigned char* dst = win + static_cast<std::size_t>(winLen) * 20u;
                if (bacaMemAman(addr, dst, static_cast<std::size_t>(toRead) * 20u))
                {
                    winLen += toRead;
                }
                else
                {
                    for (int s = 0; s < toRead; ++s)
                    {
                        if (!bacaMemAman(addr + static_cast<std::size_t>(s) * 20u,
                                         dst + static_cast<std::size_t>(s) * 20u, 20u))
                        {
                            eof = true;
                            break;
                        }
                        ++winLen;
                    }
                    if (!eof) eof = true;
                }
            }

            int maxOff = winLen - scanBlk;
            for (int off = 1; off <= maxOff; ++off)
            {
                int nz = 0, lm = 0, mm = 0, exCd = 0, ped0 = 0, prev = 0;
                int sc = evalBase(win + static_cast<std::size_t>(off) * 20u,
                                  &nz, &lm, &mm, &exCd, &ped0, &prev);
                if (sc >= 0)
                {
                    if (sc > bestScore)
                    {
                        secondScore = bestScore;
                        bestScore = sc;
                        bestBase = curWinId + off;
                        bestNz = nz;
                        bestLm = lm;
                        bestMm = mm;
                        bestExCd = exCd;
                        bestPed0 = ped0;
                        bestPrev = prev;
                    }
                    else if (sc > secondScore)
                    {
                        secondScore = sc;
                    }
                }
            }

            if (eof || curWinId + winLen >= kScanStart + kMaxScan) break;
            int keep = scanBlk;
            if (winLen <= keep) break;
            int drop = winLen - keep;
            std::memmove(win, win + static_cast<std::size_t>(drop) * 20u,
                         static_cast<std::size_t>(keep) * 20u);
            curWinId += drop;
            winLen = keep;
        }
    }

    char resBuf[256];
    std::snprintf(resBuf, sizeof(resBuf),
                  "IFP_BASE_RESOLVE src=%s info=0x%llX base=%d score=%d second=%d nz=%d/%d lm=%d mm=%d exCd=%d ped0=%d prev=%d",
              infoSrc, static_cast<unsigned long long>(infoBase),
                  bestBase, bestScore, secondScore,
                  bestNz, scanBlk - 1, bestLm, bestMm, bestExCd, bestPed0, bestPrev);
    tulisLogTombol(resBuf);

    int kIfpBaseId = -1;
    bool baseOk = (bestBase > 0) &&
                  ((bestExCd == 3 && bestMm <= 1) ||
                   (bestScore >= scanBlk && bestScore > secondScore));
    if (baseOk)
    {
        kIfpBaseId = bestBase;
    }
    else
    {
        tulisLogTombol("IFP_BASE_FAIL: tidak cukup yakin, skip RequestModel demi aman.");
        infoBase = 0;
    }

    constexpr int kReqFlags  = 0x02 | 0x08 | 0x10; // GAME_REQUIRED | KEEP_IN_MEMORY | PRIORITY

    const char* target[] = { "ped", "riot", "fight_c", "bomber" };
    constexpr int kJmlTarget = 4;
    bool perluLoad = false;

    for (int i = 0; i < kJmlTarget; ++i)
    {
        int idx = (fnGetBlkIdx != nullptr) ? fnGetBlkIdx(target[i]) : -1;
        void* blk = (fnGetBlk != nullptr) ? fnGetBlk(target[i]) : nullptr;
        unsigned char ld = 0;
        bool adaLoaded = (blk != nullptr && bacaMemAman(reinterpret_cast<std::uintptr_t>(blk) + 0x10, &ld, 1));

        if (adaLoaded && ld == 0 && idx >= 0 && (numBlk <= 0 || idx < numBlk) &&
            infoBase != 0 && fnReqModel != nullptr && fnLoadAll != nullptr)
        {
            unsigned char raw[20] = {};
            int modelId = kIfpBaseId + idx;
            std::uintptr_t entry = infoBase + static_cast<std::uintptr_t>(modelId) * 20u;
            if (bacaMemAman(entry, raw, sizeof(raw)))
            {
                std::uint32_t cdSize = 0;
                std::memcpy(&cdSize, raw + 12, 4);
                unsigned char imgId = raw[7];
                unsigned char state = raw[16];
                if (cdSize > 0 && cdSize < 50000u && imgId < 16u && state <= 4u)
                {
                    fnReqModel(modelId, kReqFlags);
                    perluLoad = true;
                    char rqBuf[128];
                    std::snprintf(rqBuf, sizeof(rqBuf),
                                  "STREAM_REQ [%s] modelId=%d cdSize=%u stateAwal=%u",
                                  target[i], modelId, static_cast<unsigned>(cdSize),
                                  static_cast<unsigned>(state));
                    tulisLogTombol(rqBuf);
                }
                else
                {
                    char hex[64] = {};
                    int pos = 0;
                    for (int b = 0; b < 20 && pos < static_cast<int>(sizeof(hex)) - 3; ++b)
                        pos += std::snprintf(hex + pos, sizeof(hex) - pos, "%02X", raw[b]);
                    char skBuf[224];
                    std::snprintf(skBuf, sizeof(skBuf),
                                  "STREAM_SKIP_ENTRY [%s] idx=%d modelId=%d cdSize=%u imgId=%u state=%u info20=%s",
                                  target[i], idx, modelId, static_cast<unsigned>(cdSize),
                                  static_cast<unsigned>(imgId), static_cast<unsigned>(state), hex);
                    tulisLogTombol(skBuf);
                }
            }
            else
            {
                char skBuf[128];
                std::snprintf(skBuf, sizeof(skBuf),
                              "STREAM_SKIP_READ [%s] modelId=%d entry=0x%llX",
                              target[i], modelId, static_cast<unsigned long long>(entry));
                tulisLogTombol(skBuf);
            }
        }
        else if (i > 0 && (!adaLoaded || ld == 0))
        {
            char skBuf[192];
            std::snprintf(skBuf, sizeof(skBuf),
                          "STREAM_SKIP_COND [%s] idx=%d adaLoaded=%d ld=%d numBlk=%d infoBase=0x%llX",
                          target[i], idx, adaLoaded ? 1 : 0, static_cast<int>(ld),
                          numBlk, static_cast<unsigned long long>(infoBase));
            tulisLogTombol(skBuf);
        }
    }


    if (perluLoad && fnLoadAll != nullptr)
    {
        fnLoadAll(true);
    }

    const char* candPed[] = {
        "JUMP_land", "FALL_land", "FALL_collapse", "FALL_front", "FALL_glide",
        "EV_dive", "EV_step", "Crouch_Roll_L", "Crouch_Roll_R", "WEAPON_crouch",
        "JUMP_glide", "run_stop", "run_stopR", "KO_skid_front"
    };
    const char* candRiot[] = {
        "RIOT_ANGRY", "RIOT_ANGRY_B", "RIOT_challenge", "RIOT_CHANT",
        "RIOT_PUNCHES", "RIOT_shout", "RIOT_FUKU"
    };
    const char* candFightC[] = {
        "FightC_G", "FightC_1", "FightC_2", "FightC_3",
        "FightC_block", "FightC_Spar", "FightC_Idle", "FightC_M"
    };
    const char* candBomber[] = {
        "BOM_Plant_Crouch_Out", "BOM_Plant_Crouch_In", "BOM_Plant_2Idle",
        "BOM_Plant", "BOM_Plant_In", "BOM_Plant_Loop"
    };

    const char** cands[kJmlTarget] = { candPed, candRiot, candFightC, candBomber };
    int candCounts[kJmlTarget] = {
        static_cast<int>(sizeof(candPed) / sizeof(candPed[0])),
        static_cast<int>(sizeof(candRiot) / sizeof(candRiot[0])),
        static_cast<int>(sizeof(candFightC) / sizeof(candFightC[0])),
        static_cast<int>(sizeof(candBomber) / sizeof(candBomber[0]))
    };

    for (int i = 0; i < kJmlTarget; ++i)
    {
        int idx = (fnGetBlkIdx != nullptr) ? fnGetBlkIdx(target[i]) : -1;
        void* blk = (fnGetBlk != nullptr) ? fnGetBlk(target[i]) : nullptr;
        unsigned char ld = 0;
        int bLoaded = (blk != nullptr && bacaMemAman(reinterpret_cast<std::uintptr_t>(blk) + 0x10, &ld, 1))
                          ? static_cast<int>(ld) : -1;
        int stateAkhir = -1;
        if (infoBase != 0 && idx >= 0)
        {
            unsigned char st = 0;
            std::uintptr_t entry = infoBase + static_cast<std::uintptr_t>(kIfpBaseId + idx) * 20u;
            if (bacaMemAman(entry + 16, &st, 1)) stateAkhir = static_cast<int>(st);
        }

        if (i > 0 && bLoaded == 1 && idx >= 0 && fnAddRef != nullptr)
        {
            fnAddRef(idx);
        }
        int refs = (fnGetRefs != nullptr && idx >= 0) ? fnGetRefs(idx) : -1;

        char stBuf[160];
        std::snprintf(stBuf, sizeof(stBuf),
                      "STREAM_LOAD [%s] idx=%d loaded=%d refs=%d state=%d",
                      target[i], idx, bLoaded, refs, stateAkhir);
        tulisLogTombol(stBuf);

        if (bLoaded == 1 && gFnGetAnimFromBlock != nullptr && blk != nullptr)
        {
            for (int c = 0; c < candCounts[i]; ++c)
            {
                void* hier = gFnGetAnimFromBlock(cands[i][c], blk);
                if (hier != nullptr)
                {
                    float dur = -1.0f;
                    unsigned char rawDur[4] = {};
                    if (bacaMemAman(reinterpret_cast<std::uintptr_t>(hier) + 0x18, rawDur, 4))
                        std::memcpy(&dur, rawDur, 4);
                    char cBuf[128];
                    std::snprintf(cBuf, sizeof(cBuf), "ANIM_CAND %s/%s dur=%.2fs",
                                  target[i], cands[i][c], dur);
                    tulisLogTombol(cBuf);
                }
            }
        }
    }
}

            
            static void Hook_CGameProcess()
{
    if (Orig_CGameProcess != nullptr)
    {
        Orig_CGameProcess();
    }

    if (!gGameLoopPernahJalan)
    {
        gGameLoopPernahJalan = true;
        tulisLogTombol("CGame::Process() berjalan! Siap memasang tombol...");
    }

        if (!gUmum.aktif || aml == nullptr || !gBisaPushUI) return;

            double sekarang = waktuSekarangDetik();

    if (gMintaShunshin.exchange(false) && (sekarang - gWaktuHitTombol[0] >= 0.06))
    {
        gWaktuHitTombol[0] = sekarang;
        jalankanShunshin();
    }
    if (gMintaShinra.exchange(false) && (sekarang - gWaktuHitTombol[1] >= 0.06))
    {
        gWaktuHitTombol[1] = sekarang;
        jalankanShinra();
    }
    if (gMintaKaton.exchange(false) && (sekarang - gWaktuHitTombol[2] >= 0.06))
    {
        gWaktuHitTombol[2] = sekarang;
        mulaiKaton(sekarang);
    }
        void* cjKamui = (gFnFindPlayerPed != nullptr) ? gFnFindPlayerPed(0) : nullptr;
    if (gMintaToggleKamui.exchange(false))
    {
        OnKamuiButtonTap(sekarang, cjKamui);
    }

    int frameNow = gKamuiFrameCounter.fetch_add(1) + 1;

    // Grace untuk kendaraan yang baru saja ditinggal turun oleh CJ saat Kamui ON
    int exitGrace = gKamuiExitVehGrace.load();
    if (exitGrace > 0)
    {
        if (exitGrace == 1)
        {
            gKamuiExitVehGrace.store(0);
            gKamuiExitVehPtr.store(nullptr);
            gKamuiExitTrlPtr.store(nullptr);
            gKamuiExitVehHoldGround.store(false);
            gKamuiExitTrlHoldGround.store(false);
            gKamuiExitVehAdaGroundZ = false;
            gKamuiExitTrlAdaGroundZ = false;
        }
        else
        {
            gKamuiExitVehGrace.store(exitGrace - 1);
            void* exVeh = gKamuiExitVehPtr.load();
            if (exVeh != nullptr)
            {
                jagaBatasZKamuiVeh(exVeh, gKamuiExitVehKind.load(),
                                   gKamuiExitVehPosX, gKamuiExitVehPosY, gKamuiExitVehPosZ,
                                   gKamuiExitVehBottomOff, gKamuiExitVehHoldGround,
                                   gKamuiExitVehAdaGroundZ, gKamuiExitVehLastGroundZ,
                                   gKamuiExitVehCalibFromGround, gKamuiLastVehEmergencyTp,
                                   sekarang, false, false);
            }
            void* exTrl = gKamuiExitTrlPtr.load();
            if (exTrl != nullptr)
            {
                jagaBatasZKamuiVeh(exTrl, gKamuiExitTrlKind.load(),
                                   gKamuiExitTrlPosX, gKamuiExitTrlPosY, gKamuiExitTrlPosZ,
                                   gKamuiExitTrlBottomOff, gKamuiExitTrlHoldGround,
                                   gKamuiExitTrlAdaGroundZ, gKamuiExitTrlLastGroundZ,
                                   gKamuiExitTrlCalibFromGround, gKamuiLastTrlEmergencyTp,
                                   sekarang, true, false);
            }
        }
    }

    int grace = gKamuiTransitionGrace.load();
    if (gKamuiActive.load())
    {
        void* cachedPlayer = gKamuiPlayerPtr.load();
        if (!gKamui.aktif || cjKamui == nullptr || (cachedPlayer != nullptr && cjKamui != cachedPlayer))
        {
            SetKamuiState(false, nullptr, "KAMUI: FORCE OFF (player invalid/respawn)", true);
        }
        else
        {
            gKamuiPlayerPtr.store(cjKamui);
            bool  prevInVeh = gKamuiInVehicle.load();
            void* prevVeh   = gKamuiVehiclePtr.load();
            void* prevTrl   = gKamuiTrailerPtr.load();
            void* vehNow    = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
            bool  inVeh     = (vehNow != nullptr);
            gKamuiInVehicle.store(inVeh);

            if (inVeh && (!prevInVeh || vehNow != prevVeh))
            {
                if (prevVeh != nullptr && prevVeh != vehNow)
                {
                    simpanKeExitVehGrace(prevVeh, prevTrl);
                }
                else if (vehNow == gKamuiExitVehPtr.load())
                {
                    gKamuiExitVehGrace.store(0);
                    gKamuiExitVehPtr.store(nullptr);
                    gKamuiExitTrlPtr.store(nullptr);
                }
                inisialisasiKendaraanKamui(vehNow, sekarang, "KAMUI_VEH_ENTER");
            }
            else if (!inVeh && prevInVeh)
            {
                if (prevVeh != nullptr)
                {
                    simpanKeExitVehGrace(prevVeh, prevTrl);
                }
                resetStateKendaraanKamui();
                gKamuiAdaGroundZ = false;
                gKamuiLastGroundZ = 0.0f;
                tulisLogTombol("KAMUI_VEH_EXIT: kembali ke mode jalan kaki (exit-grace aktif)");
            }

            if (inVeh && vehNow != nullptr)
            {
                jagaBatasZKamuiVeh(vehNow, gKamuiVehKind.load(),
                                   gKamuiVehPosX, gKamuiVehPosY, gKamuiVehPosZ,
                                   gKamuiVehBottomOff, gKamuiHoldGround,
                                   gKamuiAdaGroundZ, gKamuiLastGroundZ,
                                   gKamuiVehCalibFromGround, gKamuiLastVehEmergencyTp,
                                   sekarang, false, true);
                 cetakRingkasanKamuiV5(sekarang);
                 
                // Deteksi / pantau trailer atau mobil yang diderek
                CVector vPos = { gKamuiVehPosX.load(), gKamuiVehPosY.load(), gKamuiVehPosZ.load() };
                void* trlNow = cariTrailerTerhubungAman(vehNow, vPos, sekarang);
                if (trlNow != nullptr)
                {
                    if (trlNow != gKamuiTrailerPtr.load())
                    {
                        int trlKind = klasifikasiKendaraanKamui(trlNow);
                        float trlOff = hitungBottomOffsetKendaraan(trlNow, trlKind, nullptr);
                        gKamuiTrailerPtr.store(trlNow);
                        gKamuiTrlKind.store(trlKind);
                        gKamuiTrlBottomOff.store(trlOff);
                        gKamuiTrlAdaGroundZ = false;
                        gKamuiTrlCalibFromGround = false;
                        gKamuiTrlHoldGround.store(false);
                        char tBuf[140];
                        std::snprintf(tBuf, sizeof(tBuf),
                            "KAMUI_VEH_TRAILER: TERDETEKSI kind=%s bOff=%.2f offT=%d/%d",
                            namaJenisKendaraanKamui(trlKind), trlOff,
                            gKamuiOffTrailerCache, gKamuiOffTractorCache);
                        tulisLogTombol(tBuf);
                    }
                    jagaBatasZKamuiVeh(trlNow, gKamuiTrlKind.load(),
                                       gKamuiTrlPosX, gKamuiTrlPosY, gKamuiTrlPosZ,
                                       gKamuiTrlBottomOff, gKamuiTrlHoldGround,
                                       gKamuiTrlAdaGroundZ, gKamuiTrlLastGroundZ,
                                       gKamuiTrlCalibFromGround, gKamuiLastTrlEmergencyTp,
                                       sekarang, true, true);
                }
            }
            else
            {
                jagaBatasZKamui(cjKamui, sekarang);
            }
        }
    }
    else if (grace > 0)
    {
        if (gKamuiInVehicle.load() && gKamuiVehiclePtr.load() != nullptr)
        {
            void* cachedVeh = gKamuiVehiclePtr.load();
            void* vehNow    = (gFnFindPlayerVehicle != nullptr) ? gFnFindPlayerVehicle(0, false) : nullptr;
            bool masihOverlap = (frameNow - gKamuiLastOverlapFrame.load() <= 3);
            ++gKamuiVehGraceElapsed;

            if (vehNow != cachedVeh)
            {
                // CJ turun saat grace berlangsung -> pindahkan perlindungan ke exit-veh-grace
                simpanKeExitVehGrace(cachedVeh, gKamuiTrailerPtr.load());
                resetStateKendaraanKamui();
                gKamuiInVehicle.store(false);
                gKamuiTransitionGrace.store(0);
                gKamuiAdaGroundZ  = false;
                gKamuiLastGroundZ = 0.0f;
                tulisLogTombol("KAMUI_VEH_GRACE: CJ turun, lanjut di exit-grace");
            }
            else
            {
                jagaBatasZKamuiVeh(cachedVeh, gKamuiVehKind.load(),
                                   gKamuiVehPosX, gKamuiVehPosY, gKamuiVehPosZ,
                                   gKamuiVehBottomOff, gKamuiHoldGround,
                                   gKamuiAdaGroundZ, gKamuiLastGroundZ,
                                   gKamuiVehCalibFromGround, gKamuiLastVehEmergencyTp,
                                   sekarang, false, true);
                void* trl = gKamuiTrailerPtr.load();
                if (trl != nullptr)
                {
                    jagaBatasZKamuiVeh(trl, gKamuiTrlKind.load(),
                                       gKamuiTrlPosX, gKamuiTrlPosY, gKamuiTrlPosZ,
                                       gKamuiTrlBottomOff, gKamuiTrlHoldGround,
                                       gKamuiTrlAdaGroundZ, gKamuiTrlLastGroundZ,
                                       gKamuiTrlCalibFromGround, gKamuiLastTrlEmergencyTp,
                                       sekarang, true, true);
                }

                if (masihOverlap && gKamuiVehGraceElapsed < kKamuiVehGraceMaxFrames)
                {
                    gKamuiVehQuietFrames = 0;
                    int nextG = (grace < kKamuiVehGraceHoldMin) ? kKamuiVehGraceHoldMin : grace;
                    gKamuiTransitionGrace.store(nextG);
                    if (sekarang - gKamuiLastGraceLog >= 1.0)
                    {
                        gKamuiLastGraceLog = sekarang;
                        char gBuf[128];
                        std::snprintf(gBuf, sizeof(gBuf),
                            "KAMUI_VEH_GRACE: masih overlap objek, grace ditahan (%d/%d)",
                            gKamuiVehGraceElapsed, kKamuiVehGraceMaxFrames);
                        tulisLogTombol(gBuf);
                    }
                }
                else
                {
                    ++gKamuiVehQuietFrames;
                    int nextG = grace - 1;
                    bool selesai = (nextG <= 0) ||
                                   (gKamuiVehQuietFrames >= kKamuiVehGraceQuietDone) ||
                                   (gKamuiVehGraceElapsed >= kKamuiVehGraceMaxFrames);
                    if (selesai)
                    {
                        bool kenaTimeout = (gKamuiVehGraceElapsed >= kKamuiVehGraceMaxFrames && masihOverlap);
                        gKamuiTransitionGrace.store(0);
                        gKamuiInVehicle.store(false);
                        resetStateKendaraanKamui();
                        gKamuiAdaGroundZ  = false;
                        gKamuiLastGroundZ = 0.0f;
                        tulisLogTombol(kenaTimeout
                            ? "KAMUI_VEH_GRACE: SELESAI (batas waktu aman tercapai)"
                            : "KAMUI_VEH_GRACE: SELESAI (kendaraan bersih keluar objek)");
                    }
                    else
                    {
                        gKamuiTransitionGrace.store(nextG);
                    }
                }
            }
        }
        else
        {
            if (grace == 1)
            {
                gKamuiTransitionGrace.store(0);
                gKamuiHoldGround.store(false);
                gKamuiAdaGroundZ  = false;
                gKamuiLastGroundZ = 0.0f;
            }
            else
            {
                gKamuiTransitionGrace.store(grace - 1);
                if (cjKamui != nullptr)
                    jagaBatasZKamui(cjKamui, sekarang);
            }
        }
    }

    
    prosesRantaiKaton(sekarang);
    prosesGelombangShinra(sekarang);
    prosesHapusAsapShinra(sekarang);
    prosesStopAnimJutsu(sekarang);
    if (gMintaKunciModeGeser.exchange(false))
    {
        int mask = gMaskTombolAktif.load();
        for (int i = 0; i < JUMLAH_JUTSU; ++i)
        {
            if ((mask & (1 << i)) == 0) continue;
            gTombol.posX[i] = gPosBtnX[i].load();
            gTombol.posY[i] = gPosBtnY[i].load();
        }
        gTombol.modeGeser = false;
        gDragPointerIdx = -1;
        gDragBtnIdx = -1;
        for (int i = 0; i < 5; ++i) gDragWasDown[i] = false;
        gSedangDragAtomic.store(false);
        simpanConfigKeIni();
        tulisLogTombol("DRAG_MODE: SELESAI -> ModeGeser=0 disimpan ke JutsuPack.ini");
    }

    if (gDragModeAktif.load())
    {
        prosesDragTombol();
    }
    else
    {
        prosesProbeTouch(sekarang);
    }
    probeBlokStreaming();
    

    

    if (!gTombolDibuat.load())
    {
        if (sekarang - gWaktuCobaBuat >= 1.0 && !gTaskSedangJalan.exchange(true))
        {
            gWaktuCobaBuat = sekarang;
            if (!aml->PushToJavaUIThread(buatTombolDiUI, nullptr))
            {
                gTaskSedangJalan.store(false);
                tulisLogTombol("GAGAL: PushToJavaUIThread(buatTombolDiUI) return false.");
            }
        }
    }
    else
    {
        // Poll lebih cepat (16ms) saat drag agar posisi terasa responsif, 25ms saat normal
        double intervalPoll = (gPerluUpdatePosMask.load() != 0 || gSedangDragAtomic.load()) ? 0.016 : 0.025;
        if (sekarang - gWaktuPollTerakhir >= intervalPoll && !gTaskSedangJalan.exchange(true))
        {
            gWaktuPollTerakhir = sekarang;
            if (!aml->PushToJavaUIThread(pollTombolDiUI, nullptr))
            {
                gTaskSedangJalan.store(false);
            }
        }
    }
}

// =======================================================
// 7. TITIK MULAI SAAT GAME DIBUKA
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
    char buf[120];
    std::snprintf(buf, sizeof(buf), "VTABLE %-18s slot=%zu -> %s",
        nama, slot, aman ? "AMAN" : "TIDAK ADA DI AML 1.4");
    tulisLogTombol(buf);
    return aman;
}

static void cekSemuaSlotAML()
{
    using AmlCls = std::remove_pointer<decltype(aml)>::type;
    std::size_t total = hitungSlotVtableAML();
    char head[100];
    std::snprintf(head, sizeof(head), "Jumlah slot vtable libAML.so terdeteksi: %zu", total);
    tulisLogTombol(head);

    gBisaShowToast       = cekSatuSlot("ShowToast",          total, &AmlCls::ShowToast);
    gBisaGetJNIEnv       = cekSatuSlot("GetJNIEnvironment",  total, &AmlCls::GetJNIEnvironment);
    gBisaDoVibro         = cekSatuSlot("DoVibro(int)",       total, static_cast<void (AmlCls::*)(int)>(&AmlCls::DoVibro));
    gBisaPushUI          = cekSatuSlot("PushToJavaUIThread", total, &AmlCls::PushToJavaUIThread);
    gBisaDisplaySize     = cekSatuSlot("GetDisplaySize",     total, &AmlCls::GetDisplaySize);
    gBisaCurrentActivity = cekSatuSlot("GetCurrentActivity", total, &AmlCls::GetCurrentActivity);
    gBisaDisplayDPI      = cekSatuSlot("GetDisplayDPI",      total, &AmlCls::GetDisplayDPI);
    gBisaForeground      = cekSatuSlot("IsAppInForeground",  total, &AmlCls::IsAppInForeground);
}
extern "C" void OnModLoad()

{
    if (aml == nullptr) return;

    const char* rawPath = aml->GetConfigPath();
    if (rawPath == nullptr || rawPath[0] == '\0') return;

    std::string folderConfig(rawPath);
    if (folderConfig.back() != '/') folderConfig += '/';

    gPathIni = folderConfig + "JutsuPack.ini";
    std::string pathStatus = folderConfig + "JutsuPack_status.txt";
    gPathLogTombol = folderConfig + "JutsuPack_tombol_log.txt";

    tulisLogTombol("=== LOG TOMBOL JUTSU PACK v0.2 ===", true);
    muatConfig(gPathIni);
    tulisLogStatus(pathStatus);
        cekSemuaSlotAML();
    

    if (!gUmum.aktif)
    {
        tulisLogTombol("Mod nonaktif di JutsuPack.ini (Umum -> Aktif=0).");
        return;
    }

    // Pasang hook ke CGame::Process()
    void* handleGTASA = aml->GetLibHandle("libGTASA.so");
    if (handleGTASA == nullptr)
    {
        handleGTASA = dlopen("libGTASA.so", RTLD_NOLOAD);
    }

    if (handleGTASA == nullptr)
    {
        tulisLogTombol("GAGAL: handle libGTASA.so tidak ditemukan.");
        return;
    }
muatSimbolJurus(handleGTASA);
    pasangSemuaHookKamui(handleGTASA);
    
    uintptr_t addrProcess = aml->GetSym(handleGTASA, "_ZN5CGame7ProcessEv");
    if (addrProcess == 0)
    {
        addrProcess = reinterpret_cast<uintptr_t>(dlsym(handleGTASA, "_ZN5CGame7ProcessEv"));
    }

    if (addrProcess == 0)
    {
        tulisLogTombol("GAGAL: Simbol CGame::Process() tidak ditemukan.");
        return;
    }

    bool okHook = aml->Hook(
        reinterpret_cast<void*>(addrProcess),
        reinterpret_cast<void*>(Hook_CGameProcess),
        reinterpret_cast<void**>(&Orig_CGameProcess)
    );

    if (okHook && Orig_CGameProcess != nullptr)
    {
        tulisLogTombol("Hook CGame::Process() BERHASIL dipasang!");
    }
    else
    {
        tulisLogTombol("GAGAL memasang Hook CGame::Process().");
    }

    __android_log_print(ANDROID_LOG_INFO, "JutsuPack", "JutsuPack v0.2 dimuat.");
}
