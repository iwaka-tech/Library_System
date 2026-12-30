# ---------------------------------------------------------------------
# Готовата папка: програмата на библиотекаря и студентското приложение
# заедно, с всичко, което им трябва. Тръгва с двойно щракване, без Qt Creator
# и без инсталиране. Как е подредена и защо: docs/gotova-papka.md.
#
#   cmake --install build/release --prefix "C:/Библиотека"
#
# Подпапката „данни“ (базата и книгите) не се пипа. Затова същата команда
# слага и нова версия върху старата.
# ---------------------------------------------------------------------
set(ICONS ${CMAKE_CURRENT_SOURCE_DIR}/icons) # .ico файловете са направени от .svg до тях

# Икона и име на програмата в самия .exe файл.
function(add_program_info target name icon)
    set(INFO_NAME ${name})
    set(INFO_ICON ${ICONS}/${icon})
    set(INFO_MANIFEST ${ARGN}) # само за малките програми; Qt се грижи сам за своите
    configure_file(program.rc.in ${CMAKE_CURRENT_BINARY_DIR}/${target}.rc)
    target_sources(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/${target}.rc)
endfunction()

add_program_info(LibrarySystem "Библиотекари" librarians.ico)
add_program_info(LibraryStudents "Студентско приложение" students.ico)

# Файловете най-горе в папката (вж. start.cpp).
function(add_start_program target program name icon)
    add_executable(${target} WIN32 start.cpp)
    target_compile_definitions(${target} PRIVATE PROGRAM=L"${program}")
    target_link_options(${target} PRIVATE -static -s) # без DLL файловете на MinGW
    add_program_info(${target} ${name} ${icon} "1 RT_MANIFEST \"${CMAKE_CURRENT_SOURCE_DIR}/start.manifest\"")
    install(PROGRAMS $<TARGET_FILE:${target}> DESTINATION . RENAME "${name}.exe")
endfunction()
add_start_program(StartLibrarians LibrarySystem.exe "Библиотекари" librarians.ico)
add_start_program(StartStudents LibraryStudents.exe "Студенти" students.ico)

install(FILES "Прочети ме.txt" DESTINATION .)
install(TARGETS LibrarySystem LibraryStudents RUNTIME DESTINATION "програма")
install(FILES data-folder.txt DESTINATION "програма")
install(DIRECTORY ${PROJECT_SOURCE_DIR}/models/ocr-cyrillic DESTINATION "програма/models")
install(DIRECTORY licenses/ DESTINATION "програма/лицензи")

# Останалото не го прави този проект: уеб приложението (npm run build),
# файловете на Qt и Tesseract. Събира ги deploy.cmake.
set(TESSERACT_FOLDER "C:/Program Files/Tesseract-OCR" CACHE PATH "Инсталираният Tesseract, който влиза в готовата папка")
get_filename_component(COMPILER_FOLDER ${CMAKE_CXX_COMPILER} DIRECTORY)
install(CODE "
    set(PACKAGE_SOURCE \"${CMAKE_CURRENT_SOURCE_DIR}\")
    set(WEB_APP \"${PROJECT_SOURCE_DIR}/web/dist\")
    set(WINDEPLOYQT \"$<TARGET_FILE:Qt6::windeployqt>\")
    set(COMPILER_FOLDER \"${COMPILER_FOLDER}\")
    set(TESSERACT_FOLDER \"${TESSERACT_FOLDER}\")
")
install(SCRIPT deploy.cmake)
