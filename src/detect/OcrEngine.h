#pragma once
// Port of python/auto_anonymizer/ocr.py run_ocr() and of the RapidOCR pipeline it calls
// (rapidocr 3.x: main.py, ch_ppocr_det, ch_ppocr_cls, ch_ppocr_rec, cal_rec_boxes) with the
// parameters of rapidocr's config.yaml.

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
// Returns false and sets *error when the OCR engine cannot be loaded.
bool runOcr(const QImage& image, QVector<OcrLine>* lines, QString* error = nullptr);

}  // namespace aa::detail
