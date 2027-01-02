# Local authoring utility. Do not ship this with the game or run it at install time.
add_executable(ctr_pack_pages EXCLUDE_FROM_ALL tools/PackPages.c)
target_include_directories(ctr_pack_pages PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ctr_pack_pages PRIVATE c_std_17)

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
                "/out:$<SHELL_PATH:${ctr_pack_dir}/Install Packs.exe>" /resource:track_stream.py,track_stream.py
                PackInstaller.cs CompactRacers.cs CompactTracks.cs
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tools"
            COMMENT "Building the optional racer and track pack installer"
            VERBATIM
        )
        get_filename_component(ctr_pack_framework "${CTR_PACK_CSC}" DIRECTORY)
        set(CTR_PACK_GARAGE_DEFAULT_FILE "" CACHE FILEPATH "Optional file containing a shareable Pack Garage catalogue link")
        set(ctr_garage_resource "")
        if(CTR_PACK_GARAGE_DEFAULT_FILE)
            file(READ "${CTR_PACK_GARAGE_DEFAULT_FILE}" ctr_garage_url)
            string(STRIP "${ctr_garage_url}" ctr_garage_url)
            if(NOT ctr_garage_url MATCHES "^https://drive[.]google[.]com/file/d/[A-Za-z0-9_-]+/view([?]resourcekey=[A-Za-z0-9_-]+)?$")
                message(FATAL_ERROR "The Pack Garage default must be a canonical Drive file link to pack-garage.zip")
            endif()
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CTR_PACK_GARAGE_DEFAULT_FILE}")
            set(ctr_garage_resource "/resource:$<SHELL_PATH:${CTR_PACK_GARAGE_DEFAULT_FILE}>,PackGarage.default")
        endif()
        add_custom_target(ctr_pack_garage
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${ctr_pack_dir}"
            COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB "${CTR_PACK_CSC}" /nologo /target:winexe /optimize+ /debug-
                /codepage:65001 /main:Unlimited.Picker ${ctr_garage_resource}
                "/lib:$<SHELL_PATH:${ctr_pack_framework}/WPF>"
                /r:WindowsBase.dll /r:PresentationCore.dll /r:PresentationFramework.dll /r:System.Xaml.dll /r:System.Security.dll
                /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll
                /r:System.Runtime.Serialization.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll
                "/out:$<SHELL_PATH:${ctr_pack_dir}/Browse Packs.exe>"
                /resource:track_stream.py,track_stream.py /resource:pack-garage\\Library.xaml,Library.xaml
                PackInstaller.cs CompactRacers.cs CompactTracks.cs
                pack-garage\\Library.cs pack-garage\\Picker.cs pack-garage\\TrackStorage.cs pack-garage\\Distribution.cs pack-garage\\GoogleDrive.cs
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tools"
            COMMENT "Building Pack Garage for local folders and Drive libraries"
            VERBATIM
        )
        add_dependencies(crash_team_racing_expanded ctr_pack_installer ctr_pack_garage)
        if(CTR_PORTABLE_RELEASE)
            add_custom_target(ctr_portable_launcher
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${ctr_pack_dir}"
                COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB "${CTR_PACK_CSC}" /nologo /target:winexe /optimize+ /debug-
                    /r:System.Windows.Forms.dll /r:System.Drawing.dll
                    "/out:$<SHELL_PATH:${ctr_pack_dir}/Play CTR Funlimited.exe>" PortableLauncher.cs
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
