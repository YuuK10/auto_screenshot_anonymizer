# Detect module tests (agent C). Golden data comes from python/make_golden.py.
aa_add_test(test_rules SOURCES test_rules.cpp Golden.h LIBS aa_detect)
aa_add_test(test_spans SOURCES test_spans.cpp Golden.h LIBS aa_detect)
aa_add_test(test_prompt SOURCES test_prompt.cpp Golden.h LIBS aa_detect)
aa_add_test(test_merge SOURCES test_merge.cpp Golden.h LIBS aa_detect)
aa_add_test(test_pixelate SOURCES test_pixelate.cpp Golden.h LIBS aa_detect)
aa_add_test(test_span_to_box SOURCES test_span_to_box.cpp Golden.h LIBS aa_detect)
aa_add_test(test_ocr SOURCES test_ocr.cpp Golden.h LIBS aa_detect)
# Qt cannot decode WebP samples: PNG copies (PIL convert("RGB")) live in tests/detect/data.
target_compile_definitions(test_ocr PRIVATE AA_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
set_tests_properties(test_ocr PROPERTIES TIMEOUT 600)
aa_add_test(test_detect_mapping SOURCES test_detect_mapping.cpp Golden.h LIBS aa_detect)
aa_add_test(test_tight_boxes SOURCES test_tight_boxes.cpp LIBS aa_detect)
# Real fonts: the "minimal" platform renders glyphs as empty boxes unless enable_fonts is set.
set_tests_properties(test_tight_boxes PROPERTIES TIMEOUT 600 ENVIRONMENT "QT_QPA_PLATFORM=minimal:enable_fonts")
# Values wrapped over several lines (docs/PLAN.md section 3.23), synthetic OCR lines.
aa_add_test(test_wrapped SOURCES test_wrapped.cpp LIBS aa_detect)
