# Static libraries, static CRT (/MT), release only.
# Release-only halves the dependency build time. Consequence: the app must be built with
# CMAKE_BUILD_TYPE Release or RelWithDebInfo (never Debug, the MSVC runtime/iterator debug
# levels would not match).
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
