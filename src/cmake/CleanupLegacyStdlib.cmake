# Remove only known, generated libraries superseded by the unified AxiomStd.
foreach(legacy IN ITEMS AxiomNative.dll AxiomNative.lib libAxiomNative.so libAxiomNative.dylib
        libAxiomNative.dll.a AxiomSystem.dll AxiomSystem.lib libAxiomSystem.so libAxiomSystem.dylib
        libAxiomSystem.dll.a)
    file(REMOVE "${CMAKE_INSTALL_PREFIX}/bin/${legacy}")
endforeach()
file(REMOVE "${CMAKE_INSTALL_PREFIX}/bin/include/AxiomSystem.hpp")
