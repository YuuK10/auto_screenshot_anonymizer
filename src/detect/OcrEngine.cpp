// Port of the RapidOCR 3.x pipeline used by python/auto_anonymizer/ocr.py.
//
// Reference sources (rapidocr package): main.py (orchestration), utils/process_img.py,
// ch_ppocr_det/{main,utils}.py (DBNet), ch_ppocr_cls/{main,utils}.py, ch_ppocr_rec/{main,utils}.py
// (CTC decoding) and cal_rec_boxes/main.py (word boxes). Parameters come from rapidocr's
// config.yaml. Comments name the Python function each block ports. Arithmetic follows NumPy's
// dtypes (float32 where NumPy computes in float32) to stay as close as possible to the Python
// results.
#include "OcrEngine.h"

#include "DetectInternal.h"
#include "OrtRuntime.h"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <cmath>
#include <mutex>
#include <numeric>
#include <optional>

namespace aa::detail {

namespace {

// ------------------------------------------------------------------ configuration
constexpr int kBorder = 24;  // python ocr.BORDER
// Larger images are rejected before any copy (RapidOCR downscales above 2000 px anyway).
constexpr qint64 kMaxPixels = 40'000'000;

// Thrown at the checkpoints between OCR stages and batches when the CancelToken is set.
struct OcrCancelled {};

// Global
constexpr float kTextScore = 0.5f;
constexpr int kMinSideLen = 30;
constexpr int kMaxSideLen = 2000;
constexpr int kMinHeight = 30;
constexpr double kWidthHeightRatio = 8;
// Det (PP-OCRv6 small)
constexpr int kDetLimitSideLen = 736;  // limit_type: min
constexpr float kDetThresh = 0.3f;
constexpr double kDetBoxThresh = 0.5;
constexpr int kDetMaxCandidates = 1000;
constexpr double kDetUnclipRatio = 1.6;
constexpr int kDetMinSize = 3;
constexpr float kBoxSortYThreshold = 10;
// Cls (shape for PP-OCRv4 in rapidocr)
constexpr int kClsH = 48, kClsW = 192, kClsBatch = 6;
constexpr float kClsThresh = 0.9f;
// Rec (PP-OCRv6 small)
constexpr int kRecH = 48, kRecW = 320, kRecBatch = 6;

const QString kDetModel = QStringLiteral("PP-OCRv6_det_small.onnx");
const QString kClsModel = QStringLiteral("ch_ppocr_mobile_v2.0_cls_mobile.onnx");
const QString kRecModel = QStringLiteral("PP-OCRv6_rec_small.onnx");

// ------------------------------------------------------------------ small helpers

// NumPy / Python round(): half to even.
inline double roundHalfEven(double v) { return std::nearbyint(v); }
inline float roundHalfEvenF(float v) { return std::nearbyintf(v); }

// np.linalg.norm of a float32 2-vector (computed in float32).
inline float normF(const cv::Point2f& a, const cv::Point2f& b) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

using Quad = std::array<cv::Point2f, 4>;

// ------------------------------------------------------------------ ONNX helpers

struct Tensor {
    std::vector<float> data;
    std::vector<int64_t> shape;
};

Tensor runSession(Ort::Session& session, const std::vector<float>& input, const std::vector<int64_t>& shape) {
    Ort::AllocatorWithDefaultOptions alloc;
    const Ort::AllocatedStringPtr inName = session.GetInputNameAllocated(0, alloc);
    const Ort::AllocatedStringPtr outName = session.GetOutputNameAllocated(0, alloc);
    const Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Value in = Ort::Value::CreateTensor<float>(mem, const_cast<float*>(input.data()), input.size(),
                                                    shape.data(), shape.size());
    const char* inNames[] = {inName.get()};
    const char* outNames[] = {outName.get()};
    std::vector<Ort::Value> out = session.Run(Ort::RunOptions{nullptr}, inNames, &in, 1, outNames, 1);
    const auto info = out[0].GetTensorTypeAndShapeInfo();
    Tensor t;
    t.shape = info.GetShape();
    const float* p = out[0].GetTensorData<float>();
    t.data.assign(p, p + info.GetElementCount());
    return t;
}

// ------------------------------------------------------------------ Clipper 1 offset
// pyclipper wraps Clipper 1 (6.4.2). Port of ClipperOffset::AddPath / FixOrientations /
// DoOffset for one closed polygon with JT_ROUND, MiterLimit 2 and ArcTolerance 0.25. The
// final union of Clipper does not change the convex hull of a convex polygon, which is all
// cv::minAreaRect looks at, so it is not ported.

struct IntPt {
    int64_t x, y;
    bool operator==(const IntPt& o) const { return x == o.x && y == o.y; }
    bool operator!=(const IntPt& o) const { return !(*this == o); }
};

inline int64_t clipperRound(double v) { return v < 0 ? int64_t(v - 0.5) : int64_t(v + 0.5); }

double clipperArea(const std::vector<IntPt>& poly) {
    const int size = int(poly.size());
    if (size < 3) return 0;
    double a = 0;
    for (int i = 0, j = size - 1; i < size; ++i) {
        a += (double(poly[j].x) + double(poly[i].x)) * (double(poly[j].y) - double(poly[i].y));
        j = i;
    }
    return -a * 0.5;
}

std::vector<IntPt> clipperOffsetRound(const std::vector<IntPt>& path, double delta) {
    // AddPath (closed polygon): drop the closing duplicate and consecutive duplicates
    int highI = int(path.size()) - 1;
    if (highI < 0) return {};
    while (highI > 0 && path[0] == path[size_t(highI)]) --highI;
    std::vector<IntPt> src{path[0]};
    for (int i = 1; i <= highI; ++i)
        if (src.back() != path[size_t(i)]) src.push_back(path[size_t(i)]);
    if (src.size() < 3) return {};
    // FixOrientations
    if (!(clipperArea(src) >= 0)) std::reverse(src.begin(), src.end());
    if (std::fabs(delta) < 1e-20) return src;

    // DoOffset
    const double pi = 3.141592653589793238, twoPi = pi * 2;
    const double arcTolerance = 0.25, defArcTolerance = 0.25;
    const double y = arcTolerance <= 0 ? defArcTolerance
                                       : (arcTolerance > std::fabs(delta) * defArcTolerance ? std::fabs(delta) * defArcTolerance
                                                                                             : arcTolerance);
    double steps = pi / std::acos(1 - y / std::fabs(delta));
    if (steps > std::fabs(delta) * pi) steps = std::fabs(delta) * pi;
    double sinv = std::sin(twoPi / steps);
    const double cosv = std::cos(twoPi / steps);
    const double stepsPerRad = steps / twoPi;
    if (delta < 0.0) sinv = -sinv;

    const int len = int(src.size());
    struct DPt {
        double x, y;
    };
    std::vector<DPt> normals;
    auto unitNormal = [](const IntPt& a, const IntPt& b) -> DPt {
        if (a.x == b.x && a.y == b.y) return {0, 0};
        double dx = double(b.x - a.x), dy = double(b.y - a.y);
        const double f = 1.0 / std::sqrt(dx * dx + dy * dy);
        dx *= f;
        dy *= f;
        return {dy, -dx};
    };
    for (int j = 0; j < len - 1; ++j) normals.push_back(unitNormal(src[size_t(j)], src[size_t(j + 1)]));
    normals.push_back(unitNormal(src[size_t(len - 1)], src[0]));

    std::vector<IntPt> dest;
    auto at = [&](int j, const DPt& n) {
        return IntPt{clipperRound(double(src[size_t(j)].x) + n.x * delta), clipperRound(double(src[size_t(j)].y) + n.y * delta)};
    };
    int k = len - 1;
    for (int j = 0; j < len; ++j) {
        const DPt& nk = normals[size_t(k)];
        const DPt& nj = normals[size_t(j)];
        double sinA = nk.x * nj.y - nj.x * nk.y;
        bool done = false;
        if (std::fabs(sinA * delta) < 1.0) {
            const double cosA = nk.x * nj.x + nj.y * nk.y;
            if (cosA > 0) {  // angle => 0 degrees
                dest.push_back(at(j, nk));
                done = true;
            }
        } else if (sinA > 1.0) {
            sinA = 1.0;
        } else if (sinA < -1.0) {
            sinA = -1.0;
        }
        if (!done) {
            if (sinA * delta < 0) {
                dest.push_back(at(j, nk));
                dest.push_back(src[size_t(j)]);
                dest.push_back(at(j, nj));
            } else {  // DoRound
                const double a = std::atan2(sinA, nk.x * nj.x + nk.y * nj.y);
                const int n = std::max(int(clipperRound(stepsPerRad * std::fabs(a))), 1);
                double X = nk.x, Y = nk.y, X2;
                for (int i = 0; i < n; ++i) {
                    dest.push_back(IntPt{clipperRound(double(src[size_t(j)].x) + X * delta),
                                         clipperRound(double(src[size_t(j)].y) + Y * delta)});
                    X2 = X;
                    X = X * cosv - sinv * Y;
                    Y = X2 * sinv + Y * cosv;
                }
                dest.push_back(at(j, nj));
            }
        }
        k = j;
    }
    return dest;
}

// ------------------------------------------------------------------ DBNet detection

// DBPostProcess.get_mini_boxes
Quad miniBox(const cv::RotatedRect& rect, float* sside) {
    cv::Point2f pts[4];
    rect.points(pts);  // same as cv2.boxPoints
    std::array<cv::Point2f, 4> p{pts[0], pts[1], pts[2], pts[3]};
    std::stable_sort(p.begin(), p.end(), [](const cv::Point2f& a, const cv::Point2f& b) { return a.x < b.x; });
    int i1, i2, i3, i4;
    if (p[1].y > p[0].y) {
        i1 = 0;
        i4 = 1;
    } else {
        i1 = 1;
        i4 = 0;
    }
    if (p[3].y > p[2].y) {
        i2 = 2;
        i3 = 3;
    } else {
        i2 = 3;
        i3 = 2;
    }
    *sside = std::min(rect.size.width, rect.size.height);
    return {p[size_t(i1)], p[size_t(i2)], p[size_t(i3)], p[size_t(i4)]};
}

// DBPostProcess.box_score_fast
double boxScoreFast(const cv::Mat& pred, const Quad& box) {
    const int h = pred.rows, w = pred.cols;
    float minX = box[0].x, maxX = box[0].x, minY = box[0].y, maxY = box[0].y;
    for (const auto& p : box) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    const int xmin = std::clamp(int(std::floor(minX)), 0, w - 1);
    const int xmax = std::clamp(int(std::ceil(maxX)), 0, w - 1);
    const int ymin = std::clamp(int(std::floor(minY)), 0, h - 1);
    const int ymax = std::clamp(int(std::ceil(maxY)), 0, h - 1);
    cv::Mat mask = cv::Mat::zeros(ymax - ymin + 1, xmax - xmin + 1, CV_8UC1);
    std::vector<cv::Point> poly;
    for (const auto& p : box) poly.emplace_back(int(p.x - float(xmin)), int(p.y - float(ymin)));
    const cv::Point* polys[] = {poly.data()};
    const int npts[] = {4};
    cv::fillPoly(mask, polys, npts, 1, cv::Scalar(1));
    return cv::mean(pred(cv::Rect(xmin, ymin, xmax - xmin + 1, ymax - ymin + 1)), mask)[0];
}

// DBPostProcess.unclip followed by get_mini_boxes
std::optional<cv::RotatedRect> unclip(const Quad& box) {
    // shapely Polygon(box).area / .length
    double area = 0, length = 0;
    for (int i = 0; i < 4; ++i) {
        const cv::Point2f& a = box[size_t(i)];
        const cv::Point2f& b = box[size_t((i + 1) % 4)];
        area += double(a.x) * double(b.y) - double(b.x) * double(a.y);
        length += std::hypot(double(b.x) - double(a.x), double(b.y) - double(a.y));
    }
    area = std::fabs(area) / 2;
    if (length <= 0) return std::nullopt;
    const double distance = area * kDetUnclipRatio / length;
    std::vector<IntPt> path;
    for (const auto& p : box) path.push_back({int64_t(p.x), int64_t(p.y)});  // pyclipper truncates
    const std::vector<IntPt> out = clipperOffsetRound(path, distance);
    if (out.empty()) return std::nullopt;
    std::vector<cv::Point> pts;
    for (const IntPt& p : out) pts.emplace_back(int(p.x), int(p.y));
    return cv::minAreaRect(pts);
}

// DBPostProcess.order_points_clockwise
Quad orderPointsClockwise(const std::array<cv::Point, 4>& pts) {
    std::array<int, 4> idx{0, 1, 2, 3};
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return pts[size_t(a)].x < pts[size_t(b)].x; });
    std::array<cv::Point, 2> left{pts[size_t(idx[0])], pts[size_t(idx[1])]};
    std::array<cv::Point, 2> right{pts[size_t(idx[2])], pts[size_t(idx[3])]};
    if (left[1].y < left[0].y) std::swap(left[0], left[1]);
    if (right[1].y < right[0].y) std::swap(right[0], right[1]);
    auto f = [](const cv::Point& p) { return cv::Point2f(float(p.x), float(p.y)); };
    return {f(left[0]), f(right[0]), f(right[1]), f(left[1])};
}

struct DetResult {
    std::vector<Quad> boxes;
};

// TextDetector.__call__ (pre-processing, inference, DBPostProcess, filter_det_res, sorted_boxes)
std::vector<Quad> detectText(Ort::Session& session, const cv::Mat& img) {
    const int h = img.rows, w = img.cols;
    // DetPreProcess.resize (limit_type "min")
    double ratio = 1.0;
    if (std::min(h, w) < kDetLimitSideLen) ratio = h < w ? double(kDetLimitSideLen) / h : double(kDetLimitSideLen) / w;
    int resizeH = int(h * ratio), resizeW = int(w * ratio);
    resizeH = int(roundHalfEven(resizeH / 32.0) * 32);
    resizeW = int(roundHalfEven(resizeW / 32.0) * 32);
    if (resizeW <= 0 || resizeH <= 0) return {};
    cv::Mat resized;
    cv::resize(img, resized, cv::Size(resizeW, resizeH));

    // normalize + permute: (float32(v) * float32(1/255) - 0.5) / 0.5 computed in float64
    const float scale = float(1 / 255.0);
    std::vector<float> input(size_t(3) * resizeH * resizeW);
    const size_t plane = size_t(resizeH) * resizeW;
    for (int y = 0; y < resizeH; ++y) {
        const uchar* row = resized.ptr<uchar>(y);
        for (int x = 0; x < resizeW; ++x)
            for (int c = 0; c < 3; ++c) {
                const float a = float(row[x * 3 + c]) * scale;
                input[size_t(c) * plane + size_t(y) * resizeW + x] = float((double(a) - 0.5) / 0.5);
            }
    }
    const Tensor out = runSession(session, input, {1, 3, resizeH, resizeW});
    const int ph = int(out.shape[2]), pw = int(out.shape[3]);
    const cv::Mat pred(ph, pw, CV_32FC1, const_cast<float*>(out.data.data()));

    // DBPostProcess.__call__
    cv::Mat seg(ph, pw, CV_8UC1);
    for (int y = 0; y < ph; ++y) {
        const float* p = pred.ptr<float>(y);
        uchar* s = seg.ptr<uchar>(y);
        for (int x = 0; x < pw; ++x) s[x] = p[x] > kDetThresh ? 1 : 0;
    }
    cv::Mat mask;
    cv::dilate(seg, mask, cv::Mat::ones(2, 2, CV_8UC1));
    mask *= 255;
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(mask, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);

    // boxes_from_bitmap
    const int destW = w, destH = h;
    std::vector<std::array<cv::Point, 4>> intBoxes;
    const int numContours = std::min(int(contours.size()), kDetMaxCandidates);
    for (int i = 0; i < numContours; ++i) {
        float sside = 0;
        const Quad points = miniBox(cv::minAreaRect(contours[size_t(i)]), &sside);
        if (sside < kDetMinSize) continue;
        const double score = boxScoreFast(pred, points);
        if (kDetBoxThresh > score) continue;
        const std::optional<cv::RotatedRect> expanded = unclip(points);
        if (!expanded) continue;
        const Quad box = miniBox(*expanded, &sside);
        if (sside < kDetMinSize + 2) continue;
        std::array<cv::Point, 4> ib;
        for (int k = 0; k < 4; ++k) {
            // float32: np.clip(np.round(box / width * dest_width), 0, dest_width)
            const float bx = roundHalfEvenF(box[size_t(k)].x / float(pw) * float(destW));
            const float by = roundHalfEvenF(box[size_t(k)].y / float(ph) * float(destH));
            ib[size_t(k)] = cv::Point(int(std::clamp(bx, 0.0f, float(destW))), int(std::clamp(by, 0.0f, float(destH))));
        }
        intBoxes.push_back(ib);
    }

    // filter_det_res
    std::vector<Quad> boxes;
    for (const auto& ib : intBoxes) {
        Quad box = orderPointsClockwise(ib);
        for (auto& p : box) {  // clip_det_res
            p.x = float(int(std::min(std::max(p.x, 0.0f), float(w - 1))));
            p.y = float(int(std::min(std::max(p.y, 0.0f), float(h - 1))));
        }
        const int rectWidth = int(normF(box[0], box[1]));
        const int rectHeight = int(normF(box[0], box[3]));
        if (rectWidth <= 3 || rectHeight <= 3) continue;
        boxes.push_back(box);
    }
    if (boxes.empty()) return boxes;

    // TextDetector.sorted_boxes
    std::vector<size_t> order(boxes.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return boxes[a][0].y < boxes[b][0].y; });
    std::vector<Quad> ySorted;
    for (size_t i : order) ySorted.push_back(boxes[i]);
    std::vector<int> lineIds(ySorted.size(), 0);
    for (size_t i = 1; i < ySorted.size(); ++i)
        lineIds[i] = lineIds[i - 1] + ((ySorted[i][0].y - ySorted[i - 1][0].y) >= kBoxSortYThreshold ? 1 : 0);
    std::vector<size_t> final(ySorted.size());
    std::iota(final.begin(), final.end(), 0);
    std::stable_sort(final.begin(), final.end(), [&](size_t a, size_t b) {
        if (lineIds[a] != lineIds[b]) return lineIds[a] < lineIds[b];
        return ySorted[a][0].x < ySorted[b][0].x;
    });
    std::vector<Quad> sorted;
    for (size_t i : final) sorted.push_back(ySorted[i]);
    return sorted;
}

// utils/process_img.get_rotate_crop_image
cv::Mat rotateCrop(const cv::Mat& img, const Quad& points) {
    const int cropW = int(std::max(normF(points[0], points[1]), normF(points[2], points[3])));
    const int cropH = int(std::max(normF(points[0], points[3]), normF(points[1], points[2])));
    const cv::Point2f src[4] = {points[0], points[1], points[2], points[3]};
    const cv::Point2f dst[4] = {{0, 0}, {float(cropW), 0}, {float(cropW), float(cropH)}, {0, float(cropH)}};
    const cv::Mat M = cv::getPerspectiveTransform(src, dst);
    cv::Mat out;
    cv::warpPerspective(img, out, M, cv::Size(cropW, cropH), cv::INTER_CUBIC, cv::BORDER_REPLICATE);
    if (out.cols > 0 && out.rows * 1.0 / out.cols >= 1.5) {
        cv::Mat rot;
        cv::rotate(out, rot, cv::ROTATE_90_COUNTERCLOCKWISE);  // np.rot90
        return rot;
    }
    return out;
}

// np.argsort(width ratios) for the batches of cls and rec (stable for equal ratios)
std::vector<size_t> argsortByRatio(const std::vector<cv::Mat>& imgs) {
    std::vector<double> ratios;
    for (const cv::Mat& m : imgs) ratios.push_back(m.cols / double(m.rows));
    std::vector<size_t> idx(imgs.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return ratios[a] < ratios[b]; });
    return idx;
}

// Resize to (resizedW, height), (v / 255 - 0.5) / 0.5 in float32, zero padding to padW.
void resizeNorm(const cv::Mat& img, int height, int resizedW, int padW, float* dst) {
    cv::Mat resized;
    cv::resize(img, resized, cv::Size(resizedW, height), 0, 0, cv::INTER_LINEAR);
    const size_t plane = size_t(height) * padW;
    std::fill(dst, dst + plane * 3, 0.0f);
    for (int y = 0; y < height; ++y) {
        const uchar* row = resized.ptr<uchar>(y);
        for (int x = 0; x < resizedW; ++x)
            for (int c = 0; c < 3; ++c) {
                float v = float(row[x * 3 + c]) / 255.0f;
                v -= 0.5f;
                v /= 0.5f;
                dst[size_t(c) * plane + size_t(y) * padW + x] = v;
            }
    }
}

// TextClassifier.__call__: rotates the crops classified as "180" with score > cls_thresh.
void classify(Ort::Session& session, std::vector<cv::Mat>& imgs, const std::function<void()>& checkpoint) {
    const std::vector<size_t> idx = argsortByRatio(imgs);
    for (size_t beg = 0; beg < imgs.size(); beg += kClsBatch) {
        checkpoint();
        const size_t end = std::min(imgs.size(), beg + kClsBatch);
        const size_t n = end - beg;
        std::vector<float> input(n * 3 * kClsH * kClsW);
        for (size_t i = 0; i < n; ++i) {
            const cv::Mat& img = imgs[idx[beg + i]];
            const double ratio = img.cols / double(img.rows);
            const int resizedW = std::ceil(kClsH * ratio) > kClsW ? kClsW : int(std::ceil(kClsH * ratio));
            resizeNorm(img, kClsH, resizedW, kClsW, &input[i * 3 * kClsH * kClsW]);
        }
        const Tensor out = runSession(session, input, {int64_t(n), 3, kClsH, kClsW});
        const size_t classes = size_t(out.shape[1]);
        for (size_t i = 0; i < n; ++i) {
            const float* p = &out.data[i * classes];
            const size_t best = size_t(std::max_element(p, p + classes) - p);
            // label_list ["0", "180"]
            if (best == 1 && p[best] > kClsThresh) {
                cv::Mat rot;
                cv::rotate(imgs[idx[beg + i]], rot, cv::ROTATE_180);
                imgs[idx[beg + i]] = rot;
            }
        }
    }
}

// ------------------------------------------------------------------ recognition

bool isChineseChar(char32_t c) {
    return (c >= 0x4e00 && c <= 0x9fff) || (c >= 0x3000 && c <= 0x303f) || (c >= 0xff00 && c <= 0xffef);
}

enum class WordType { Cn, EnNum };

struct WordInfo {
    std::vector<std::u32string> words;
    std::vector<std::vector<int>> wordCols;
    std::vector<WordType> wordTypes;
    double lineTxtLen = 0.0;
    std::vector<double> confs;
};

struct RecResult {
    std::u32string text;
    double score = 0;
    WordInfo info;
};

// CTCLabelDecode.get_word_info
WordInfo wordInfo(const std::u32string& text, const std::vector<int>& validCol) {
    WordInfo wi;
    if (validCol.empty() || text.empty()) return wi;
    std::vector<double> colWidth(validCol.size(), 0.0);
    for (size_t i = 1; i < validCol.size(); ++i) colWidth[i] = validCol[i] - validCol[i - 1];
    colWidth[0] = std::min(isChineseChar(text[0]) ? 3 : 2, validCol[0]);

    std::u32string content;
    std::vector<int> cols;
    std::optional<WordType> state;
    auto flush = [&]() {
        wi.words.push_back(content);
        wi.wordCols.push_back(cols);
        wi.wordTypes.push_back(*state);
        content.clear();
        cols.clear();
    };
    for (size_t ci = 0; ci < text.size() && ci < validCol.size(); ++ci) {
        const char32_t ch = text[ci];
        if (pyIsSpace(ch)) {
            if (!content.empty()) flush();
            continue;
        }
        const WordType cState = isChineseChar(ch) ? WordType::Cn : WordType::EnNum;
        if (!state) state = cState;
        if (*state != cState || colWidth[ci] > 5) {
            if (!content.empty()) flush();
            state = cState;
        }
        content.push_back(ch);
        cols.push_back(validCol[ci]);
    }
    if (!content.empty()) flush();
    return wi;
}

// Python round(x, ndigits) close enough for confidences.
double round5(double v) { return std::nearbyint(v * 1e5) / 1e5; }

// TextRecognizer.__call__ + CTCLabelDecode (return_word_box=True)
std::vector<RecResult> recognize(Ort::Session& session, const std::vector<std::u32string>& charset,
                                 const std::vector<cv::Mat>& imgs, const std::function<void()>& checkpoint) {
    std::vector<RecResult> results(imgs.size());
    const std::vector<size_t> idx = argsortByRatio(imgs);
    for (size_t beg = 0; beg < imgs.size(); beg += kRecBatch) {
        checkpoint();
        const size_t end = std::min(imgs.size(), beg + kRecBatch);
        const size_t n = end - beg;
        double maxWhRatio = double(kRecW) / kRecH;
        std::vector<double> whRatios;
        for (size_t i = beg; i < end; ++i) {
            const cv::Mat& m = imgs[idx[i]];
            const double r = m.cols * 1.0 / m.rows;
            maxWhRatio = std::max(maxWhRatio, r);
            whRatios.push_back(r);
        }
        const int imgW = int(kRecH * maxWhRatio);
        std::vector<float> input(n * 3 * kRecH * size_t(imgW));
        for (size_t i = 0; i < n; ++i) {
            const cv::Mat& img = imgs[idx[beg + i]];
            const double ratio = img.cols / double(img.rows);
            const int resizedW = std::ceil(kRecH * ratio) > imgW ? imgW : int(std::ceil(kRecH * ratio));
            resizeNorm(img, kRecH, resizedW, imgW, &input[i * 3 * kRecH * size_t(imgW)]);
        }
        const Tensor out = runSession(session, input, {int64_t(n), 3, kRecH, imgW});
        const size_t T = size_t(out.shape[1]), C = size_t(out.shape[2]);
        for (size_t i = 0; i < n; ++i) {
            std::vector<int> tokens(T);
            std::vector<float> probs(T);
            for (size_t t = 0; t < T; ++t) {
                const float* p = &out.data[(i * T + t) * C];
                const size_t best = size_t(std::max_element(p, p + C) - p);
                tokens[t] = int(best);
                probs[t] = p[best];
            }
            RecResult r;
            std::vector<int> validCol;
            std::vector<double> confs;
            for (size_t t = 0; t < T; ++t) {
                const bool keep = (t == 0 || tokens[t] != tokens[t - 1]) && tokens[t] != 0;
                if (!keep) continue;
                validCol.push_back(int(t));
                confs.push_back(round5(double(probs[t])));
                if (size_t(tokens[t]) < charset.size()) r.text += charset[size_t(tokens[t])];
            }
            const std::vector<double> confList = confs.empty() ? std::vector<double>{0.0} : confs;
            r.score = round5(std::accumulate(confList.begin(), confList.end(), 0.0) / double(confList.size()));
            r.info = wordInfo(r.text, validCol);
            r.info.lineTxtLen = double(T) * whRatios[i] / maxWhRatio;
            r.info.confs = confList;
            results[idx[beg + i]] = std::move(r);
        }
    }
    return results;
}

// ------------------------------------------------------------------ word boxes (cal_rec_boxes)

using PtD = std::array<double, 2>;
using CellD = std::array<PtD, 4>;

// CalRecBoxes.calc_box
std::vector<CellD> calcBox(const std::vector<int>& cols, double avgCharWidth, double avgColWidth, double bx0,
                           double by0, double bx1, double by1) {
    std::vector<CellD> res;
    for (int col : cols) {
        const double centerX = (col + 0.5) * avgColWidth;
        const double cx0 = double(std::max(int64_t(centerX - avgCharWidth / 2), int64_t(0))) + bx0;
        const double cx1 = std::min(double(int64_t(centerX + avgCharWidth / 2)), bx1 - bx0) + bx0;
        res.push_back(CellD{PtD{cx0, by0}, PtD{cx1, by0}, PtD{cx1, by1}, PtD{cx0, by1}});
    }
    std::stable_sort(res.begin(), res.end(), [](const CellD& a, const CellD& b) { return a[0][0] < b[0][0]; });
    return res;
}

// CalRecBoxes.order_points
std::vector<std::array<int64_t, 2>> orderPoints(const std::vector<std::array<int64_t, 2>>& box) {
    using P = std::array<int64_t, 2>;
    double cx = 0, cy = 0;
    for (const P& p : box) {
        cx += double(p[0]);
        cy += double(p[1]);
    }
    cx /= double(box.size());
    cy /= double(box.size());
    auto anyX = [&](double v) { return std::any_of(box.begin(), box.end(), [&](const P& p) { return double(p[0]) == v; }); };
    auto anyY = [&](double v) { return std::any_of(box.begin(), box.end(), [&](const P& p) { return double(p[1]) == v; }); };
    auto allX = [&](double v) { return std::all_of(box.begin(), box.end(), [&](const P& p) { return double(p[0]) == v; }); };
    auto allYNe = [&](double v) { return std::all_of(box.begin(), box.end(), [&](const P& p) { return double(p[1]) != v; }); };
    auto firstWhere = [](const std::vector<P>& pts, auto pred) -> std::optional<P> {
        for (const P& p : pts)
            if (pred(p)) return p;
        return std::nullopt;
    };
    auto minOf = [](const std::vector<P>& pts, int c) {
        int64_t m = pts[0][size_t(c)];
        for (const P& p : pts) m = std::min(m, p[size_t(c)]);
        return m;
    };
    auto maxOf = [](const std::vector<P>& pts, int c) {
        int64_t m = pts[0][size_t(c)];
        for (const P& p : pts) m = std::max(m, p[size_t(c)]);
        return m;
    };
    std::optional<P> p1, p2, p3, p4;
    if (anyX(cx) && anyY(cy)) {
        p1 = firstWhere(box, [&](const P& p) { return p[0] == minOf(box, 0); });
        p2 = firstWhere(box, [&](const P& p) { return p[1] == minOf(box, 1); });
        p3 = firstWhere(box, [&](const P& p) { return p[0] == maxOf(box, 0); });
        p4 = firstWhere(box, [&](const P& p) { return p[1] == maxOf(box, 1); });
    } else if (allX(cx)) {
        std::vector<size_t> ys(box.size());
        std::iota(ys.begin(), ys.end(), 0);
        std::stable_sort(ys.begin(), ys.end(), [&](size_t a, size_t b) { return box[a][1] < box[b][1]; });
        if (box.size() < 4) return box;
        p1 = box[ys[0]];
        p2 = box[ys[1]];
        p3 = box[ys[2]];
        p4 = box[ys[3]];
    } else if (anyX(cx) && allYNe(cy)) {
        std::vector<P> p12, p34;
        for (const P& p : box) {
            if (double(p[1]) < cy) p12.push_back(p);
            if (double(p[1]) > cy) p34.push_back(p);
        }
        if (p12.empty() || p34.empty()) return box;
        p1 = firstWhere(p12, [&](const P& p) { return p[0] == minOf(p12, 0); });
        p2 = firstWhere(p12, [&](const P& p) { return p[0] == maxOf(p12, 0); });
        p3 = firstWhere(p34, [&](const P& p) { return p[0] == maxOf(p34, 0); });
        p4 = firstWhere(p34, [&](const P& p) { return p[0] == minOf(p34, 0); });
    } else {
        std::vector<P> p14, p23;
        for (const P& p : box) {
            if (double(p[0]) < cx) p14.push_back(p);
            if (double(p[0]) > cx) p23.push_back(p);
        }
        if (p14.empty() || p23.empty()) return box;
        p1 = firstWhere(p14, [&](const P& p) { return p[1] == minOf(p14, 1); });
        p4 = firstWhere(p14, [&](const P& p) { return p[1] == maxOf(p14, 1); });
        p2 = firstWhere(p23, [&](const P& p) { return p[1] == minOf(p23, 1); });
        p3 = firstWhere(p23, [&](const P& p) { return p[1] == maxOf(p23, 1); });
    }
    return {*p1, *p2, *p3, *p4};
}

struct WordBox {
    QString text;
    std::vector<std::array<int64_t, 2>> points;
    // Tight-box extension: x center of each code point of `text` in bordered-image
    // coordinates (CTC column centers mapped like the box corners). Empty when unknown.
    std::vector<double> charCenters;
};

// CalRecBoxes.__call__ for one line: crop image size, detection box (original coordinates),
// recognized text and word info.
std::vector<WordBox> wordBoxes(const cv::Mat& crop, const Quad& box, const RecResult& rec) {
    std::vector<WordBox> out;
    if (crop.empty()) return out;
    const double w = crop.cols, h = crop.rows;

    // cal_ocr_word_box
    const WordInfo& wi = rec.info;
    if (rec.text.empty() || wi.lineTxtLen == 0) return out;
    const double bx0 = 0, by0 = 0, bx1 = w, by1 = h;  // quads_to_rect_bbox(img_box)
    const double avgColWidth = (bx1 - bx0) / wi.lineTxtLen;
    const bool allEnNum = std::all_of(wi.wordTypes.begin(), wi.wordTypes.end(), [](WordType t) { return t == WordType::EnNum; });

    std::vector<std::vector<int>> lineColsWords;
    std::vector<int> lineColsFlat;
    std::vector<QString> contents;
    std::vector<std::vector<int>> contentCols;  // CTC columns of each content entry (tight boxes)
    std::vector<double> charWidths;
    for (size_t i = 0; i < wi.words.size(); ++i) {
        const std::vector<int>& cols = wi.wordCols[i];
        if (allEnNum) {
            lineColsWords.push_back(cols);
            contents.push_back(QString::fromUcs4(wi.words[i].data(), qsizetype(wi.words[i].size())));
            contentCols.push_back(cols);
        } else {
            lineColsFlat.insert(lineColsFlat.end(), cols.begin(), cols.end());
            for (size_t k = 0; k < wi.words[i].size(); ++k) {
                const char32_t c = wi.words[i][k];
                contents.push_back(QString::fromUcs4(&c, 1));
                contentCols.push_back(k < cols.size() ? std::vector<int>{cols[k]} : std::vector<int>{});
            }
        }
        if (cols.size() == 1) continue;
        charWidths.push_back((cols.back() - cols.front()) * avgColWidth / double(cols.size() - 1));
    }
    double avgCharWidth;
    if (rec.text.empty()) avgCharWidth = 0.0;
    else if (!charWidths.empty())
        avgCharWidth = std::accumulate(charWidths.begin(), charWidths.end(), 0.0) / double(charWidths.size());
    else avgCharWidth = (bx1 - bx0) / double(rec.text.size());

    std::vector<CellD> boxes;
    if (allEnNum) {
        for (const auto& cols : lineColsWords) {
            const std::vector<CellD> cells = calcBox(cols, avgCharWidth, avgColWidth, bx0, by0, bx1, by1);
            if (cells.empty()) continue;
            double x0 = cells[0][0][0], y0 = cells[0][0][1], x1 = x0, y1 = y0;
            for (const CellD& c : cells)
                for (const PtD& p : c) {
                    x0 = std::min(x0, p[0]);
                    y0 = std::min(y0, p[1]);
                    x1 = std::max(x1, p[0]);
                    y1 = std::max(y1, p[1]);
                }
            boxes.push_back(CellD{PtD{x0, y0}, PtD{x1, y0}, PtD{x1, y1}, PtD{x0, y1}});
        }
    } else {
        boxes = calcBox(lineColsFlat, avgCharWidth, avgColWidth, bx0, by0, bx1, by1);
    }

    // adjust_box_overlap
    for (size_t i = 0; i + 1 < boxes.size(); ++i) {
        CellD& cur = boxes[i];
        CellD& nxt = boxes[i + 1];
        if (cur[1][0] > nxt[0][0]) {
            const double distance = std::fabs(cur[1][0] - nxt[0][0]);
            cur[1][0] -= distance / 2;
            cur[2][0] -= distance / 2;
            nxt[0][0] += distance - distance / 2;
            nxt[3][0] += distance - distance / 2;
        }
    }

    // get_box_direction
    const double e0 = normF(box[0], box[1]), e1 = normF(box[1], box[2]), e2 = normF(box[2], box[3]),
                 e3 = normF(box[3], box[0]);
    const double bw = std::max(e0, e2), bh = std::max(e1, e3);
    const bool vertical = bw < 1e-6 || std::nearbyint(bh / bw * 100) / 100 >= 1.5;

    // reverse_rotate_crop_image
    float minX = box[0].x, minY = box[0].y;
    for (const auto& p : box) {
        minX = std::min(minX, p.x);
        minY = std::min(minY, p.y);
    }
    const int left = int(minX), top = int(minY);
    Quad bp = box;
    for (auto& p : bp) {
        p.x = p.x - float(left);
        p.y = p.y - float(top);
    }
    const int cropW = int(normF(bp[0], bp[1]));
    const int cropH = int(normF(bp[0], bp[3]));
    const cv::Point2f src[4] = {bp[0], bp[1], bp[2], bp[3]};
    const cv::Point2f dst[4] = {{0, 0}, {float(cropW), 0}, {float(cropW), float(cropH)}, {0, float(cropH)}};
    const cv::Mat M = cv::getPerspectiveTransform(src, dst);
    cv::Mat IM;
    cv::invert(M, IM);

    const size_t count = std::min({contents.size(), boxes.size(), wi.confs.size()});  // zip()
    for (size_t i = 0; i < count; ++i) {
        std::vector<std::array<int64_t, 2>> pts;
        for (const PtD& pt : boxes[i]) {
            double x = pt[0], y = pt[1];
            if (vertical) {
                const double a = -3.14159265358979323846 / 2;  // math.radians(-90)
                const double rx = x * std::cos(a) + y * std::sin(a);
                const double ry = y * std::cos(a) - x * std::sin(a);
                x = rx + cropW;
                y = ry;
            }
            const double* m = IM.ptr<double>(0);
            const double X = m[0] * x + m[1] * y + m[2];
            const double Y = m[3] * x + m[4] * y + m[5];
            const double Z = m[6] * x + m[7] * y + m[8];
            pts.push_back({int64_t(X / Z + left), int64_t(Y / Z + top)});
        }
        WordBox wb{contents[i], orderPoints(pts), {}};
        // Character centers for tight boxes (horizontal lines only; vertical text keeps the
        // interpolation). Not part of the RapidOCR output, so the word boxes are unchanged.
        const std::vector<int>& cc = contentCols[i];
        if (!vertical && !cc.empty() && cc.size() == size_t(contents[i].toUcs4().size())) {
            const double* m = IM.ptr<double>(0);
            const double y = (by0 + by1) / 2;
            for (int col : cc) {
                const double x = std::min(std::max((col + 0.5) * avgColWidth + bx0, bx0), bx1);
                const double X = m[0] * x + m[1] * y + m[2];
                const double Z = m[6] * x + m[7] * y + m[8];
                wb.charCenters.push_back(X / Z + left);
            }
        }
        out.push_back(std::move(wb));
    }
    return out;
}

// Python str.splitlines() (the rec dictionary is read with it).
std::vector<std::u32string> pySplitLines(const std::u32string& s) {
    std::vector<std::u32string> out;
    std::u32string cur;
    for (size_t i = 0; i < s.size(); ++i) {
        const char32_t c = s[i];
        const bool sep = c == U'\n' || c == U'\r' || c == 0x0b || c == 0x0c || c == 0x1c || c == 0x1d || c == 0x1e ||
                         c == 0x85 || c == 0x2028 || c == 0x2029;
        if (!sep) {
            cur.push_back(c);
            continue;
        }
        if (c == U'\r' && i + 1 < s.size() && s[i + 1] == U'\n') ++i;
        out.push_back(cur);
        cur.clear();
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// ------------------------------------------------------------------ engine

class Engine {
public:
    bool load(QString* error) {
        std::lock_guard<std::mutex> lock(mutex_);
        return loadLocked(error);
    }

    bool run(const QImage& image, QVector<OcrLine>* lines, QString* error, const CancelToken* cancel, bool* cancelled) {
        if (cancelled) *cancelled = false;
        const qint64 pixels = qint64(image.width()) * image.height();
        if (pixels > kMaxPixels) {
            if (error)
                *error = QStringLiteral("The image is too large for OCR (%1 megapixels, limit %2).")
                             .arg(pixels / 1000000)
                             .arg(kMaxPixels / 1000000);
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (!loadLocked(error)) return false;
        const auto checkpoint = [cancel]() {
            if (cancel && cancel->isCancelled()) throw OcrCancelled();
        };
        try {
            *lines = runLocked(image, checkpoint);
        } catch (const OcrCancelled&) {
            lines->clear();
            if (cancelled) *cancelled = true;
            return false;
        } catch (const Ort::Exception& e) {
            if (error) *error = QStringLiteral("OCR failed: %1").arg(QString::fromUtf8(e.what()));
            return false;
        } catch (const cv::Exception& e) {
            if (error) *error = QStringLiteral("OCR failed: %1").arg(QString::fromUtf8(e.what()));
            return false;
        } catch (const std::bad_alloc&) {
            if (error) *error = QStringLiteral("OCR failed: not enough memory.");
            return false;
        } catch (const std::exception& e) {
            if (error) *error = QStringLiteral("OCR failed: %1").arg(QString::fromUtf8(e.what()));
            return false;
        }
        return true;
    }

private:
    bool loadLocked(QString* error) {
        if (det_ && cls_ && rec_) return true;
        if (!loadError_.isEmpty()) {
            if (error) *error = loadError_;
            return false;
        }
        QString err;
        auto det = createSession(kDetModel, &err);
        auto cls = det ? createSession(kClsModel, &err) : nullptr;
        auto rec = cls ? createSession(kRecModel, &err) : nullptr;
        if (rec) {
            try {
                Ort::AllocatorWithDefaultOptions alloc;
                const Ort::ModelMetadata meta = rec->GetModelMetadata();
                const Ort::AllocatedStringPtr chars = meta.LookupCustomMetadataMapAllocated("character", alloc);
                if (!chars) {
                    err = QStringLiteral("The recognition model has no character dictionary.");
                } else {
                    const QString text = QString::fromUtf8(chars.get());
                    const QList<uint> u = text.toUcs4();
                    // CTCLabelDecode.get_character: "blank" first, " " last
                    charset_.clear();
                    charset_.push_back(U"");
                    for (const std::u32string& line : pySplitLines(std::u32string(u.begin(), u.end())))
                        charset_.push_back(line);
                    charset_.push_back(U" ");
                }
            } catch (const Ort::Exception& e) {
                err = QString::fromUtf8(e.what());
            }
        }
        if (!err.isEmpty() || !rec) {
            loadError_ = err.isEmpty() ? QStringLiteral("Cannot load the OCR models.") : err;
            if (error) *error = loadError_;
            return false;
        }
        det_ = std::move(det);
        cls_ = std::move(cls);
        rec_ = std::move(rec);
        return true;
    }

    QVector<OcrLine> runLocked(const QImage& image, const std::function<void()>& checkpoint) {
        // python ocr.run_ocr: RGB copy with a 24 px border of the (0, 0) pixel color. The
        // RGB array goes to RapidOCR as an ndarray, so it is used as-is (no BGR conversion).
        const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
        if (rgb.isNull() || rgb.width() == 0 || rgb.height() == 0) return {};
        const QRgb fill = rgb.pixel(0, 0);
        const int oriW = rgb.width() + 2 * kBorder, oriH = rgb.height() + 2 * kBorder;
        cv::Mat ori(oriH, oriW, CV_8UC3, cv::Scalar(qRed(fill), qGreen(fill), qBlue(fill)));
        for (int y = 0; y < rgb.height(); ++y)
            memcpy(ori.ptr<uchar>(y + kBorder) + kBorder * 3, rgb.constScanLine(y), size_t(rgb.width()) * 3);

        // RapidOCR.preprocess_img: resize_image_within_bounds
        cv::Mat img = ori;
        double ratioH = 1.0, ratioW = 1.0;
        auto resizeTo = [&](double ratio) {
            const int h = img.rows, w = img.cols;
            int rh = int(h * ratio), rw = int(w * ratio);
            rh = int(roundHalfEven(rh / 32.0) * 32);
            rw = int(roundHalfEven(rw / 32.0) * 32);
            if (rh <= 0 || rw <= 0) throw cv::Exception(0, "resize_w or resize_h is less than or equal to 0", "resize", __FILE__, __LINE__);
            cv::Mat r;
            cv::resize(img, r, cv::Size(rw, rh));
            img = r;
            ratioH = double(h) / rh;
            ratioW = double(w) / rw;
        };
        if (std::max(img.rows, img.cols) > kMaxSideLen)
            resizeTo(img.rows > img.cols ? double(kMaxSideLen) / img.rows : double(kMaxSideLen) / img.cols);
        if (std::min(img.rows, img.cols) < kMinSideLen)
            resizeTo(img.rows < img.cols ? double(kMinSideLen) / img.rows : double(kMinSideLen) / img.cols);

        // apply_vertical_padding
        int padTop = 0;
        {
            const int h = img.rows, w = img.cols;
            if (h <= kMinHeight || double(w) / h > kWidthHeightRatio) {
                const int newH = std::max(int(w / kWidthHeightRatio), kMinHeight) * 2;
                padTop = int(std::abs(newH - h) / 2.0);
                cv::Mat padded;
                cv::copyMakeBorder(img, padded, padTop, padTop, 0, 0, cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0));
                img = padded;
            }
        }

        checkpoint();
        std::vector<Quad> boxes = detectText(*det_, img);
        checkpoint();
        if (boxes.empty()) return {};

        std::vector<cv::Mat> crops;
        for (const Quad& b : boxes) crops.push_back(rotateCrop(img, b));
        std::vector<cv::Mat> clsImgs;
        for (const cv::Mat& c : crops) clsImgs.push_back(c.clone());
        classify(*cls_, clsImgs, checkpoint);
        const std::vector<RecResult> rec = recognize(*rec_, charset_, clsImgs, checkpoint);
        checkpoint();

        // map_boxes_to_original (float32), map_img_to_original
        for (Quad& q : boxes) {
            for (auto& p : q) {
                p.y -= float(padTop);
                p.x *= float(ratioW);
                p.y *= float(ratioH);
                if (p.x < 0) p.x = 0;
                if (p.y < 0) p.y = 0;
                if (p.x > float(oriW)) p.x = float(oriW);
                if (p.y > float(oriH)) p.y = float(oriH);
            }
        }
        if (ratioH != 1.0 || ratioW != 1.0) {
            for (cv::Mat& c : crops) {
                const int h = int(roundHalfEven(c.rows * ratioH)), w = int(roundHalfEven(c.cols * ratioW));
                cv::Mat r;
                cv::resize(c, r, cv::Size(w, h));
                c = r;
            }
        }

        // drop empty texts
        std::vector<size_t> valid;
        for (size_t i = 0; i < rec.size(); ++i) {
            bool blank = true;
            for (char32_t c : rec[i].text)
                if (!pyIsSpace(c)) {
                    blank = false;
                    break;
                }
            if (!blank) valid.push_back(i);
        }

        // calc_word_boxes: lines without word boxes are dropped from the word list (RapidOCR
        // then indexes this list by line, the same misalignment is kept on purpose).
        std::vector<std::vector<WordBox>> wordResults;
        for (size_t i : valid) {
            std::vector<WordBox> wb = wordBoxes(crops[i], boxes[i], rec[i]);
            if (!wb.empty()) wordResults.push_back(std::move(wb));
        }
        // filter_by_text_score
        std::vector<size_t> kept;
        std::vector<std::vector<WordBox>> keptWords;
        for (size_t k = 0; k < valid.size(); ++k) {
            const size_t i = valid[k];
            if (rec[i].score < kTextScore) continue;
            if (k < wordResults.size() && !wordResults[k].empty()) keptWords.push_back(wordResults[k]);
            kept.push_back(i);
        }

        // python ocr.run_ocr: rectangles shifted back from the bordered image
        QVector<OcrLine> lines;
        for (size_t n = 0; n < kept.size(); ++n) {
            const Quad& q = boxes[kept[n]];
            OcrLine l;
            l.id = int(n);
            l.text = QString::fromUcs4(rec[kept[n]].text.data(), qsizetype(rec[kept[n]].text.size()));
            l.x0 = l.x1 = double(q[0].x) - kBorder;
            l.y0 = l.y1 = double(q[0].y) - kBorder;
            for (const auto& p : q) {
                l.x0 = std::min(l.x0, double(p.x) - kBorder);
                l.y0 = std::min(l.y0, double(p.y) - kBorder);
                l.x1 = std::max(l.x1, double(p.x) - kBorder);
                l.y1 = std::max(l.y1, double(p.y) - kBorder);
            }
            if (n < keptWords.size()) {
                for (const WordBox& wb : keptWords[n]) {
                    Word w;
                    w.text = wb.text;
                    w.x0 = w.x1 = double(wb.points[0][0]) - kBorder;
                    w.y0 = w.y1 = double(wb.points[0][1]) - kBorder;
                    for (const auto& p : wb.points) {
                        w.x0 = std::min(w.x0, double(p[0]) - kBorder);
                        w.y0 = std::min(w.y0, double(p[1]) - kBorder);
                        w.x1 = std::max(w.x1, double(p[0]) - kBorder);
                        w.y1 = std::max(w.y1, double(p[1]) - kBorder);
                    }
                    for (double cx : wb.charCenters) w.charCenters.append(cx - kBorder);
                    l.words.append(w);
                }
            }
            lines.append(l);
        }
        std::stable_sort(lines.begin(), lines.end(), [](const OcrLine& a, const OcrLine& b) {
            const double ka = roundHalfEven(a.y0 / 8), kb = roundHalfEven(b.y0 / 8);
            if (ka != kb) return ka < kb;
            return a.x0 < b.x0;
        });
        for (int i = 0; i < lines.size(); ++i) lines[i].id = i;
        return lines;
    }

    std::mutex mutex_;
    std::unique_ptr<Ort::Session> det_, cls_, rec_;
    std::vector<std::u32string> charset_;
    QString loadError_;
};

Engine& engine() {
    static Engine e;
    return e;
}

}  // namespace

bool warmUpOcr(QString* error) { return engine().load(error); }

bool runOcr(const QImage& image, QVector<OcrLine>* lines, QString* error, const CancelToken* cancel, bool* cancelled) {
    return engine().run(image, lines, error, cancel, cancelled);
}

}  // namespace aa::detail

namespace aa {

bool warmUpDetector(QString* error) { return detail::warmUpOcr(error); }

}  // namespace aa
