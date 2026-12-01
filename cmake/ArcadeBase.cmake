find_package(Git REQUIRED)

# Stage the pinned dependencies with the Arcade Bros 1.0.9 UI/runtime changes.
function(kong_stage_dependency name original output)
    set(patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/${name}.patch")
    file(SHA256 "${patch}" revision)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" branding_revision)
    string(SHA256 revision "${revision};${branding_revision};${original}")
    string(SUBSTRING "${revision}" 0 10 id)
    set(staged "${CMAKE_CURRENT_BINARY_DIR}/d/${id}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch}")
    if(NOT EXISTS "${staged}/.prepared")
        file(MAKE_DIRECTORY "${staged}")
        file(COPY "${original}/" DESTINATION "${staged}" PATTERN ".git" EXCLUDE)
        execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${patch}"
            WORKING_DIRECTORY "${staged}" COMMAND_ERROR_IS_FATAL ANY)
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
endfunction()

function(kong_brand_runtime directory)
    set(file "${directory}/runner/cyc/cyc_ui_launcher.c")
    file(READ "${file}" source)
    string(REPLACE "JUEGO ORIGINAL: MARIO BROS." "JUEGO ORIGINAL: DONKEY KONG" source "${source}")
    string(REPLACE "(1983) - NINTENDO" "(NES) - NINTENDO" source "${source}")
    string(REPLACE "assets/img/arcade_bros_1983.png" "assets/img/arcade_kong_logo.png" source "${source}")
    file(WRITE "${file}" "${source}")
endfunction()
