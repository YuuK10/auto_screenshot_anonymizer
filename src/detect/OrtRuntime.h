#pragma once
// ONNX Runtime bootstrap: extracts the embedded onnxruntime.dll, loads it, initializes the
// C++ wrapper (ORT_API_MANUAL_INIT) and creates sessions from the embedded models.

#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>

#include <QByteArray>
#include <QString>

#include <memory>

namespace aa::detail {

// Loads onnxruntime.dll once (thread-safe). Returns false and sets *error on failure.
bool ensureOrtLoaded(QString* error);

// Process-wide ORT environment. Calls ensureOrtLoaded(); nullptr when ONNX Runtime cannot be
// loaded.
Ort::Env* ortEnv();

// Reads an embedded resource (":/aa/models/<name>"). Empty on failure.
QByteArray embeddedModel(const QString& fileName);

// Creates a CPU session from the embedded model, with the same options as rapidocr
// (graph optimization ORT_ENABLE_ALL, CPU memory arena off).
std::unique_ptr<Ort::Session> createSession(const QString& modelFileName, QString* error);

}  // namespace aa::detail
