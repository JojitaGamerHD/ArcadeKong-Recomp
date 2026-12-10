find_package(Git REQUIRED)

# Stage the pinned dependencies with the Arcade Bros 1.0.9 UI/runtime changes.
function(kong_stage_dependency name original output)
    set(patches "${name}.patch" ${ARGN})
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" branding_revision)
    set(revisions "${branding_revision};${original}")
    foreach(patch IN LISTS patches)
        set(path "${CMAKE_CURRENT_SOURCE_DIR}/patches/${patch}")
        file(SHA256 "${path}" digest)
        list(APPEND revisions "${digest}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    endforeach()
    string(SHA256 revision "${revisions}")
    string(SUBSTRING "${revision}" 0 10 id)
    set(stage_root "${CMAKE_CURRENT_BINARY_DIR}/d")
    set(staged "${stage_root}/${id}")
    if(NOT EXISTS "${staged}/.prepared")
        file(MAKE_DIRECTORY "${staged}")
        file(COPY "${original}/" DESTINATION "${staged}" PATTERN ".git" EXCLUDE)
        foreach(patch IN LISTS patches)
            execute_process(COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${stage_root}"
                "${GIT_EXECUTABLE}" apply "${CMAKE_CURRENT_SOURCE_DIR}/patches/${patch}"
                WORKING_DIRECTORY "${staged}" COMMAND_ERROR_IS_FATAL ANY)
        endforeach()
        if(name STREQUAL "recomp-ui")
            kong_brand_menu("${staged}")
        elseif(name STREQUAL "nesrecomp")
            kong_brand_runtime("${staged}")
        endif()
        file(TOUCH "${staged}/.prepared")
    endif()
    set(${output} "${staged}" PARENT_SCOPE)
endfunction()

function(kong_brand_menu directory)
    set(file "${directory}/src/common/backends/imgui/launcher_imgui.cpp")
    file(READ "${file}" source)
    string(REPLACE "ARCADE BROS 1983 RECOMP" "ARCADE KONG RECOMP" source "${source}")
    string(REPLACE "mario_bros_titulo.png" "arcade_kong_logo.png" source "${source}")
    # The main blue in assets/img/arcade_kong_logo.png is #4240FF.
    string(REPLACE "label_color = IM_COL32(222, 54, 14, 255)"
        "label_color = IM_COL32(66, 64, 255, 255)" source "${source}")
    # The attached Kong title is taller than the Bros logo. Keep the same
    # vertical space above the options while preserving the artwork's ratio.
    string(REPLACE
        [=[    constexpr float width = 780, top = 112, gap = 21;
    const float height = width * static_cast<float>(g_arcade_title_logo.h) / static_cast<float>(g_arcade_title_logo.w);]=]
        [=[    constexpr float max_width = 780, max_height = 240, top = 112, gap = 21;
    const float aspect = static_cast<float>(g_arcade_title_logo.w) / static_cast<float>(g_arcade_title_logo.h);
    const float width = std::min(max_width, max_height * aspect);
    const float height = width / aspect;]=]
        source "${source}")
    string(REPLACE "Pon tu ROM en /rom/game.nes" "Selecciona tu copia de Donkey Kong para NES." source "${source}")
    string(REPLACE "La ROM de /rom/game.nes no es compatible." "La ROM elegida no es compatible." source "${source}")
    string(REPLACE "No se pudo preparar /rom/game.nes." "No se pudo abrir la ROM." source "${source}")
    string(REPLACE "ROM local preparada." "ROM compatible cargada." source "${source}")
    file(WRITE "${file}" "${source}")
    set(file "${directory}/src/common/backends/imgui/arcade_menu_canvas.h")
    file(READ "${file}" source)
    string(REPLACE "PON TU ROM EN /ROM/GAME.NES" "SELECCIONA TU COPIA DE DONKEY KONG PARA NES." source "${source}")
    string(REPLACE "PLACE YOUR ROM IN /ROM/GAME.NES" "SELECT YOUR DONKEY KONG NES ROM." source "${source}")
    string(REPLACE "LA ROM DE /ROM/GAME.NES NO ES COMPATIBLE." "LA ROM ELEGIDA NO ES COMPATIBLE." source "${source}")
    string(REPLACE "THE ROM IN /ROM/GAME.NES IS NOT SUPPORTED." "THE SELECTED ROM IS NOT SUPPORTED." source "${source}")
    string(REPLACE "NO SE PUDO PREPARAR /ROM/GAME.NES." "NO SE PUDO ABRIR LA ROM." source "${source}")
    string(REPLACE "COULD NOT PREPARE /ROM/GAME.NES." "COULD NOT OPEN THE ROM." source "${source}")
    string(REPLACE "ROM LOCAL PREPARADA." "ROM COMPATIBLE CARGADA." source "${source}")
    file(WRITE "${file}" "${source}")
endfunction()

function(kong_brand_runtime directory)
    set(file "${directory}/runner/cyc/cyc_ui_launcher.c")
    file(READ "${file}" source)
    string(REPLACE "JUEGO ORIGINAL: MARIO BROS." "JUEGO ORIGINAL: DONKEY KONG" source "${source}")
    string(REPLACE "(1983) - NINTENDO" "(NES) - NINTENDO" source "${source}")
    string(REPLACE "assets/img/arcade_bros_1983.png" "assets/img/arcade_kong_logo.png" source "${source}")
    file(WRITE "${file}" "${source}")
endfunction()
