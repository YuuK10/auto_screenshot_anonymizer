#include "DetectApi.h"

namespace aa {

DetectOptions detectOptionsFrom(const AppSettings& s) {
    DetectOptions o;
    o.useAi = s.detectionMode == DetectionMode::Ollama;
    o.host = s.ollamaHost;
    o.model = s.ollamaModel;
    o.think = s.think;
    o.timeoutSec = s.timeoutSec;
    o.maxSide = s.maxSide;
    o.tightBoxes = s.tightBoxes;
    o.wrappedValues = s.wrappedValues;
    o.enabledCategories = s.enabledCategories;
    o.customRules = s.customRules;
    return o;
}

}  // namespace aa
