#include "OrtRuntime.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <mutex>

#include <windows.h>

static void initEmbeddedResourcesOnce() { Q_INIT_RESOURCE(aa_detect_embedded); }
static void initEmbeddedResources() {
    static std::once_flag once;
    std::call_once(once, initEmbeddedResourcesOnce);
}

namespace aa::detail {

namespace {

std::once_flag g_once;
bool g_loaded = false;
QString g_error;
std::unique_ptr<Ort::Env> g_env;

QString runtimeDir() {
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir(base).filePath(QStringLiteral("AutoAnonymizer/runtime/" AA_ORT_VERSION));
}

QByteArray sha256(QIODevice* dev) {
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(dev)) return {};
    return h.result();
}

// Opens `path` for reading and denies writers until the handle is closed, so the file cannot be
// swapped between the hash check and LoadLibraryExW.
HANDLE lockForRead(const QString& path) {
    return CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ,
                       FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

// True when `path` exists and its SHA-256 equals `hash`. On success *lock holds a read handle
// that denies writers.
bool verifiedFile(const QString& path, const QByteArray& hash, HANDLE* lock) {
    if (!QFileInfo::exists(path)) return false;
    const HANDLE h = lockForRead(path);
    if (h == INVALID_HANDLE_VALUE) return false;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly) && sha256(&f) == hash) {
        *lock = h;
        return true;
    }
    CloseHandle(h);
    return false;
}

bool writeFile(const QString& path, const QByteArray& data, QString* error) {
    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit()) return true;
    *error = QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(path), out.errorString());
    return false;
}

// Extracts the embedded DLL to the runtime folder unless an identical file (same SHA-256) is
// already there. When onnxruntime.dll cannot be replaced (e.g. loaded by another running
// instance), the DLL is written to onnxruntime-<hash8>.dll instead. *lock receives a read handle
// on the verified file; the caller closes it after LoadLibraryExW.
bool extractDll(QString* dllPath, HANDLE* lock, QString* error) {
    QFile res(QStringLiteral(":/aa/runtime/onnxruntime.dll"));
    if (!res.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("The embedded ONNX Runtime is missing from the executable.");
        return false;
    }
    const QByteArray data = res.readAll();
    const QByteArray hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    const QString dir = runtimeDir();
    if (!QDir().mkpath(dir)) {
        *error = QStringLiteral("Cannot create the folder %1.").arg(QDir::toNativeSeparators(dir));
        return false;
    }
    const QString mainPath = QDir(dir).filePath(QStringLiteral("onnxruntime.dll"));
    const QString hashedPath =
        QDir(dir).filePath(QStringLiteral("onnxruntime-%1.dll").arg(QString::fromLatin1(hash.toHex().left(8))));
    for (const QString& path : {mainPath, hashedPath}) {
        if (verifiedFile(path, hash, lock)) {
            *dllPath = path;
            return true;
        }
        QString writeError;
        if (writeFile(path, data, &writeError) && verifiedFile(path, hash, lock)) {
            *dllPath = path;
            return true;
        }
        *error = writeError.isEmpty() ? QStringLiteral("Cannot verify %1.").arg(QDir::toNativeSeparators(path)) : writeError;
    }
    return false;
}

void load() {
    initEmbeddedResources();
    QString path;
    HANDLE lock = INVALID_HANDLE_VALUE;
    if (!extractDll(&path, &lock, &g_error)) return;
    // Full path; dependencies only from the DLL folder and System32 (no current directory/PATH).
    HMODULE dll = LoadLibraryExW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    const DWORD loadError = GetLastError();
    CloseHandle(lock);
    if (!dll) {
        g_error = QStringLiteral("Cannot load %1 (error %2).").arg(QDir::toNativeSeparators(path)).arg(loadError);
        return;
    }
    using GetApiBaseFn = const OrtApiBase*(ORT_API_CALL*)();
    const auto getApiBase = reinterpret_cast<GetApiBaseFn>(GetProcAddress(dll, "OrtGetApiBase"));
    if (!getApiBase) {
        g_error = QStringLiteral("OrtGetApiBase not found in %1.").arg(QDir::toNativeSeparators(path));
        return;
    }
    const OrtApi* api = getApiBase()->GetApi(ORT_API_VERSION);
    if (!api) {
        g_error = QStringLiteral("ONNX Runtime %1 does not provide API version %2.")
                      .arg(QString::fromUtf8(getApiBase()->GetVersionString()))
                      .arg(ORT_API_VERSION);
        return;
    }
    Ort::InitApi(api);
    try {
        g_env = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_FATAL, "AutoAnonymizer");
    } catch (const Ort::Exception& e) {
        g_error = QStringLiteral("Cannot create the ONNX Runtime environment: %1").arg(QString::fromUtf8(e.what()));
        return;
    }
    g_loaded = true;
}

}  // namespace

bool ensureOrtLoaded(QString* error) {
    std::call_once(g_once, load);
    if (!g_loaded && error) *error = g_error;
    return g_loaded;
}

Ort::Env* ortEnv() { return ensureOrtLoaded(nullptr) ? g_env.get() : nullptr; }

QByteArray embeddedModel(const QString& fileName) {
    initEmbeddedResources();
    QFile f(QStringLiteral(":/aa/models/") + fileName);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

std::unique_ptr<Ort::Session> createSession(const QString& modelFileName, QString* error) {
    if (!ensureOrtLoaded(error)) return nullptr;
    const QByteArray model = embeddedModel(modelFileName);
    if (model.isEmpty()) {
        if (error) *error = QStringLiteral("The embedded OCR model %1 is missing.").arg(modelFileName);
        return nullptr;
    }
    try {
        Ort::SessionOptions opts;
        opts.SetLogSeverityLevel(4);
        opts.DisableCpuMemArena();
        opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        return std::make_unique<Ort::Session>(*ortEnv(), model.constData(), size_t(model.size()), opts);
    } catch (const Ort::Exception& e) {
        if (error) *error = QStringLiteral("Cannot load the OCR model %1: %2").arg(modelFileName, QString::fromUtf8(e.what()));
        return nullptr;
    }
}

}  // namespace aa::detail
