cmake_minimum_required(VERSION 3.22) # 3.22: ENVIRONMENT_MODIFICATION за тестовете

project(LibrarySystem VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Модулите на Qt, които използваме:
#   Widgets - прозорци, бутони, таблици
#   Sql     - връзка с базата данни (драйвер QSQLITE)
#   Test    - автоматични тестове (Qt Test)
#   PrintSupport - печат и запис на справките в PDF (QPrinter)
# CorePrivate: вътрешният клас QZipReader (вж. по-долу). Предупреждението
# на Qt за вътрешни модули е известно - изключваме го.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Network Test PrintSupport Multimedia MultimediaWidgets CorePrivate)

# Включва AUTOMOC (генерира код за Q_OBJECT, сигнали и слотове) и др.
qt_standard_project_setup()

# ---------------------------------------------------------------------
# librarycore: цялата логика без прозорците (база данни, а по-късно
# repository и service класовете). Отделена е в библиотека, за да я
# ползват И приложението, И тестовете - тестовете не трябва да отварят
# прозорци.
# ---------------------------------------------------------------------
qt_add_library(librarycore STATIC
    src/datafolder.h
    src/datafolder.cpp
    src/singlerun.h
    src/singlerun.cpp
    src/bulgarian.h
    src/bulgarian.cpp
    src/database.h
    src/database.cpp
    src/isbn.h
    src/isbn.cpp
    src/material.h
    src/material.cpp
    src/materialrepository.h
    src/materialrepository.cpp
    src/categoryrepository.h
    src/categoryrepository.cpp
    src/reader.h
    src/readerrepository.h
    src/readerrepository.cpp
    src/loan.h
    src/loanrules.h
    src/loanrules.cpp
    src/loanservice.h
    src/loanservice.cpp
    src/report.h
    src/reportservice.h
    src/reportservice.cpp
    src/reportexport.h
    src/reportexport.cpp
    src/sqlutil.h
    src/accessrepository.h
    src/accessrepository.cpp
    src/eresourcerepository.h
    src/eresourcerepository.cpp
    src/googlesignin.h
    src/googlesignin.cpp
    src/edition.h
    src/edition.cpp
    src/filestore.h
    src/filestore.cpp
    src/ebookmetadata.h
    src/ebookmetadata.cpp
    src/editionrepository.h
    src/editionrepository.cpp
    src/catalogimport.h
    src/catalogimport.cpp
    src/studentrepository.h
    src/studentrepository.cpp
    src/ocrwords.h
    src/ocrwords.cpp
    src/ocr.h
    src/ocr.cpp
    src/sheetfinder.h
    src/sheetfinder.cpp
    src/inkmap.h
    src/inkmap.cpp
    src/pagelines.h
    src/pagelines.cpp
    src/skippedtext.h
    src/skippedtext.cpp
    src/hiddentext.h
    src/hiddentext.cpp
    src/pagecheck.h
    src/pagecheck.cpp
    src/onnxmodel.h
    src/onnxmodel.cpp
    src/neuralreader.h
    src/neuralreader.cpp
    src/visionsettings.h
    src/visionsettings.cpp
    src/visionclient.h
    src/visionclient.cpp
    src/ocrcompare.h
    src/ocrcompare.cpp
    src/searchablepdf.h
    src/searchablepdf.cpp
    src/pagereader.h
    src/pagereader.cpp
    src/backup.h
    src/backup.cpp
    src/bookmarks.h
    src/bookmarks.cpp
    src/notes.h
    src/notes.cpp
    src/inquiries.h
    src/inquiries.cpp
    src/editionsummary.h
    src/editionsummary.cpp
    src/secretkey.h
    src/readingstats.h
    src/readingstats.cpp
    src/tutorials.h
    src/tutorials.cpp
)
target_include_directories(librarycore PUBLIC src)
# Qt6::Gui - заради QDesktopServices (отваряне на браузъра при вход с Google).
# Qt6::CorePrivate - заради QZipReader (четене на EPUB/DOCX/ODT, които са ZIP).
# Това е вътрешен клас на Qt - може да се промени в нова версия на Qt.
target_link_libraries(librarycore PUBLIC Qt6::Core Qt6::CorePrivate Qt6::Gui Qt6::Sql Qt6::Network)
if(WIN32)
    # DPAPI - шифроването на API ключа за Google Vision (src/visionsettings.cpp).
    target_link_libraries(librarycore PUBLIC crypt32)
endif()

# schema.sql се вгражда в самата програма като ресурс (":/sql/schema.sql"),
# така че .exe файлът не зависи от външен .sql файл.
qt_add_resources(librarycore "schema"
    PREFIX "/"
    FILES sql/schema.sql sql/seed.sql sql/seed_resources.sql sql/seed_student_fields.sql
)

# Невронната мрежа, която проверява сканираните страници (src/neuralreader.h).
# За разлика от schema.sql не се вгражда в .exe файла, а стои до него: така
# може да се смени с по-нова, без програмата да се компилира отново.
foreach(file model.onnx letters.txt LICENSE)
    configure_file(models/ocr-cyrillic/${file} ${CMAKE_BINARY_DIR}/models/ocr-cyrillic/${file} COPYONLY)
endforeach()

# ---------------------------------------------------------------------
# Приложението (графичният интерфейс).
# WIN32 = без черен конзолен прозорец под Windows.
# ---------------------------------------------------------------------
qt_add_executable(LibrarySystem WIN32
    src/main.cpp
    src/datetableitem.h
    src/mainwindow.h
    src/mainwindow.cpp
    src/materialstab.h
    src/materialstab.cpp
    src/materialdialog.h
    src/materialdialog.cpp
    src/categoriesdialog.h
    src/categoriesdialog.cpp
    src/readerstab.h
    src/readerstab.cpp
    src/readerdialog.h
    src/readerdialog.cpp
    src/loanstab.h
    src/loanstab.cpp
    src/reportstab.h
    src/reportstab.cpp
    # Вход, бази данни, "моите заемания" и профил: не се показват в програмата
    # на библиотекаря, но се компилират, за да останат работещи за
    # студентското приложение.
    src/logindialog.h
    src/logindialog.cpp
    src/librariansdialog.h
    src/librariansdialog.cpp
    src/eresourcestab.h
    src/eresourcestab.cpp
    src/myloanstab.h
    src/myloanstab.cpp
    src/editiondialog.h
    src/editiondialog.cpp
    src/editionstab.h
    src/editionstab.cpp
    src/catalogimportdialog.h
    src/catalogimportdialog.cpp
    src/profiledialog.h
    src/profiledialog.cpp
    src/studentstab.h
    src/studentstab.cpp
    src/inquiriestab.h
    src/inquiriestab.cpp
    src/scandialog.h
    src/scandialog.cpp
    src/pagelist.h
    src/pagelist.cpp
    src/reviewpanel.h
    src/reviewpanel.cpp
    src/visionsettingsdialog.h
    src/visionsettingsdialog.cpp
    src/statisticstab.h
    src/statisticstab.cpp
    src/tutorialdialog.h
    src/tutorialdialog.cpp
    src/backupdialog.h
    src/backupdialog.cpp
)
# Multimedia - уеб камерата при сканиране на книги.
target_link_libraries(LibrarySystem PRIVATE librarycore Qt6::Widgets Qt6::PrintSupport Qt6::Multimedia Qt6::MultimediaWidgets)

# ---------------------------------------------------------------------
# Тестове. Стартират се от Qt Creator (Tools -> Tests) или с "ctest".
# Всеки тест е отделна програма tests/<име>.cpp.
# ---------------------------------------------------------------------
enable_testing()

function(add_library_test name)
    qt_add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE librarycore Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
    # За "ctest" от командния ред: тестът трябва да намери DLL файловете на
    # Qt (папката bin се добавя към PATH), а offscreen позволява тестовете с
    # прозоречни класове да вървят и без екран (напр. на сървър за CI).
    set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_QPA_PLATFORM=set:offscreen")
endfunction()

add_library_test(tst_datafolder)
add_library_test(tst_database)
add_library_test(tst_isbn)
add_library_test(tst_materialrepository)
add_library_test(tst_readerrepository)
add_library_test(tst_loanrules)
add_library_test(tst_loanservice)
add_library_test(tst_reportservice)
add_library_test(tst_reportexport)
add_library_test(tst_models)
add_library_test(tst_categoryrepository)
add_library_test(tst_accessrepository)
add_library_test(tst_eresourcerepository)
add_library_test(tst_googlesignin)
add_library_test(tst_editions)
add_library_test(tst_catalogimport)
add_library_test(tst_studentrepository)
add_library_test(tst_ocr)
add_library_test(tst_ocrcompare)
add_library_test(tst_neuralreader)
add_library_test(tst_vision)
add_library_test(tst_searchablepdf)
add_library_test(tst_pagereader)
add_library_test(tst_pagecheck)
add_library_test(tst_sheetfinder)
add_library_test(tst_pagelines)
add_library_test(tst_skippedtext)
add_library_test(tst_hiddentext)
add_library_test(tst_readingstats)
add_library_test(tst_inquiries)
add_library_test(tst_tutorials)
add_library_test(tst_backup)
# Тези тестове рисуват текст в изображение - нужни са истинските шрифтове на
# Windows, а платформата offscreen ги няма. (Изображението не се показва.)
set_tests_properties(tst_ocr tst_pagecheck tst_neuralreader PROPERTIES ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_QPA_PLATFORM=set:windows")

# Тест за клетката с дата от прозорците - иска и Qt Widgets.
add_library_test(tst_datetableitem)
target_link_libraries(tst_datetableitem PRIVATE Qt6::Widgets)
# Табът „Запитвания“. Multimedia е заради бутона му за видео урок.
add_library_test(tst_inquiriestab)
target_sources(tst_inquiriestab PRIVATE src/inquiriestab.h src/inquiriestab.cpp
    src/tutorialdialog.h src/tutorialdialog.cpp)
target_link_libraries(tst_inquiriestab PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)
# Частите на прозореца за сканиране, които работят и без камера.
add_library_test(tst_scanwidgets)
target_sources(tst_scanwidgets PRIVATE src/pagelist.h src/pagelist.cpp src/reviewpanel.h src/reviewpanel.cpp
    src/visionsettingsdialog.h src/visionsettingsdialog.cpp)
target_link_libraries(tst_scanwidgets PRIVATE Qt6::Widgets)

# Сървърът за студентското уеб приложение (server/CMakeLists.txt).
add_subdirectory(server)

# Готовата папка с двете програми (package/CMakeLists.txt).
if(WIN32)
    add_subdirectory(package)
endif()
