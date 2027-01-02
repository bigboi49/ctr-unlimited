# The Windows installer is separate from the game. Other platforms can unpack
# the same data folders manually, without a managed runtime in the game.
if(WIN32 AND CMAKE_HOST_WIN32)
    find_program(CTR_PACK_CSC csc.exe
        PATHS "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319"
              "$ENV{WINDIR}/Microsoft.NET/Framework/v4.0.30319" NO_DEFAULT_PATH)
    if(CTR_PACK_CSC)
        set(ctr_pack_dir "$<TARGET_FILE_DIR:crash_team_racing_expanded>")
        add_custom_target(ctr_pack_installer
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${ctr_pack_dir}"
            COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB "${CTR_PACK_CSC}" /nologo /target:winexe /optimize+ /debug-
                /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll
                /r:System.Runtime.Serialization.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll
                "/out:$<SHELL_PATH:${ctr_pack_dir}/Install Packs.exe>" PackInstaller.cs
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tools"
            COMMENT "Building the optional racer and track pack installer"
            VERBATIM
        )
        add_dependencies(crash_team_racing_expanded ctr_pack_installer)
        if(CTR_PORTABLE_RELEASE)
            add_custom_target(ctr_portable_launcher
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${ctr_pack_dir}"
                COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB "${CTR_PACK_CSC}" /nologo /target:winexe /optimize+ /debug-
                    /r:System.Windows.Forms.dll /r:System.Drawing.dll
                    "/out:$<SHELL_PATH:${ctr_pack_dir}/Play CTR Unlimited.exe>" PortableLauncher.cs
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tools"
                COMMENT "Building the portable first-run launcher"
                VERBATIM
            )
            add_dependencies(crash_team_racing_expanded ctr_portable_launcher)
        endif()
    elseif(CTR_PORTABLE_RELEASE)
        message(FATAL_ERROR "Packaging the Windows release requires the .NET Framework compiler for setup and pack installation.")
    else()
        message(STATUS "No .NET Framework compiler. Use the manual pack installation instructions.")
    endif()
endif()
