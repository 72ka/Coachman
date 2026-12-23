find_package(Qt5 REQUIRED COMPONENTS Core Gui Qml Quick Network DBus Positioning)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SAILFISHAPP REQUIRED IMPORTED_TARGET sailfishapp)
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse libpulse-simple)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

add_executable(harbour-coachman
    src/main.cpp
    src/Controller.cpp
    src/BluetoothLink.cpp
    src/CarSound.cpp
    src/PhoneSpeaker.cpp
    src/ScreenPreview.cpp
    src/MediaPlayer.cpp
    src/AndroidApp.cpp
    src/VideoSource.cpp
    src/VoiceSearch.cpp
    src/WifiJoiner.cpp
    src/UsbLink.cpp
    certificates.qrc
)
target_compile_definitions(harbour-coachman PRIVATE
    COACHMAN_VERSION="${COACHMAN_VERSION}"
    COACHMAN_WIRELESS=$<BOOL:${COACHMAN_WIRELESS}>
)
target_link_libraries(harbour-coachman PRIVATE
    coachman-core
    coachman-encoder
    coachman-carui
    coachman-voice
    Qt5::Core Qt5::Gui Qt5::Qml Qt5::Quick Qt5::Network Qt5::DBus Qt5::Positioning
    PkgConfig::SAILFISHAPP
    PkgConfig::PULSE
)

install(TARGETS harbour-coachman RUNTIME DESTINATION bin)
install(FILES ${CMAKE_SOURCE_DIR}/rpm/coachman-usbd.service DESTINATION lib/systemd/system)
install(FILES ${CMAKE_SOURCE_DIR}/third_party/openh264/LICENSE DESTINATION share/harbour-coachman
        RENAME LICENSE.openh264)
install(FILES ${CMAKE_SOURCE_DIR}/third_party/flite/COPYING DESTINATION share/harbour-coachman
        RENAME LICENSE.flite)
install(DIRECTORY qml DESTINATION share/harbour-coachman)
install(FILES ${CMAKE_SOURCE_DIR}/harbour-coachman.desktop DESTINATION share/applications)
foreach(size 86x86 108x108 128x128 172x172)
    install(FILES ${CMAKE_SOURCE_DIR}/icons/${size}/harbour-coachman.png
            DESTINATION share/icons/hicolor/${size}/apps)
endforeach()
