// Port of python detect._GUIDE, build_prompt and build_schema.
// With every category enabled the prompt is byte-identical to the Python one (golden test).
#include "DetectInternal.h"

namespace aa::detail {

namespace {

const char kGuideHead[] =
    R"PROMPT(You are a privacy and security auditor. The image is a screenshot (application, web page,
HTTP request/response, terminal, document, chat, ...). Find EVERY piece of information that is
personal or secret and must be hidden before the screenshot is shared.

Sensitive information includes (category names to use):
)PROMPT";

struct CategoryEntry {
    QStringList categories;
    const char* description;
};

const QVector<CategoryEntry>& categoryEntries() {
    static const QVector<CategoryEntry> entries = {
        {{QStringLiteral("person_name")},
         "first names, last names, full names of real people (also in JSON fields, headers, signatures, chat names)."},
        {{QStringLiteral("national_id")},
         "national registry numbers (e.g. Belgian 85.07.30-033.28), SSN, passport / ID card / driver licence numbers."},
        {{QStringLiteral("address")}, "postal addresses (street, number, postcode, city)."},
        {{QStringLiteral("phone")}, "phone and fax numbers."},
        {{QStringLiteral("email")}, "email addresses."},
        {{QStringLiteral("date_of_birth")}, "birth dates."},
        {{QStringLiteral("bank_account")}, "IBAN, account numbers, credit card numbers."},
        {{QStringLiteral("cookie")}, "cookie VALUES in Cookie / Set-Cookie headers or browser dev tools."},
        {{QStringLiteral("auth_token")},
         "Authorization header values, bearer tokens, JWTs, API keys, session ids, CSRF tokens,\n"
         "  passwords, secrets, private keys, signed URL signatures, OTP codes."},
        {{QStringLiteral("ip_address")}, "public or private IP addresses."},
        {{QStringLiteral("username")},
         "login names, account handles, user ids that identify a person (e.g. in a shell prompt user@host)."},
        {{QStringLiteral("hostname")},
         "internal host names / domains that identify a person or a private organisation."},
        {{QStringLiteral("face"), QStringLiteral("signature"), QStringLiteral("qr_code")},
         "pictures of faces, handwritten signatures, QR codes / barcodes."},
        {{QStringLiteral("other")}, "anything else that identifies a person or grants access."},
    };
    return entries;
}

const char kGuideTail[] =
    R"PROMPT(
Do NOT flag: generic labels and field names (e.g. "Name:", "Authorization:", "Cookie:"), HTTP methods,
status codes, public generic domains, "localhost", "root", timestamps of logs, product names, UI text.
Be thorough: when in doubt, flag it. It is much worse to miss a secret than to hide too much.)PROMPT";

const char kNoOcrTail[] = R"PROMPT(

Answer ONLY with JSON: {"regions": [...]}. For each sensitive item give
"box_2d": [y_min, x_min, y_max, x_max] with coordinates normalized to 0-1000 relative to the image
height (y) and width (x), tight around the sensitive text only, plus "category" and a short "reason".)PROMPT";

const char kOcrHead[] = R"PROMPT(

An OCR engine already read the text of the image. Each line has an id:
<ocr_lines>
)PROMPT";

const char kOcrTail[] = R"PROMPT(
</ocr_lines>

Answer ONLY with JSON: {"findings": [...], "regions": [...]}.
- "findings": one entry per sensitive value found in an OCR line: "line_id" (the [id]),
  "text" = the EXACT sensitive substring copied character by character from that OCR line
  (only the value, NOT the label: for "Cookie: SESSIONID=abc; x=y" give "SESSIONID=abc; x=y";
  for "Name: John Smith" give "John Smith"), "category", short "reason".
  Use the image to fix context, but always copy text from the OCR line. If a value appears on
  several lines, report each occurrence.
- "regions": ONLY for sensitive things NOT covered by OCR lines (faces, signatures, QR codes,
  text the OCR missed). "box_2d": [y_min, x_min, y_max, x_max] normalized 0-1000. Usually empty.)PROMPT";

// Added after "report each occurrence." when DetectOptions::wrappedValues is on.
const char kWrappedSentence[] = R"PROMPT( If ONE value is wrapped over
  several consecutive lines (e.g. a long token cut by the window width), give ONE finding with
  "line_id" = its first line, "end_line_id" = its last line and "text" = the whole value.)PROMPT";

QString guide(const QStringList& enabled) {
    QString g = QString::fromUtf8(kGuideHead);
    for (const CategoryEntry& e : categoryEntries()) {
        QStringList names;
        for (const QString& c : e.categories)
            if (enabled.isEmpty() || enabled.contains(c)) names << c;
        if (names.isEmpty()) continue;
        g += QStringLiteral("- ") + names.join(QStringLiteral(", ")) + QStringLiteral(": ") +
             QString::fromUtf8(e.description) + QLatin1Char('\n');
    }
    return g + QString::fromUtf8(kGuideTail);
}

}  // namespace

QString buildPrompt(const QVector<OcrLine>* lines, const QStringList& enabledCategories, bool wrappedValues) {
    const QString g = guide(enabledCategories);
    if (!lines) return g + QString::fromUtf8(kNoOcrTail);
    QStringList listing;
    for (const OcrLine& l : *lines) listing << QStringLiteral("[%1] %2").arg(l.id).arg(l.text);
    QString tail = QString::fromUtf8(kOcrTail);
    if (wrappedValues) {
        const QString anchor = QStringLiteral("report each occurrence.");
        Q_ASSERT(tail.count(anchor) == 1);
        tail.replace(anchor, anchor + QString::fromUtf8(kWrappedSentence));
    }
    return g + QString::fromUtf8(kOcrHead) + listing.join(QLatin1Char('\n')) + tail;
}

QByteArray buildSchemaJson(bool withOcr, bool wrappedValues) {
    // Same structure and key order as python build_schema().
    static const QByteArray region =
        R"({"type":"object","properties":{"box_2d":{"type":"array","items":{"type":"integer"},"minItems":4,"maxItems":4},)"
        R"("category":{"type":"string"},"reason":{"type":"string"}},"required":["box_2d","category"]})";
    static const QByteArray finding =
        R"({"type":"object","properties":{"line_id":{"type":"integer"},"text":{"type":"string"},)"
        R"("category":{"type":"string"},"reason":{"type":"string"}},"required":["line_id","text","category"]})";
    // wrapped values: optional "end_line_id" after "text" (the model knows the last line once it
    // has copied the whole value)
    static const QByteArray wrappedFinding =
        R"({"type":"object","properties":{"line_id":{"type":"integer"},"text":{"type":"string"},)"
        R"("end_line_id":{"type":"integer"},)"
        R"("category":{"type":"string"},"reason":{"type":"string"}},"required":["line_id","text","category"]})";
    if (withOcr && wrappedValues)
        return R"({"type":"object","properties":{"findings":{"type":"array","items":)" + wrappedFinding +
               R"(},"regions":{"type":"array","items":)" + region +
               R"(}},"required":["findings","regions"]})";
    if (withOcr)
        return R"({"type":"object","properties":{"findings":{"type":"array","items":)" + finding +
               R"(},"regions":{"type":"array","items":)" + region +
               R"(}},"required":["findings","regions"]})";
    return R"({"type":"object","properties":{"regions":{"type":"array","items":)" + region +
           R"(}},"required":["regions"]})";
}

}  // namespace aa::detail
