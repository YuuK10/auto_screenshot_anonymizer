#pragma once
// Port of python/auto_anonymizer/providers/ollama.py (OllamaProvider), using a streaming
// request so the caller can cancel it and show the thinking progress.

#include "DetectApi.h"

#include <QByteArray>
#include <QString>

#include <functional>

namespace aa::detail {

struct OllamaRequest {
    QString host;
    QString model;
    bool think = true;
    int timeoutSec = 600;  // inactivity timeout of the HTTP transfer (like python requests)
    QString prompt;
    QByteArray imagePngBase64;
    QByteArray schemaJson;  // "format" field, inserted verbatim
};

struct OllamaResult {
    QString content;   // model answer
    QString thinking;  // reasoning trace
    QString error;     // non-empty on failure
    bool cancelled = false;
};

// Request body sent to POST /api/chat (same payload as python, with "stream": true).
QByteArray ollamaChatBody(const OllamaRequest& request);

// Blocking call: runs a local event loop on the calling thread (never call it on the GUI thread).
// r.timeoutSec is both the inactivity timeout and the total deadline of the request. `onProgress` receives the
// number of thinking and answer characters received so far.
OllamaResult ollamaChat(const OllamaRequest& request, const CancelToken& cancel,
                        const std::function<void(int thinkingChars, int contentChars)>& onProgress = {});

// PNG base64 of the image converted to RGB, downscaled so its longest side is <= maxSide
// (python detect._image_b64). maxSide <= 0 sends the image unscaled.
QByteArray imagePngBase64(const QImage& image, int maxSide);

// Implementation of aa::ollamaModels() (GET /api/tags). BLOCKING: it runs a local event loop for
// up to 10 s, so call it from a worker thread, never from the GUI thread.
QStringList ollamaModelsImpl(const QString& host, QString* error);

}  // namespace aa::detail
