#pragma once
// Port of python/auto_anonymizer/ocr.py run_ocr() and of the RapidOCR pipeline it calls
// (rapidocr 3.x: main.py, ch_ppocr_det, ch_ppocr_cls, ch_ppocr_rec, cal_rec_boxes) with the
// parameters of rapidocr's config.yaml.

#include "DetectApi.h"
#include "Models.h"

#include <QImage>
#include <QString>
#include <QVector>

namespace aa::detail {

// Loads ONNX Runtime and the three OCR sessions (thread-safe, idempotent). Can be called from
// a background thread right after startup so the first analysis is fast.
bool warmUpOcr(QString* error = nullptr);

// python ocr.run_ocr: OCR lines (with word boxes) in image coordinates, sorted by
// (round(y0 / 8), x0) and numbered in that order. Thread-safe (calls are serialized).
// Returns false and sets *error when the OCR engine cannot be loaded, the image is larger than
// 40 megapixels or the OCR fails. `cancel` is checked between the detection, classification and
// recognition stages and between batches; when it is set the function returns false with
// *cancelled = true and an empty *error.
bool runOcr(const QImage& image, QVector<OcrLine>* lines, QString* error = nullptr,
            const CancelToken* cancel = nullptr, bool* cancelled = nullptr);

}  // namespace aa::detail
