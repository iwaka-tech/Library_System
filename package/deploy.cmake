# Втората половина на „cmake --install“ за готовата папка: каквото не се
# компилира от този проект. Променливите идват от CMakeLists.txt до този файл.

cmake_minimum_required(VERSION 3.22)
set(PROGRAM_FOLDER "${CMAKE_INSTALL_PREFIX}/програма")

# --- Уеб приложението ---------------------------------------------------
if(NOT EXISTS "${WEB_APP}/index.html")
    message(FATAL_ERROR "Липсва ${WEB_APP}. Първо: cd web; npm install; npm run fetch-ai; npm run build")
endif()
if(NOT EXISTS "${WEB_APP}/ai/voices")
    message(WARNING "Няма модели за превод и глас (cd web; npm run fetch-ai; npm run build). Приложението ще е без тях.")
endif()
# Имената в assets се сменят с всяка версия - старите не бива да се трупат.
file(REMOVE_RECURSE "${PROGRAM_FOLDER}/web/assets")
file(INSTALL "${WEB_APP}/" DESTINATION "${PROGRAM_FOLDER}/web")

# --- Файловете на Qt ----------------------------------------------------
# windeployqt гледа какво ползват двете програми. Трите DLL файла на
# компилатора намира до g++, затова той трябва да е в PATH.
set(ENV{PATH} "${COMPILER_FOLDER};$ENV{PATH}")
execute_process(
    COMMAND "${WINDEPLOYQT}" --release --compiler-runtime --translations bg --verbose 0
            --no-opengl-sw --no-system-dxc-compiler # за графика през OpenGL и DirectX 12 - не ги ползваме
            --exclude-plugins qsqlibase,qsqlmimer,qsqloci,qsqlodbc,qsqlpsql # само SQLite
            "${PROGRAM_FOLDER}/LibrarySystem.exe" "${PROGRAM_FOLDER}/LibraryStudents.exe"
    COMMAND_ERROR_IS_FATAL ANY)
# Къде са частите на Qt - до програмата, а не в C:\Qt.
file(WRITE "${PROGRAM_FOLDER}/qt.conf" "[Paths]\nPrefix = .\nPlugins = .\nTranslations = translations\n")

# --- Tesseract ----------------------------------------------------------
# Инсталираният заема 247 MB. Нужни са програмата, двете помощни за речника
# (вж. loadWords в src/ocr.cpp) и библиотеките, които те наистина ползват.
set(tools tesseract combine_tessdata dawg2wordlist)
if(NOT EXISTS "${TESSERACT_FOLDER}/tesseract.exe")
    message(FATAL_ERROR "Tesseract не е намерен в ${TESSERACT_FOLDER}. Посочете го с -DTESSERACT_FOLDER=... (вж. docs/ocr.md).")
endif()
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "objdump")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${COMPILER_FOLDER}/objdump.exe")
set(programs ${tools})
list(TRANSFORM programs PREPEND "${TESSERACT_FOLDER}/")
list(TRANSFORM programs APPEND ".exe")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${programs}
    RESOLVED_DEPENDENCIES_VAR libraries
    UNRESOLVED_DEPENDENCIES_VAR missing
    DIRECTORIES "${TESSERACT_FOLDER}"
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    POST_EXCLUDE_REGEXES "[/\\\\][Ss][Yy][Ss][Tt][Ee][Mm]32[/\\\\]")
if(missing)
    message(FATAL_ERROR "Tesseract: липсват ${missing}")
endif()
set(TESSERACT "${PROGRAM_FOLDER}/tesseract")
file(INSTALL ${programs} ${libraries} DESTINATION "${TESSERACT}")
file(INSTALL "${TESSERACT_FOLDER}/tessdata/bul.traineddata" "${TESSERACT_FOLDER}/tessdata/eng.traineddata"
             "${TESSERACT_FOLDER}/tessdata/osd.traineddata" "${TESSERACT_FOLDER}/tessdata/pdf.ttf"
     DESTINATION "${TESSERACT}/tessdata")
file(INSTALL "${TESSERACT_FOLDER}/tessdata/configs/tsv" DESTINATION "${TESSERACT}/tessdata/configs")
# 97 от 101-те MB на тази библиотека са данни за отстраняване на грешки.
execute_process(COMMAND "${COMPILER_FOLDER}/strip.exe" --strip-debug libtesseract-5.dll
                WORKING_DIRECTORY "${TESSERACT}" COMMAND_ERROR_IS_FATAL ANY)
# Без този файл Tesseract не намира езиците си, ако в пътя има кирилица:
# Windows му дава пътя в стара кодировка. С него му го дава в UTF-8.
foreach(tool ${tools})
    configure_file("${PACKAGE_SOURCE}/utf8.manifest" "${TESSERACT}/${tool}.exe.manifest" COPYONLY)
endforeach()
