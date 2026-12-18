function(instrument header anchor replacement)
    set(src "${plugkit_SOURCE_DIR}/dsp/include/plugkit/${header}.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
    file(READ "${src}" original)
    string(REPLACE "${anchor}" "${replacement}" patched "${original}")
    if(patched STREQUAL original)
        message(FATAL_ERROR "Review the measurement tap for ${header} at the new Plugkit pin")
    endif()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/probe/plugkit/${header}.h"
        "#include \"Timeline.h\"\n${patched}")
endfunction()

instrument(SpectralDenoiseStage "spectrum_[static_cast<std::size_t> (bin)] = { mag.real() * scale"
    "scale = timeline::bin(scale); spectrum_[static_cast<std::size_t> (bin)] = { mag.real() * scale")
instrument(Gate "const double reductionDb = step (noSidechain, plugkit::gainToDecibels (louder));"
    "const double reductionDb = timeline::gate(step (noSidechain, plugkit::gainToDecibels (louder)));")
foreach(header AdaptiveDeHumStage GatedDeHumStage)
    instrument(${header} "depthSmoothers_[slot].skip (runSamples);
        recomputeSlots ();" "depthSmoothers_[slot].skip (runSamples);
        recomputeSlots (); timeline::bank(coefficients_.data(), slotCount_);")
endforeach()

# The linked protection envelope is part of the measured gain timeline.
set(engine "${PROJECT_SOURCE_DIR}/engine/src/Engine.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${engine}")
file(READ "${engine}" source)
set(anchor "return { attack, contribution * decay };")
string(REPLACE "${anchor}" "return { timeline::preservation.apply (attack), timeline::preservation.apply (contribution * decay) };"
       traced "${source}")
if(traced STREQUAL source)
    message(FATAL_ERROR "Review the linked protection tap")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/probe/Engine.cpp" "#include \"Timeline.h\"\n${traced}")
add_executable(noise1_probe evidence/Render.cpp "${CMAKE_CURRENT_BINARY_DIR}/probe/Engine.cpp")
target_compile_definitions(noise1_probe PRIVATE NOISE1_TRACE=1)
target_include_directories(noise1_probe PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/probe" evidence ../engine/include)
target_link_libraries(noise1_probe PRIVATE plugkit::dsp)
add_executable(noise1_reference evidence/Render.cpp)
target_link_libraries(noise1_reference PRIVATE noise1::engine)
