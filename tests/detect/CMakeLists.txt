# Detect module tests (agent C). Golden data comes from python/make_golden.py.
aa_add_test(test_rules SOURCES test_rules.cpp Golden.h LIBS aa_detect)
aa_add_test(test_spans SOURCES test_spans.cpp Golden.h LIBS aa_detect)
aa_add_test(test_prompt SOURCES test_prompt.cpp Golden.h LIBS aa_detect)
aa_add_test(test_merge SOURCES test_merge.cpp Golden.h LIBS aa_detect)
aa_add_test(test_pixelate SOURCES test_pixelate.cpp Golden.h LIBS aa_detect)
