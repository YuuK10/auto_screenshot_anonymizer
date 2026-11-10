#include "OllamaClient.h"

#include <QBuffer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace aa::detail {

namespace {

QString baseUrl(const QString& host) {
    QString h = host.trimmed();
    if (!h.startsWith(QLatin1String("http"))) h = QStringLiteral("http://") + h;
    while (h.endsWith(QLatin1Char('/'))) h.chop(1);
    return h;
}

QString networkError(const QString& host, QNetworkReply* reply) {
    switch (reply->error()) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::UnknownNetworkError:
        return QStringLiteral("Cannot reach Ollama at %1. Is it running?").arg(host);
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError:
        return QStringLiteral("Ollama at %1 did not answer in time.").arg(host);
    default:
        return QStringLiteral("Ollama request failed: %1").arg(reply->errorString());
    }
}

QString httpError(const QString& model, int status, const QByteArray& body) {
    QString msg = QString::fromUtf8(body.left(500)).trimmed();
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    if (o.contains(QStringLiteral("error"))) msg = o.value(QStringLiteral("error")).toString();
    if (status == 404 || msg.contains(QLatin1String("not found"), Qt::CaseInsensitive))
        return QStringLiteral("The model \"%1\" is not installed in Ollama. Install it with: ollama pull %1").arg(model);
    return QStringLiteral("Ollama error %1: %2").arg(status).arg(msg);
}

}  // namespace

QByteArray ollamaChatBody(const OllamaRequest& r) {
    QJsonObject message{{QStringLiteral("role"), QStringLiteral("user")},
                        {QStringLiteral("content"), r.prompt},
                        {QStringLiteral("images"), QJsonArray{QString::fromLatin1(r.imagePngBase64)}}};
    // Keys in the python order; "format" is inserted verbatim to keep the schema key order.
    QByteArray body = "{\"model\":" + QJsonDocument(QJsonArray{r.model}).toJson(QJsonDocument::Compact).mid(1).chopped(1);
    body += ",\"messages\":" + QJsonDocument(QJsonArray{message}).toJson(QJsonDocument::Compact);
    body += ",\"stream\":true";
    body += r.think ? ",\"think\":true" : ",\"think\":false";
    body += ",\"format\":" + r.schemaJson;
    body += ",\"options\":{\"temperature\":0,\"num_ctx\":32768}";
    body += ",\"keep_alive\":\"5m\"}";
    return body;
}

OllamaResult ollamaChat(const OllamaRequest& r, const CancelToken& cancel,
                        const std::function<void(int, int)>& onProgress) {
    OllamaResult res;
    if (cancel.isCancelled()) {
        res.cancelled = true;
        return res;
    }
    QNetworkAccessManager nam;
    QNetworkRequest req(QUrl(baseUrl(r.host) + QStringLiteral("/api/chat")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setTransferTimeout(std::max(1, r.timeoutSec) * 1000);
    QNetworkReply* reply = nam.post(req, ollamaChatBody(r));

    QEventLoop loop;
    QByteArray pending;
    bool done = false;
    int status = 0;
    QByteArray errorBody;
    auto handleLine = [&](const QByteArray& line) {
        if (line.trimmed().isEmpty()) return;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.contains(QStringLiteral("error"))) {
            res.error = QStringLiteral("Ollama error: %1").arg(o.value(QStringLiteral("error")).toString());
            return;
        }
        const QJsonObject msg = o.value(QStringLiteral("message")).toObject();
        res.thinking += msg.value(QStringLiteral("thinking")).toString();
        res.content += msg.value(QStringLiteral("content")).toString();
        if (o.value(QStringLiteral("done")).toBool()) done = true;
        if (onProgress) onProgress(int(res.thinking.size()), int(res.content.size()));
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        if (status != 200) {
            errorBody += data;
            return;
        }
        pending += data;
        qsizetype nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            handleLine(pending.left(nl));
            pending.remove(0, nl + 1);
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    // Total deadline (the transfer timeout above only covers inactivity).
    bool timedOut = false;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
        timedOut = true;
        reply->abort();
    });
    deadline.start(std::max(1, r.timeoutSec) * 1000);
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (cancel.isCancelled()) {
            res.cancelled = true;
            reply->abort();
        }
    });
    poll.start(100);
    loop.exec();
    poll.stop();
    deadline.stop();

    status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (res.cancelled) {
        res.error.clear();
    } else if (timedOut) {
        res.error = QStringLiteral("Ollama at %1 did not finish within %2 s (timeout).").arg(r.host).arg(r.timeoutSec);
    } else if (status != 0 && status != 200) {
        errorBody += reply->readAll();
        res.error = httpError(r.model, status, errorBody);
    } else if (reply->error() != QNetworkReply::NoError) {
        res.error = networkError(r.host, reply);
    } else {
        pending += reply->readAll();
        if (!pending.trimmed().isEmpty()) handleLine(pending);
        if (!done && res.error.isEmpty() && res.content.isEmpty())
            res.error = QStringLiteral("Ollama closed the connection before the answer was complete.");
    }
    reply->deleteLater();
    return res;
}

QByteArray imagePngBase64(const QImage& image, int maxSide) {
    QImage im = image.convertToFormat(QImage::Format_RGB888);
    if (maxSide > 0 && std::max(im.width(), im.height()) > maxSide)
        im = im.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    im.save(&buf, "PNG");
    return png.toBase64();
}

QStringList ollamaModelsImpl(const QString& host, QString* error) {
    QNetworkAccessManager nam;
    QNetworkRequest req(QUrl(baseUrl(host) + QStringLiteral("/api/tags")));
    req.setTransferTimeout(10000);
    QNetworkReply* reply = nam.get(req);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    QStringList names;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError && status == 0) {
        if (error) *error = networkError(host, reply);
    } else if (status != 200) {
        if (error) *error = QStringLiteral("Ollama error %1: %2").arg(status).arg(QString::fromUtf8(reply->readAll().left(500)));
    } else {
        const QJsonArray models = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("models")).toArray();
        for (const QJsonValue& m : models) names << m.toObject().value(QStringLiteral("name")).toString();
        if (error) error->clear();
    }
    reply->deleteLater();
    return names;
}

}  // namespace aa::detail

namespace aa {

// Blocking (local event loop, up to 10 s): call it from a worker thread, never the GUI thread.
QStringList ollamaModels(const QString& host, QString* error) { return detail::ollamaModelsImpl(host, error); }

}  // namespace aa
