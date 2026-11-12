# Detect module (agent C): OCR + regex rules + Ollama + redaction.
include(FetchContent)

# --- ONNX Runtime: official release zip, pinned and verified. Only the headers and
# onnxruntime.dll are used: the DLL is embedded as a Qt resource and loaded at run time
# (LoadLibraryW + GetProcAddress("OrtGetApiBase")), so nothing links against onnxruntime.lib.
set(AA_ORT_VERSION 1.31.1)
FetchContent_Declare(onnxruntime_bin
    URL https://github.com/microsoft/onnxruntime/releases/download/v${AA_ORT_VERSION}/onnxruntime-win-x64-${AA_ORT_VERSION}.zip
    URL_HASH SHA256=5869e26bb25314375f2d5ef1877e3ea06b1543d6c710e6e4a1ec2f7177ab4b2c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    # The zip has no CMake project: point SOURCE_SUBDIR to a folder that does not exist so
    # FetchContent_MakeAvailable only downloads and extracts it.
    SOURCE_SUBDIR no-cmake-project
)
FetchContent_MakeAvailable(onnxruntime_bin)
set(AA_ORT_DIR ${onnxruntime_bin_SOURCE_DIR})
if(NOT EXISTS ${AA_ORT_DIR}/lib/onnxruntime.dll)
    message(FATAL_ERROR "onnxruntime.dll not found in ${AA_ORT_DIR}/lib")
endif()

# --- RapidOCR models (not committed): copied from the rapidocr package into the build.
# The environment variable AA_RAPIDOCR_MODELS_DIR, when set, replaces the default (used by CI,
# which downloads the three models instead of installing Python).
if(DEFINED ENV{AA_RAPIDOCR_MODELS_DIR})
    file(TO_CMAKE_PATH "$ENV{AA_RAPIDOCR_MODELS_DIR}" _aa_models_default)
else()
    set(_aa_models_default
        "$ENV{LOCALAPPDATA}/Programs/Python/Python313/Lib/site-packages/rapidocr/models")
endif()
set(AA_RAPIDOCR_MODELS_DIR "${_aa_models_default}"
    CACHE PATH "Folder holding the RapidOCR .onnx models (PP-OCRv6 det/rec small, ppocr v2.0 cls)")
set(AA_OCR_MODELS
    PP-OCRv6_det_small.onnx
    ch_ppocr_mobile_v2.0_cls_mobile.onnx
    PP-OCRv6_rec_small.onnx)

set(AA_EMBED_DIR ${CMAKE_CURRENT_BINARY_DIR}/embedded)
set(AA_EMBED_FILES)
foreach(model ${AA_OCR_MODELS})
    if(NOT EXISTS "${AA_RAPIDOCR_MODELS_DIR}/${model}")
        message(FATAL_ERROR
            "OCR model ${model} not found in AA_RAPIDOCR_MODELS_DIR=${AA_RAPIDOCR_MODELS_DIR}
"
            "Install the Python package (py -3.13 -m pip install rapidocr) or point the cache variable "
            "to a folder holding the three .onnx files, then reconfigure, for example:
"
            "  cmake --preset default -DAA_RAPIDOCR_MODELS_DIR=C:/path/to/rapidocr/models")
    endif()
    configure_file("${AA_RAPIDOCR_MODELS_DIR}/${model}" "${AA_EMBED_DIR}/models/${model}" COPYONLY)
    list(APPEND AA_EMBED_FILES "${AA_EMBED_DIR}/models/${model}")
endforeach()
configure_file("${AA_ORT_DIR}/lib/onnxruntime.dll" "${AA_EMBED_DIR}/runtime/onnxruntime.dll" COPYONLY)
list(APPEND AA_EMBED_FILES "${AA_EMBED_DIR}/runtime/onnxruntime.dll")

find_package(OpenCV REQUIRED COMPONENTS core imgproc)

add_library(aa_detect STATIC
    DetectInternal.h
    Rules.cpp
    TextHelpers.cpp
    Prompt.cpp
    Redact.cpp
    Refine.cpp
    Wrap.cpp
    OrtRuntime.h OrtRuntime.cpp
    OcrEngine.h OcrEngine.cpp
    OllamaClient.h OllamaClient.cpp
    Detect.cpp
)
target_include_directories(aa_detect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(aa_detect PRIVATE ${AA_ORT_DIR}/include)
target_compile_definitions(aa_detect PRIVATE AA_ORT_VERSION="${AA_ORT_VERSION}")
target_link_libraries(aa_detect PUBLIC aa_common Qt6::Core Qt6::Gui Qt6::Network)
target_link_libraries(aa_detect PRIVATE opencv_core opencv_imgproc)

# Large binary resources: BIG_RESOURCES writes them straight into an object file.
qt_add_resources(aa_detect aa_detect_embedded
    PREFIX "/aa"
    BASE ${AA_EMBED_DIR}
    BIG_RESOURCES
    FILES ${AA_EMBED_FILES}
)
