# Collects the licenses of everything that is part of an exported game in one file.
function(kiln_write_licenses output)
    set(root ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
    set(text "This game was made with Kiln, which contains the following software. The game itself is not part of this.\n")
    function(add_license name content)
        string(APPEND text "\n================ ${name} ================\n\n${content}\n")
        set(text "${text}" PARENT_SCOPE)
    endfunction()
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE content)
    add_license("Kiln" "${content}")
    foreach(file bc7enc/LICENSE cgltf/LICENSE glfw/LICENSE.md glm/copying.txt glslang/LICENSE.txt jolt/LICENSE json/LICENSE.MIT meshoptimizer/LICENSE.md miniaudio/LICENSE
            noto/LICENSE nvrhi/LICENSE.txt nvrhi/ThirdPartyLicenses.txt stb/LICENSE ufbx/LICENSE vulkan-headers/LICENSE.md)
        file(READ ${root}/${file} content)
        get_filename_component(name ${file} DIRECTORY)
        add_license("${name}" "${content}")
    endforeach()
    # These two keep their license inside a source file.
    file(READ ${root}/lua/lua.h content)
    string(FIND "${content}" "* Copyright (C)" start)
    string(SUBSTRING "${content}" ${start} -1 content)
    string(FIND "${content}" "*****" end)
    string(SUBSTRING "${content}" 0 ${end} content)
    add_license("lua" "${content}")
    file(READ ${root}/mikktspace/mikktspace.h content)
    string(FIND "${content}" "Copyright (C)" start)
    string(SUBSTRING "${content}" ${start} -1 content)
    string(FIND "${content}" "*/" end)
    string(SUBSTRING "${content}" 0 ${end} content)
    add_license("mikktspace" "${content}")
    # Exported games for macOS contain it. Homebrew's copy is the one that they get.
    if(APPLE)
        find_file(KILN_MOLTENVK_LICENSE LICENSE NO_DEFAULT_PATH
            PATHS /opt/homebrew/opt/molten-vk /usr/local/opt/molten-vk)
        if(KILN_MOLTENVK_LICENSE)
            file(READ ${KILN_MOLTENVK_LICENSE} content)
            add_license("MoltenVK" "${content}")
        else()
            message(WARNING "The license of MoltenVK is missing, so do not pass on exported games. Run `brew install molten-vk`")
        endif()
    endif()
    # Its C library and threads are part of programs that it builds.
    if(MINGW)
        find_file(KILN_MINGW_LICENSE NAMES copyright COPYING.MinGW-w64-runtime.txt NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
            PATHS /usr/share/doc/mingw-w64-common /usr/share/licenses/mingw-w64-crt)
        if(KILN_MINGW_LICENSE)
            file(READ ${KILN_MINGW_LICENSE} content)
            add_license("MinGW-w64" "${content}")
        else()
            message(WARNING "The license of MinGW-w64 is missing, so do not pass on these programs")
        endif()
    endif()
    # A few lines of tonemap.frag.
    add_license("AgX fit" "MIT License\n\nCopyright (c) 2024 Missing Deadlines (Benjamin Wrensch)\n
Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the \"Software\"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:\n
The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.\n
THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.")
    file(WRITE ${output} "${text}")
endfunction()
