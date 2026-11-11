# Capture module tests (agent A).
aa_add_test(test_hotkeys SOURCES test_hotkeys.cpp LIBS aa_capture)
aa_add_test(test_snapping SOURCES test_snapping.cpp LIBS aa_capture)
aa_add_test(test_nudge SOURCES test_nudge.cpp LIBS aa_capture)
