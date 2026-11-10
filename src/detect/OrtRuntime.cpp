#include "OrtRuntime.h"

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

// Extracts the embedded DLL unless a file of the same size is already there.
bool extractDll(QString* dllPath, QString* error) {
    QFile res(QStringLiteral(":/aa/runtime/onnxruntime.dll"));
    if (!res.exists()) {
        *error = QStringLiteral("The embedded ONNX Runtime is missing from the executable.");
        return false;
    }
    const QString dir = runtimeDir();
    const QString path = QDir(dir).filePath(QStringLiteral("onnxruntime.dll"));
    *dllPath = path;
    const QFileInfo fi(path);
    if (fi.exists() && fi.size() == res.size()) return true;
    if (!QDir().mkpath(dir)) {
        *error = QStringLiteral("Cannot create the folder %1.").arg(QDir::toNativeSeparators(dir));
        return false;
    }
    if (!res.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("Cannot read the embedded ONNX Runtime.");
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(res.readAll()) != res.size() || !out.commit()) {
        *error = QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(path), out.errorString());
        return false;
    }
    return true;
}

void load() {
    initEmbeddedResources();
    QString path;
    if (!extractDll(&path, &g_error)) return;
    HMODULE dll = LoadLibraryExW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), nullptr,
                                 LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) {
        g_error = QStringLiteral("Cannot load %1 (error %2).").arg(QDir::toNativeSeparators(path)).arg(GetLastError());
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

Ort::Env& ortEnv() { return *g_env; }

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
        return std::make_unique<Ort::Session>(ortEnv(), model.constData(), size_t(model.size()), opts);
    } catch (const Ort::Exception& e) {
        if (error) *error = QStringLiteral("Cannot load the OCR model %1: %2").arg(modelFileName, QString::fromUtf8(e.what()));
        return nullptr;
    }
}

}  // namespace aa::detail
