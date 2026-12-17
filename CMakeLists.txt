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
    src/ocr.h
    src/ocr.cpp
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

# schema.sql се вгражда в самата програма като ресурс (":/sql/schema.sql"),
# така че .exe файлът не зависи от външен .sql файл.
qt_add_resources(librarycore "schema"
    PREFIX "/"
    FILES sql/schema.sql sql/seed.sql sql/seed_resources.sql sql/seed_student_fields.sql
)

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
    src/scandialog.h
    src/scandialog.cpp
    src/statisticstab.h
    src/statisticstab.cpp
    src/tutorialdialog.h
    src/tutorialdialog.cpp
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
add_library_test(tst_readingstats)
add_library_test(tst_tutorials)
# tst_ocr рисува текст в изображение - нужни са истинските шрифтове на
# Windows, а платформата offscreen ги няма. (Изображението не се показва.)
set_tests_properties(tst_ocr PROPERTIES ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_QPA_PLATFORM=set:windows")

# Тест за клетката с дата от прозорците - иска и Qt Widgets.
add_library_test(tst_datetableitem)
target_link_libraries(tst_datetableitem PRIVATE Qt6::Widgets)
